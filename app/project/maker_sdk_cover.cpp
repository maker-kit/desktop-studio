#include "app/project/maker_sdk_adapter.h"

#include <QCryptographicHash>
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

namespace cavo::project {

void MakerSdkAdapter::cacheCover(QJsonObject &payload)
{
    if (!m_openCoverReader)
        return;
    const auto cover = payload.value("cover").toObject();
    if (cover.value("state").toString() != QStringLiteral("current"))
        return;
    const auto request = QJsonDocument(QJsonObject{{"schemaVersion", 1},
        {"sourceHeadToken", cover.value("sourceHeadToken")}, {"imageHash", cover.value("imageHash")}})
        .toJson(QJsonDocument::Compact);
    maker_reader *reader = nullptr;
    if (m_openCoverReader(m_project, bytes(request), &reader) != MAKER_STATUS_OK || !reader)
        return;
    QByteArray png;
    if (!readReader(reader, png, 16LL * 1024 * 1024).ok)
        return;
    const auto hash = QString::fromLatin1(QCryptographicHash::hash(png, QCryptographicHash::Sha256).toHex());
    if (hash != cover.value("imageHash").toString() || QImage::fromData(png, "PNG").isNull())
        return;
    const auto directory = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
        + QStringLiteral("/covers");
    if (!QDir().mkpath(directory)) return;
    const auto path = directory + QLatin1Char('/') + hash + QStringLiteral(".png");
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(png) != png.size() || !file.commit())
        return;
    payload.insert("coverPath", path);
}

PortResult MakerSdkAdapter::setCover(const QString &root, const QJsonObject &request, const QString &pngPath)
{
    if (!m_startSetCover)
        return PortResult::failure(QStringLiteral("unsupported"), QStringLiteral("工程已保存，运行库暂不支持封面写入"));
    if (!m_project || m_task || QFileInfo(root).canonicalFilePath() != m_projectRoot)
        return PortResult::failure(QStringLiteral("revision_conflict"), QStringLiteral("工程已切换，旧封面已丢弃"));
    QFile file(pngPath);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 16LL * 1024 * 1024)
        return PortResult::failure(QStringLiteral("cover_read"), QStringLiteral("工程已保存，但封面图片读取失败"));
    auto png = file.readAll();
    auto image = QImage::fromData(png, "PNG");
    if (image.isNull())
        return PortResult::failure(QStringLiteral("cover_invalid"), QStringLiteral("工程已保存，但封面不是有效 PNG"));
    if (qMax(image.width(), image.height()) > 960) {
        png.clear();
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        if (!image.scaled(960, 960, Qt::KeepAspectRatio, Qt::SmoothTransformation).save(&buffer, "PNG"))
            return PortResult::failure(QStringLiteral("cover_invalid"), QStringLiteral("工程已保存，但封面缩放失败"));
    }
    const auto encoded = QJsonDocument(request).toJson(QJsonDocument::Compact);
    const auto status = m_startSetCover(m_project, bytes(encoded), bytes(png), &m_task);
    if (status != MAKER_STATUS_OK) return failure(status);
    m_taskKind = TaskKind::Json;
    auto result = runJsonTask();
    if (result.ok) {
        result = snapshot();
        if (result.ok) cacheCover(result.payload);
    }
    return result;
}

} // namespace cavo::project
