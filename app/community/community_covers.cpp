#include "app/community/community_service.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QImageReader>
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
    const auto size = reader.size();
    return reader.format() == "png" && size.width() > 0 && size.height() > 0
        && size.width() <= 8192 && size.height() <= 8192 && qint64(size.width()) * size.height() <= 16777216
        && !reader.read().isNull();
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
            const auto hash = artifact.value("sha256").toString();
            const bool valid = validCover(path, artifact);
            m_activeCover.clear();
            publishCover(hash, valid ? QUrl::fromLocalFile(path) : QUrl{}, valid ? "ready" : "error");
            QTimer::singleShot(0, this, &CommunityService::nextCover);
        });
    connect(m_coverAssets.get(), &AssetService::failed, this, [this](const QString &, const QString &) {
        const auto hash = m_activeCover.value("sha256").toString();
        m_activeCover.clear();
        publishCover(hash, {}, "error");
        QTimer::singleShot(0, this, &CommunityService::nextCover);
    });
    prepareCovers();
    emit worksChanged();
    emit workDetailChanged();
}

void CommunityService::decorateCover(QVariantMap &work) const
{
    const auto artifact = thumbnail(work);
    const auto hash = artifact.value("sha256").toString();
    work.insert("coverSource", m_coverSources.value(hash));
    work.insert("coverState", artifact.isEmpty() ? "missing" : m_coverStates.value(hash, "pending"));
}

void CommunityService::prepareCovers()
{
    m_coverQueue.clear();
    const auto prepare = [this](QVariantMap &work) {
        const auto artifact = thumbnail(work);
        const auto hash = artifact.value("sha256").toString();
        if (!artifact.isEmpty() && !m_coverSources.contains(hash)) {
            if (!m_coverAssets || !m_coverAssets->configured()) m_coverStates.insert(hash, "unconfigured");
            else if (artifact.value("mime_type").toString() != "image/png"
                || artifact.value("size_bytes").toLongLong() <= 0 || artifact.value("size_bytes").toLongLong() > 8 * 1024 * 1024)
                m_coverStates.insert(hash, "error");
            else {
                m_coverStates.insert(hash, "pending");
                if (m_activeCover.value("sha256").toString() != hash && !m_coverQueue.contains(artifact)) m_coverQueue.append(artifact);
            }
        }
        decorateCover(work);
    };
    for (auto &value : m_works) { auto work = value.toMap(); prepare(work); value = work; }
    if (!m_workDetail.isEmpty()) prepare(m_workDetail);
    QTimer::singleShot(0, this, &CommunityService::nextCover);
}

void CommunityService::publishCover(const QString &hash, const QUrl &source, const QString &state)
{
    if (!source.isEmpty()) m_coverSources.insert(hash, source);
    m_coverStates.insert(hash, state);
    bool changed = false;
    for (auto &value : m_works) {
        auto work = value.toMap();
        if (thumbnail(work).value("sha256").toString() != hash) continue;
        decorateCover(work); value = work; changed = true;
    }
    if (changed) emit worksChanged();
    if (!m_workDetail.isEmpty() && thumbnail(m_workDetail).value("sha256").toString() == hash) {
        decorateCover(m_workDetail); emit workDetailChanged();
    }
}

void CommunityService::nextCover()
{
    if (!m_coverAssets || !m_coverAssets->configured() || !m_activeCover.isEmpty() || m_coverQueue.isEmpty()) return;
    m_activeCover = m_coverQueue.takeFirst();
    const auto hash = m_activeCover.value("sha256").toString();
    // Use a digest as the filename only after verifying its spelling.
    const auto digest = QByteArray::fromHex(hash.toLatin1());
    if (hash.size() != 64 || digest.size() != 32 || QString::fromLatin1(digest.toHex()) != hash || !QDir().mkpath(m_coverDirectory)) {
        m_activeCover.clear(); publishCover(hash, {}, "error");
        QTimer::singleShot(0, this, &CommunityService::nextCover); return;
    }
    const auto path = QDir(m_coverDirectory).filePath(hash + ".png");
    if (validCover(path, m_activeCover)) {
        m_activeCover.clear(); publishCover(hash, QUrl::fromLocalFile(path), "ready");
        QTimer::singleShot(0, this, &CommunityService::nextCover); return;
    }
    m_coverAssets->downloadArtifact(m_activeCover, path);
}

} // namespace cavo::community
