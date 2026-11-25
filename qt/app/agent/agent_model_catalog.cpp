#include "app/agent/agent_settings.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <cmath>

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

QJsonObject contextProfile(const QJsonObject &item)
{
    const auto profile = item.value("context_profile").toObject();
    const auto integer = [](const QJsonValue &value) {
        const auto number = value.toDouble(-1);
        return value.isDouble() && std::isfinite(number) && number >= 0
            && number <= 4294967295.0 && std::floor(number) == number;
    };
    if (!profile.isEmpty()) {
        if (integer(profile.value("effective_context_tokens"))
            && integer(profile.value("reserved_output_tokens"))
            && integer(profile.value("safety_margin_tokens"))
            && profile.value("effective_context_tokens").toDouble() > profile.value("reserved_output_tokens").toDouble()
            && !profile.value("estimator_id").toString().trimmed().isEmpty()) return profile;
        return {};
    }
    const auto declared = item.value("context_window").toDouble(
        item.value("context").toDouble(item.value("context_length").toDouble()));
    if (!std::isfinite(declared) || declared < 1024 || std::floor(declared) != declared) return {};
    // This existing host ceiling is a request limit, not an invented model capacity.
    const auto window = int(std::min(declared, 131072.0));
    return {{"effective_context_tokens", window}, {"reserved_output_tokens", std::min(4096, window / 4)},
        {"estimator_id", "compat_bytes_v1"}, {"safety_margin_tokens", 512}};
}
}

bool AgentSettings::catalogMatchesConfiguration() const
{
    return m_modelsConnection == connectionId(baseUrl(), apiKey());
}

QVariantList AgentSettings::discoveredCandidates(const QString &baseUrl, const QString &apiKey) const
{
    return !m_modelsLoading && m_modelsConnection == connectionId(baseUrl, apiKey)
        ? m_catalogCandidates.toVariantList() : QVariantList{};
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
    m_catalogCandidates = {};
    m_nonChatModels.clear();
    m_modelsStatus.clear();
    m_modelsLoading = false;
    emit modelsChanged();
    emit changed();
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
                QStringList models, nonChat;
                QJsonArray candidates;
                for (const auto &entry : object.value("data").toArray()) {
                    const auto item = entry.toObject();
                    const auto id = item.value("id").toString();
                    if (!id.isEmpty() && id.trimmed() == id && id.size() <= 256
                        && id.compare("auto", Qt::CaseInsensitive) != 0
                        && !id.contains('\n') && !id.contains('\r') && !id.contains(apiKey)) {
                        const auto capabilityObject = item.value("capabilities").toObject();
                        const auto type = item.value("type").toString().toLower();
                        if ((capabilityObject.contains("chat") && capabilityObject.value("chat") == false)
                            || QStringList{"image", "3d", "image_generation", "embedding", "audio", "video", "3d_generation"}.contains(type)) {
                            nonChat.append(id);
                            continue;
                        }
                        models.append(id);
                        QJsonArray capabilities;
                        for (const auto &capability : {"chat", "tools", "image", "reasoning_effort"})
                            if (capabilityObject.value(capability) == true || item.value("capabilities").toArray().contains(capability))
                                capabilities.append(capability);
                        // These gateway types and flags are explicit declarations,
                        // not deductions from model IDs or a health check.
                        if ((type == "dialogue" || type == "vlm") && !capabilities.contains("chat")) capabilities.append("chat");
                        if (capabilityObject.value("tool_calling") == true && !capabilities.contains("tools")) capabilities.append("tools");
                        if (type == "vlm" && !capabilities.contains("image")) capabilities.append("image");
                        // Keep known context even when chat/tools are undeclared.
                        // Empty capabilities never qualify an entry for Auto.
                        QJsonObject candidate{{"model", id}, {"priority", 0},
                            {"capabilities", capabilities}, {"source", "gateway"}};
                        const auto profile = contextProfile(item);
                        if (!profile.isEmpty()) candidate.insert("context_profile", profile);
                        candidates.append(candidate);
                    }
                }
                models.removeDuplicates();
                models.sort(Qt::CaseInsensitive);
                if (!models.isEmpty()) { m_models = models; m_catalogCandidates = candidates; }
                m_nonChatModels = nonChat;
                m_modelsStatus = models.isEmpty() ? QStringLiteral("未返回可用模型，可手动填写模型 ID")
                    : QStringLiteral("已读取 %1 个模型，请搜索并选择").arg(models.size());
            }
        }
        emit modelsChanged();
        emit changed();
    });
}
}
