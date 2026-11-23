#include "app/community/community_service.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QImageReader>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>

namespace cavo::community {
namespace {

QVariantMap thumbnail(const QVariantMap &work)
{
    const auto summary = work.value("thumbnail").toMap();
    if (summary.value("kind").toString() == "thumbnail") return summary;
    for (const auto &value : work.value("artifacts").toList()) {
        const auto artifact = value.toMap();
        if (artifact.value("kind").toString() == "thumbnail") return artifact;
    }
    return {};
}

bool validCover(const QString &path, const QVariantMap &artifact)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() != artifact.value("size_bytes").toLongLong()
        || QString::fromLatin1(QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256).toHex()) != artifact.value("sha256").toString()) return false;
    QImageReader reader(path);
    reader.setDecideFormatFromContent(true);
    const auto size = reader.size();
    const auto expected = artifact.value("mime_type").toString() == "image/jpeg" ? "jpeg" : "png";
    return reader.format() == expected && size.width() > 0 && size.height() > 0
        && size.width() <= 8192 && size.height() <= 8192 && qint64(size.width()) * size.height() <= 16777216
        && !reader.read().isNull();
}

QString coverKey(const QVariantMap &artifact)
{
    return artifact.value("sha256").toString() + ':' + artifact.value("mime_type").toString()
        + ':' + QString::number(artifact.value("size_bytes").toLongLong());
}

QString coverFileName(const QVariantMap &artifact)
{
    return artifact.value("sha256").toString()
        + (artifact.value("mime_type").toString() == "image/jpeg" ? ".jpg" : ".png");
}

} // namespace

void CommunityService::setCoverConfiguration(const QString &assetBaseUrl, const QString &ownerId,
                                             const QString &cacheDirectory)
{
    m_coverAssets = std::make_unique<AssetService>();
    m_coverAssets->setConfiguration(assetBaseUrl, ownerId);
    m_coverDirectory = cacheDirectory.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
        + QStringLiteral("/community-covers") : cacheDirectory;
    m_coverQueue.clear(); m_activeCover.clear(); m_coverSources.clear(); m_coverStates.clear();
    connect(m_coverAssets.get(), &AssetService::artifactDownloaded, this,
        [this](const QString &path, const QVariantMap &artifact) {
            const auto key = coverKey(artifact);
            bool valid = validCover(path, artifact);
            const auto cachedPath = QDir(m_coverDirectory).filePath(coverFileName(artifact));
            if (valid) {
                QFile input(path);
                QSaveFile output(cachedPath);
                valid = input.open(QIODevice::ReadOnly) && output.open(QIODevice::WriteOnly);
                if (valid) {
                    const auto bytes = input.readAll();
                    valid = bytes.size() == artifact.value("size_bytes").toLongLong()
                        && output.write(bytes) == bytes.size() && output.commit();
                }
            }
            QFile::remove(path);
            m_activeCover.clear();
            publishCover(key, valid ? QUrl::fromLocalFile(cachedPath) : QUrl{}, valid ? "ready" : "error");
            QTimer::singleShot(0, this, &CommunityService::nextCover);
        });
    connect(m_coverAssets.get(), &AssetService::failed, this, [this](const QString &, const QString &) {
        const auto key = coverKey(m_activeCover);
        m_activeCover.clear();
        publishCover(key, {}, "error");
        QTimer::singleShot(0, this, &CommunityService::nextCover);
    });
    prepareCovers();
    emit worksChanged();
    emit workDetailChanged();
}

void CommunityService::decorateCover(QVariantMap &work) const
{
    const auto artifact = thumbnail(work);
    const auto key = coverKey(artifact);
    work.insert("coverSource", m_coverSources.value(key));
    work.insert("coverState", artifact.isEmpty() ? "missing" : m_coverStates.value(key, "pending"));
}

void CommunityService::prepareCovers()
{
    m_coverQueue.clear();
    const auto prepare = [this](QVariantMap &work) {
        const auto artifact = thumbnail(work);
        const auto key = coverKey(artifact);
        const auto mime = artifact.value("mime_type").toString();
        if (!artifact.isEmpty() && !m_coverSources.contains(key)) {
            if (!m_coverAssets || !m_coverAssets->configured()) m_coverStates.insert(key, "unconfigured");
            else if ((mime != "image/png" && mime != "image/jpeg")
                || artifact.value("size_bytes").toLongLong() <= 0 || artifact.value("size_bytes").toLongLong() > 8 * 1024 * 1024)
                m_coverStates.insert(key, "error");
            else if (m_coverStates.value(key) != "error") {
                m_coverStates.insert(key, "pending");
                bool queued = coverKey(m_activeCover) == key;
                for (const auto &entry : m_coverQueue) queued = queued || coverKey(entry) == key;
                if (!queued) m_coverQueue.append(artifact);
            }
        }
        decorateCover(work);
    };
    for (auto &value : m_works) { auto work = value.toMap(); prepare(work); value = work; }
    if (!m_workDetail.isEmpty()) prepare(m_workDetail);
    QTimer::singleShot(0, this, &CommunityService::nextCover);
}

void CommunityService::publishCover(const QString &key, const QUrl &source, const QString &state)
{
    if (!source.isEmpty()) m_coverSources.insert(key, source);
    else m_coverSources.remove(key);
    m_coverStates.insert(key, state);
    bool changed = false;
    for (auto &value : m_works) {
        auto work = value.toMap();
        if (coverKey(thumbnail(work)) != key) continue;
        decorateCover(work); value = work; changed = true;
    }
    if (changed) emit worksChanged();
    if (!m_workDetail.isEmpty() && coverKey(thumbnail(m_workDetail)) == key) {
        decorateCover(m_workDetail); emit workDetailChanged();
    }
}

void CommunityService::nextCover()
{
    if (!m_coverAssets || !m_coverAssets->configured() || !m_activeCover.isEmpty() || m_coverQueue.isEmpty()) return;
    m_activeCover = m_coverQueue.takeFirst();
    const auto hash = m_activeCover.value("sha256").toString();
    const auto key = coverKey(m_activeCover);
    // Use a digest as the filename only after verifying its spelling.
    const auto digest = QByteArray::fromHex(hash.toLatin1());
    if (hash.size() != 64 || digest.size() != 32 || QString::fromLatin1(digest.toHex()) != hash || !QDir().mkpath(m_coverDirectory)) {
        m_activeCover.clear(); publishCover(key, {}, "error");
        QTimer::singleShot(0, this, &CommunityService::nextCover); return;
    }
    const auto path = QDir(m_coverDirectory).filePath(coverFileName(m_activeCover));
    if (validCover(path, m_activeCover)) {
        m_activeCover.clear(); publishCover(key, QUrl::fromLocalFile(path), "ready");
        QTimer::singleShot(0, this, &CommunityService::nextCover); return;
    }
    // Only verified decoded images are promoted to the display cache.
    m_coverAssets->downloadArtifact(m_activeCover, path + ".download");
}

} // namespace cavo::community
