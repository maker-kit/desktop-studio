#include "app/agent/agent_settings.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

namespace cavo::agent {
namespace {
QByteArray connectionId(const QString &baseUrl, const QString &apiKey)
{
    QUrl url(baseUrl.trimmed());
    auto path = url.path();
    while (path.endsWith('/')) path.chop(1);
    if (path.endsWith(QStringLiteral("/chat/completions"))) path.chop(17);
    url.setPath(path + QStringLiteral("/models"));
    return QCryptographicHash::hash(url.toEncoded() + '\0' + apiKey.toUtf8(), QCryptographicHash::Sha256);
}
}

void AgentSettings::startModelDiscovery()
{
    if (m_startupDiscoveryStarted) return;
    m_startupDiscoveryStarted = true;
    if (!connectionConfigured()) return;
    QTimer::singleShot(0, this, [this] {
        if (connectionConfigured()) fetchModels(baseUrl(), apiKey());
    });
}

void AgentSettings::cancelModelDiscovery()
{
    if (m_modelsConnection != connectionId(baseUrl(), apiKey())) {
        invalidateModels();
        return;
    }
    ++m_modelsGeneration;
    if (m_modelsReply) m_modelsReply->abort();
    m_modelsReply = nullptr;
    m_modelsLoading = false;
    if (m_modelsStatus == QStringLiteral("正在读取可用模型…")) m_modelsStatus.clear();
    emit modelsChanged();
}

void AgentSettings::invalidateModels()
{
    ++m_modelsGeneration;
    if (m_modelsReply) m_modelsReply->abort();
    m_modelsReply = nullptr;
    m_modelsConnection.clear();
    m_models.clear();
    m_modelsStatus.clear();
    m_modelsLoading = false;
    emit modelsChanged();
}

void AgentSettings::fetchModels(const QString &baseUrl, const QString &apiKey)
{
    if (!validate(baseUrl, {}, apiKey).isEmpty()) {
        invalidateModels();
        m_modelsStatus = QStringLiteral("请先填写有效的 Base URL 和 API Key");
        emit modelsChanged();
        return;
    }
    QUrl url(baseUrl.trimmed());
    auto path = url.path();
    while (path.endsWith('/')) path.chop(1);
    if (path.endsWith(QStringLiteral("/chat/completions"))) path.chop(17);
    url.setPath(path + QStringLiteral("/models"));
    const auto connection = connectionId(baseUrl, apiKey);
    if (connection != m_modelsConnection) {
        invalidateModels();
        m_modelsConnection = connection;
    } else {
        // Refresh keeps the last usable catalog until a nonempty replacement arrives.
        ++m_modelsGeneration;
        if (m_modelsReply) m_modelsReply->abort();
        m_modelsReply = nullptr;
    }
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(15000);
    request.setRawHeader("Authorization", "Bearer " + apiKey.toUtf8());
    request.setRawHeader("Accept", "application/json");
    if (!m_network) m_network = new QNetworkAccessManager(this);
    auto *reply = m_network->get(request);
    m_modelsReply = reply;
    m_modelsLoading = true;
    m_modelsStatus = QStringLiteral("正在读取可用模型…");
    emit modelsChanged();
    const auto generation = m_modelsGeneration;
    reply->setReadBufferSize(1024 * 1024 + 1);
    connect(reply, &QNetworkReply::readyRead, reply, [reply] {
        if (reply->bytesAvailable() > 1024 * 1024) reply->abort();
    });
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received, qint64) {
        if (received > 1024 * 1024) { reply->setProperty("catalogTooLarge", true); reply->abort(); }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation, apiKey] {
        reply->deleteLater();
        if (generation != m_modelsGeneration) return;
        m_modelsReply = nullptr;
        m_modelsLoading = false;
        const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 401 || status == 403) m_modelsStatus = QStringLiteral("认证失败，请检查 API Key 和访问权限");
        else if (status == 404 || status == 405) m_modelsStatus = QStringLiteral("网关未提供模型列表，可手动填写模型 ID");
        else if (reply->error() != QNetworkReply::NoError || status != 200)
            m_modelsStatus = QStringLiteral("模型列表读取失败，请检查地址或网络后重试；也可手动填写模型 ID");
        else {
            const auto bytes = reply->read(1024 * 1024 + 1);
            QJsonParseError error;
            const auto object = QJsonDocument::fromJson(bytes, &error).object();
            if (bytes.size() > 1024 * 1024 || error.error != QJsonParseError::NoError || !object.value("data").isArray())
                m_modelsStatus = QStringLiteral("网关返回的模型列表格式无效，可手动填写模型 ID");
            else {
                QStringList models;
                for (const auto &entry : object.value("data").toArray()) {
                    const auto id = entry.toObject().value("id").toString();
                    if (!id.isEmpty() && id.trimmed() == id && id.size() <= 256
                        && !id.contains('\n') && !id.contains('\r') && !id.contains(apiKey))
                        models.append(id);
                }
                models.removeDuplicates();
                models.sort(Qt::CaseInsensitive);
                if (!models.isEmpty()) m_models = models;
                m_modelsStatus = models.isEmpty() ? QStringLiteral("未返回可用模型，可手动填写模型 ID")
                    : QStringLiteral("已读取 %1 个模型，请搜索并选择").arg(models.size());
            }
        }
        emit modelsChanged();
    });
}
}
