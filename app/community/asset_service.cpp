#include "app/community/asset_service.h"

#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QElapsedTimer>
#include <QUuid>

namespace {

constexpr qint64 kMaximumArtifactBytes = 256LL * 1024 * 1024;

QString responseError(const QByteArray &bytes, const QString &fallback)
{
    const auto document = QJsonDocument::fromJson(bytes);
    if (document.isObject()) {
        const auto error = document.object().value(QStringLiteral("error")).toObject();
        const auto message = error.value(QStringLiteral("message")).toString();
        if (!message.isEmpty())
            return message;
    }
    return fallback;
}

bool validDigest(const QString &value)
{
    static const QRegularExpression pattern(QStringLiteral("^[0-9a-f]{64}$"));
    return pattern.match(value).hasMatch();
}

bool validHttpUrl(const QUrl &url)
{
    return url.isValid() && !url.host().isEmpty()
        && (url.scheme() == QStringLiteral("http") || url.scheme() == QStringLiteral("https"));
}

} // namespace

namespace cavo::community {

AssetService::AssetService(QObject *parent) : QObject(parent) {}

bool AssetService::configured() const
{
    return m_baseUrl.isValid() && !m_baseUrl.isEmpty()
        && (m_accountMode ? !m_accountToken.isEmpty() : !m_ownerId.isEmpty());
}
QString AssetService::state() const { return m_state; }
QString AssetService::statusLabel() const { return m_statusLabel; }

void AssetService::cancelTransfer()
{
    ++m_transferGeneration;
    if (m_activeReply) m_activeReply->abort();
    m_activeReply.clear(); m_operation = Operation::None;
    m_uploadBytes.clear(); m_uploadedBytes = m_uploadTotalBytes = 0;
    setState(configured() ? "idle" : "unconfigured", QStringLiteral("传输已取消"));
    emit progressChanged();
}

void AssetService::setConfiguration(const QString &baseUrl, const QString &ownerId)
{
    const QUrl nextUrl(baseUrl.trimmed());
    const auto nextOwner = ownerId.trimmed();
    if (!m_accountMode && nextUrl == m_baseUrl && nextOwner == m_ownerId)
        return;
    cancelTransfer();
    m_baseUrl = nextUrl;
    m_ownerId = nextOwner;
    m_accountMode = false; m_accountToken.clear();
    m_operation = Operation::None;
    setState(configured() ? QStringLiteral("idle") : QStringLiteral("unconfigured"),
             configured() ? QStringLiteral("对象存储服务已配置")
                          : QStringLiteral("设置 CAVO_IOT_HTTP_URL 与 CAVO_IOT_OWNER_ID"));
    emit configurationChanged();
}

void AssetService::setAccountConfiguration(const QString &baseUrl, const QString &token)
{
    const QUrl url(baseUrl.trimmed());
    if (m_accountMode && url == m_baseUrl && token == m_accountToken) return;
    const bool active = m_operation != Operation::None;
    cancelTransfer();
    m_accountMode = true; m_ownerId.clear(); m_accountToken = token; m_baseUrl = url;
    setState(configured() ? "idle" : "unconfigured", configured()
        ? QStringLiteral("账户对象存储服务已配置") : QStringLiteral("登录后可申请账户文件票据"));
    emit configurationChanged();
    if (active) emit failed("asset_auth_changed", QStringLiteral("账户授权已变化，请重新准备传输"));
}

void AssetService::requestUploadTicket(const QString &purpose, const QString &contentType)
{
    if (!configured()) {
        fail(QStringLiteral("asset_unconfigured"), QStringLiteral("对象存储服务未配置"));
        return;
    }
    if (m_operation != Operation::None) {
        fail(QStringLiteral("asset_busy"), QStringLiteral("已有对象存储操作正在运行"));
        return;
    }
    m_purpose = purpose;
    m_contentType = contentType;
    setState(QStringLiteral("requesting_ticket"), QStringLiteral("正在申请短期上传票据"));
    postJson(QStringLiteral("/v1/files/uploads"),
             {{QStringLiteral("content_type"), contentType}}, Operation::UploadTicket);
}

void AssetService::requestDownloadTicket(const QString &purpose, const QString &stableUrl)
{
    if (!configured()) {
        fail(QStringLiteral("asset_unconfigured"), QStringLiteral("对象存储服务未配置"));
        return;
    }
    if (m_operation != Operation::None) {
        fail(QStringLiteral("asset_busy"), QStringLiteral("已有对象存储操作正在运行"));
        return;
    }
    if (!stableUrl.startsWith(QStringLiteral("cavo-object:"))) {
        fail(QStringLiteral("asset_reference_invalid"), QStringLiteral("作业产物缺少稳定对象引用"));
        return;
    }
    const auto objectKey = stableUrl.mid(QStringLiteral("cavo-object:").size());
    if (objectKey.isEmpty()) {
        fail(QStringLiteral("asset_reference_invalid"), QStringLiteral("作业对象标识为空"));
        return;
    }
    m_purpose = purpose;
    setState(QStringLiteral("requesting_ticket"), QStringLiteral("正在申请短期下载票据"));
    postJson(QStringLiteral("/v1/files/downloads"),
             {{QStringLiteral("object_key"), objectKey}}, Operation::DownloadTicketOnly);
}

void AssetService::uploadFile(const QString &purpose, const QString &path,
                              const QString &contentType, int formatVersion)
{
    if (!configured()) {
        fail(QStringLiteral("asset_unconfigured"), QStringLiteral("对象存储服务未配置"));
        return;
    }
    if (m_operation != Operation::None) {
        fail(QStringLiteral("asset_busy"), QStringLiteral("已有对象存储操作正在运行"));
        return;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > kMaximumArtifactBytes) {
        fail(QStringLiteral("asset_file_invalid"), QStringLiteral("上传文件不可读、为空或超过大小限制"));
        return;
    }
    const auto expectedSize = file.size();
    m_uploadBytes = file.readAll();
    if (m_uploadBytes.size() != expectedSize) {
        fail(QStringLiteral("asset_file_read"), QStringLiteral("未能完整读取待上传文件"));
        return;
    }
    m_purpose = purpose;
    m_uploadedBytes = 0; m_uploadTotalBytes = m_uploadBytes.size(); emit progressChanged();
    m_path = path;
    m_contentType = contentType;
    m_formatVersion = formatVersion;
    setState(QStringLiteral("requesting_ticket"), QStringLiteral("正在申请短期上传票据"));
    postJson(QStringLiteral("/v1/files/uploads"),
             {{QStringLiteral("content_type"), contentType}}, Operation::UploadFileTicket);
}

void AssetService::downloadArtifact(const QVariantMap &artifact, const QString &destinationPath)
{
    if (!configured()) {
        fail(QStringLiteral("asset_unconfigured"), QStringLiteral("对象存储服务未配置"));
        return;
    }
    if (m_operation != Operation::None) {
        fail(QStringLiteral("asset_busy"), QStringLiteral("已有对象存储操作正在运行"));
        return;
    }
    const auto stableUrl = artifact.value(QStringLiteral("url")).toString();
    const auto digest = artifact.value(QStringLiteral("sha256")).toString();
    const auto expectedSize = artifact.value(QStringLiteral("size_bytes")).toLongLong();
    if (!stableUrl.startsWith(QStringLiteral("cavo-object:")) || !validDigest(digest)
        || expectedSize <= 0 || expectedSize > kMaximumArtifactBytes || destinationPath.isEmpty()) {
        fail(QStringLiteral("asset_reference_invalid"),
             QStringLiteral("社区工程产物缺少受信对象引用、摘要或大小"));
        return;
    }
    const auto objectKey = stableUrl.mid(QStringLiteral("cavo-object:").size());
    if (objectKey.isEmpty()) {
        fail(QStringLiteral("asset_reference_invalid"), QStringLiteral("社区对象标识为空"));
        return;
    }
    m_artifact = artifact;
    m_path = destinationPath;
    setState(QStringLiteral("requesting_ticket"), QStringLiteral("正在续签社区工程下载"));
    postJson(QStringLiteral("/v1/files/downloads"),
             {{QStringLiteral("object_key"), objectKey}}, Operation::DownloadTicket);
}

void AssetService::completePhoto(const QJsonObject &metadata)
{
    if (!configured()) {
        fail(QStringLiteral("asset_unconfigured"), QStringLiteral("照片云登记服务未配置"));
        return;
    }
    if (m_operation != Operation::None) {
        fail(QStringLiteral("asset_busy"), QStringLiteral("已有对象存储操作正在运行"));
        return;
    }
    setState(QStringLiteral("registering_photo"), QStringLiteral("正在核验并登记相机照片"));
    postJson(QStringLiteral("/v1/photos/complete"), metadata, Operation::CompletePhoto);
}

QUrl AssetService::endpoint(const QString &path) const
{
    auto result = m_baseUrl;
    result.setPath(path);
    result.setQuery({});
    result.setFragment({});
    return result;
}

void AssetService::postJson(const QString &path, const QJsonObject &body, Operation operation)
{
    QNetworkRequest request(endpoint(path));
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setRawHeader("Accept", "application/json");
    if (m_accountMode) request.setRawHeader("Authorization", "Bearer " + m_accountToken.toUtf8());
    else request.setRawHeader("X-Iot-Owner-Id", m_ownerId.toUtf8());
    request.setTransferTimeout(15000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    m_operation = operation;
    const auto correlation = QUuid::createUuid().toString(QUuid::WithoutBraces);
    request.setRawHeader("X-Request-Id", correlation.toUtf8());
    const QJsonObject metadata{{"correlation_id", correlation}, {"ticket_purpose", m_purpose},
        {"operation", path == "/v1/files/uploads" ? "upload_ticket" : path == "/v1/files/downloads" ? "download_ticket" : "photo_complete"},
        {"timeout_ms", 15000}};
    QElapsedTimer timer; timer.start(); emit diagnostic("asset_request_sent", metadata);
    auto *reply = m_network.post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    m_activeReply = reply;
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, operation, generation = m_transferGeneration, metadata, timer]() mutable {
        auto record = metadata; record.insert("elapsed_ms", timer.elapsed());
        record.insert("http_status", reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt());
        if (reply->error() != QNetworkReply::NoError) record.insert("failure_code",
            reply->error() == QNetworkReply::TimeoutError ? "timeout" : "asset_http");
        emit diagnostic(generation == m_transferGeneration ? "asset_response_received" : "asset_request_cancelled", record);
        if (generation != m_transferGeneration) { reply->deleteLater(); return; }
        handlePost(reply, operation);
    });
}

void AssetService::handlePost(QNetworkReply *reply, Operation operation)
{
    const auto bytes = reply->readAll();
    const auto networkError = reply->error();
    const auto httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto fallback = reply->errorString();
    reply->deleteLater();
    if (networkError != QNetworkReply::NoError) {
        m_operation = Operation::None;
        if (m_accountMode && httpStatus == 401) emit accountAuthenticationExpired();
        fail(QStringLiteral("asset_http"), m_accountMode ? QStringLiteral("账户文件票据请求失败，请检查登录与授权") : responseError(bytes, fallback));
        return;
    }
    const auto document = QJsonDocument::fromJson(bytes);
    if (!document.isObject()) {
        m_operation = Operation::None;
        fail(QStringLiteral("asset_response_invalid"), QStringLiteral("云端返回了无效 JSON"));
        return;
    }
    const auto payload = document.object();
    if (operation == Operation::UploadTicket) {
        m_operation = Operation::None;
        const QUrl uploadUrl(payload.value(QStringLiteral("url")).toString());
        if (payload.value(QStringLiteral("method")).toString() != QStringLiteral("PUT")
            || payload.value(QStringLiteral("object_key")).toString().isEmpty()
            || !validHttpUrl(uploadUrl)) {
            fail(QStringLiteral("upload_ticket_invalid"), QStringLiteral("云端上传票据无效"));
            return;
        }
        finish(QStringLiteral("上传票据已就绪"));
        emit uploadTicketReady(m_purpose, payload);
    } else if (operation == Operation::UploadFileTicket) {
        putUpload(payload);
    } else if (operation == Operation::DownloadTicketOnly) {
        m_operation = Operation::None;
        const QUrl downloadUrl(payload.value(QStringLiteral("url")).toString());
        if (payload.value(QStringLiteral("method")).toString() != QStringLiteral("GET")
            || !validHttpUrl(downloadUrl)) {
            fail(QStringLiteral("download_ticket_invalid"), QStringLiteral("云端下载票据无效"));
            return;
        }
        finish(QStringLiteral("下载票据已就绪"));
        emit downloadTicketReady(m_purpose, payload);
    } else if (operation == Operation::DownloadTicket) {
        getDownload(payload);
    } else if (operation == Operation::CompletePhoto) {
        m_operation = Operation::None;
        finish(QStringLiteral("相机照片已在云端核验登记"));
        emit photoCompleted(payload);
    }
}

void AssetService::putUpload(const QJsonObject &ticket)
{
    const auto objectKey = ticket.value(QStringLiteral("object_key")).toString();
    const QUrl url(ticket.value(QStringLiteral("url")).toString());
    if (ticket.value(QStringLiteral("method")).toString() != QStringLiteral("PUT")
        || objectKey.isEmpty() || !validHttpUrl(url)) {
        m_operation = Operation::None;
        fail(QStringLiteral("upload_ticket_invalid"), QStringLiteral("云端上传票据无效"));
        return;
    }
    QNetworkRequest request(url);
    const auto headers = ticket.value(QStringLiteral("headers")).toObject();
    for (auto it = headers.begin(); it != headers.end(); ++it)
        request.setRawHeader(it.key().toUtf8(), it.value().toString().toUtf8());
    m_artifact = {{QStringLiteral("url"), QStringLiteral("cavo-object:") + objectKey},
                  {QStringLiteral("kind"), m_purpose},
                  {QStringLiteral("mime_type"), m_contentType},
                  {QStringLiteral("sha256"), QString::fromLatin1(
                       QCryptographicHash::hash(m_uploadBytes, QCryptographicHash::Sha256).toHex())},
                  {QStringLiteral("size_bytes"), m_uploadBytes.size()}};
    if (m_formatVersion > 0)
        m_artifact.insert(QStringLiteral("format_version"), m_formatVersion);
    m_operation = Operation::UploadFilePut;
    setState(QStringLiteral("uploading"), QStringLiteral("正在上传真实产物字节"));
    request.setTransferTimeout(15000);
    const auto correlation = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QJsonObject metadata{{"correlation_id", correlation}, {"operation", "artifact_put"},
        {"artifact_bytes", m_uploadBytes.size()}, {"ticket_purpose", m_purpose}, {"timeout_ms", 15000}};
    QElapsedTimer timer; timer.start(); emit diagnostic("asset_upload_sent", metadata);
    auto *reply = m_network.put(request, m_uploadBytes);
    m_activeReply = reply;
    connect(reply, &QNetworkReply::uploadProgress, this, [this, generation = m_transferGeneration](qint64 sent, qint64 total) {
        if (generation != m_transferGeneration) return;
        m_uploadedBytes = sent; m_uploadTotalBytes = total; emit progressChanged();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation = m_transferGeneration, metadata, timer] {
        auto record = metadata; record.insert("elapsed_ms", timer.elapsed());
        record.insert("http_status", reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt());
        if (reply->error() != QNetworkReply::NoError) record.insert("failure_code",
            reply->error() == QNetworkReply::TimeoutError ? "timeout" : "asset_upload_failed");
        emit diagnostic(generation == m_transferGeneration ? "asset_upload_ack" : "asset_upload_cancelled", record);
        if (generation != m_transferGeneration) { reply->deleteLater(); return; }
        handlePut(reply);
    });
}

void AssetService::handlePut(QNetworkReply *reply)
{
    const auto bytes = reply->readAll();
    const auto networkError = reply->error();
    const auto fallback = reply->errorString();
    reply->deleteLater();
    m_operation = Operation::None;
    if (networkError != QNetworkReply::NoError) {
        fail(QStringLiteral("asset_upload_failed"), responseError(bytes, fallback));
        return;
    }
    const auto purpose = m_purpose;
    const auto artifact = m_artifact;
    m_uploadBytes.clear();
    finish(QStringLiteral("真实产物已上传"));
    emit artifactUploaded(purpose, artifact);
}

void AssetService::getDownload(const QJsonObject &ticket)
{
    const QUrl url(ticket.value(QStringLiteral("url")).toString());
    if (ticket.value(QStringLiteral("method")).toString() != QStringLiteral("GET")
        || !validHttpUrl(url)) {
        m_operation = Operation::None;
        fail(QStringLiteral("download_ticket_invalid"), QStringLiteral("云端下载票据无效"));
        return;
    }
    m_operation = Operation::DownloadGet;
    setState(QStringLiteral("downloading"), QStringLiteral("正在下载社区工程产物"));
    auto *reply = m_network.get(QNetworkRequest(url));
    m_activeReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation = m_transferGeneration] {
        if (generation != m_transferGeneration) { reply->deleteLater(); return; }
        handleGet(reply);
    });
}

void AssetService::handleGet(QNetworkReply *reply)
{
    const auto bytes = reply->readAll();
    const auto networkError = reply->error();
    const auto fallback = reply->errorString();
    reply->deleteLater();
    m_operation = Operation::None;
    if (networkError != QNetworkReply::NoError) {
        fail(QStringLiteral("asset_download_failed"), responseError(bytes, fallback));
        return;
    }
    const auto expectedSize = m_artifact.value(QStringLiteral("size_bytes")).toLongLong();
    const auto expectedDigest = m_artifact.value(QStringLiteral("sha256")).toString();
    const auto digest = QString::fromLatin1(
        QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    if (bytes.size() != expectedSize || digest != expectedDigest) {
        fail(QStringLiteral("asset_integrity_failed"),
             QStringLiteral("社区工程下载后的大小或 SHA-256 不匹配"));
        return;
    }
    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        fail(QStringLiteral("asset_write_failed"), QStringLiteral("无法原子写入社区工程归档"));
        return;
    }
    finish(QStringLiteral("社区工程已下载并通过摘要校验"));
    emit artifactDownloaded(m_path, m_artifact);
}

void AssetService::finish(QString label)
{
    setState(QStringLiteral("ready"), std::move(label));
}

void AssetService::fail(QString code, QString message)
{
    m_operation = Operation::None;
    m_uploadBytes.clear();
    setState(QStringLiteral("error"), message);
    emit failed(code, message);
}

void AssetService::setState(QString state, QString label)
{
    if (m_state == state && m_statusLabel == label)
        return;
    m_state = std::move(state);
    m_statusLabel = std::move(label);
    emit stateChanged();
}

} // namespace cavo::community
