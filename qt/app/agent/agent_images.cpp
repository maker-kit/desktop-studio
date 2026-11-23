#include "app/agent/agent_session.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QTemporaryDir>
#include <QUuid>
#include <utility>

namespace cavo::agent {

QVariantMap AgentSession::imageAttachment() const { return m_imageAttachment; }
quint64 AgentSession::inputRevision() const { return m_inputRevision; }

bool AgentSession::attachImage(const QUrl &source, quint64 expectedRevision)
{
    if (expectedRevision != m_inputRevision || m_inFlight)
        return false;
    const auto reject = [this](const QString &message) {
        emit submissionRejected(QStringLiteral("agent_image"), message);
        return false;
    };
    constexpr qint64 maximumBytes = 8 * 1024 * 1024;
    const QFileInfo info(source.toLocalFile());
    if (!source.isLocalFile() || !info.isFile() || info.size() <= 0 || info.size() > maximumBytes)
        return reject(QStringLiteral("请选择不超过 8 MiB 的本地 PNG 或 JPEG 图片"));
    QFile input(info.absoluteFilePath());
    if (!input.open(QIODevice::ReadOnly))
        return reject(QStringLiteral("无法读取所选图片"));
    auto bytes = input.read(maximumBytes + 1);
    if (bytes.isEmpty() || bytes.size() > maximumBytes || input.error() != QFileDevice::NoError)
        return reject(QStringLiteral("图片读取失败或超过 8 MiB"));
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    reader.setDecideFormatFromContent(true);
    const auto format = reader.format();
    const auto size = reader.size();
    if ((format != "png" && format != "jpeg") || !size.isValid()
        || size.width() > 8192 || size.height() > 8192
        || qint64(size.width()) * size.height() > 16777216 || reader.read().isNull())
        return reject(QStringLiteral("图片无法解码：支持 PNG / JPEG，最长边 8192 像素、总计 1600 万像素以内"));

    if (!m_imageDirectory)
        m_imageDirectory = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/cavo-agent-images-XXXXXX"));
    if (!m_imageDirectory->isValid())
        return reject(QStringLiteral("无法保存待发送图片"));
    const auto mime = format == "png" ? QStringLiteral("image/png") : QStringLiteral("image/jpeg");
    const auto path = m_imageDirectory->filePath(QUuid::createUuid().toString(QUuid::WithoutBraces)
                                               + (format == "png" ? QStringLiteral(".png") : QStringLiteral(".jpg")));
    QFile preview(path);
    if (!preview.open(QIODevice::WriteOnly) || preview.write(bytes) != bytes.size() || !preview.flush()) {
        preview.remove();
        return reject(QStringLiteral("无法保存待发送图片"));
    }
    preview.close();
    clearImage();
    m_imageBytes = std::move(bytes);
    m_imageAttachment = {{QStringLiteral("name"), info.fileName()},
                         {QStringLiteral("url"), QUrl::fromLocalFile(path)},
                         {QStringLiteral("mime"), mime}};
    emit attachmentChanged();
    return true;
}

void AgentSession::clearImage()
{
    // Removing a draft never removes a preview already referenced by a sent message.
    const auto url = m_imageAttachment.value(QStringLiteral("url")).toUrl();
    bool sent = false;
    for (const auto &message : std::as_const(m_messages))
        sent |= message.toMap().value(QStringLiteral("image")).toMap().value(QStringLiteral("url")).toUrl() == url;
    if (!url.isEmpty() && !sent && m_imageAttachment != m_submittedImage)
        QFile::remove(url.toLocalFile());
    m_imageAttachment.clear();
    m_imageBytes.clear();
    ++m_inputRevision;
    emit attachmentChanged();
}

} // namespace cavo::agent
