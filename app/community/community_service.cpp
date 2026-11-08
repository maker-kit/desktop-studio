#include "app/community/community_service.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>

namespace cavo::community {

CommunityService::CommunityService(QObject *parent) : QObject(parent) {}
QString CommunityService::state() const { return m_state; }
QString CommunityService::statusLabel() const { return m_statusLabel; }
QVariantList CommunityService::works() const { return m_works; }
bool CommunityService::configured() const { return m_endpoint.isValid() && !m_endpoint.isEmpty(); }
QString CommunityService::endpoint() const { return m_endpoint.toString(); }

void CommunityService::setEndpoint(const QString &endpoint)
{
    const QUrl next(endpoint);
    if (next == m_endpoint)
        return;
    m_endpoint = next;
    m_works.clear();
    setState(configured() ? QStringLiteral("idle") : QStringLiteral("unconfigured"),
             configured() ? QStringLiteral("社区已配置，尚未加载")
                          : QStringLiteral("设置 CAVO_COMMUNITY_MCP_URL 后连接真实社区"));
    emit worksChanged();
    emit endpointChanged();
}

void CommunityService::listWorks(int offset, int limit)
{
    if (!configured()) {
        setState(QStringLiteral("unconfigured"), QStringLiteral("社区端点未配置，未发起网络请求"));
        return;
    }
    callTool(QStringLiteral("work.list"),
             {{QStringLiteral("offset"), qMax(0, offset)},
              {QStringLiteral("limit"), qBound(1, limit, 50)}});
}

void CommunityService::clearError()
{
    if (m_state == QStringLiteral("error"))
        setState(QStringLiteral("idle"), QStringLiteral("可以重试加载社区"));
}

void CommunityService::callTool(const QString &name, const QJsonObject &arguments)
{
    setState(QStringLiteral("loading"), QStringLiteral("正在从 Cavo 云读取作品"));
    QNetworkRequest request(m_endpoint);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setRawHeader("Accept", "application/json, text/event-stream");
    QJsonObject body{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                     {QStringLiteral("id"), static_cast<qint64>(++m_requestId)},
                     {QStringLiteral("method"), QStringLiteral("tools/call")},
                     {QStringLiteral("params"), QJsonObject{{QStringLiteral("name"), name},
                                                            {QStringLiteral("arguments"), arguments}}}};
    auto *reply = m_network.post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, name] { handleReply(reply, name); });
}

void CommunityService::handleReply(QNetworkReply *reply, const QString &toolName)
{
    const auto bytes = reply->readAll();
    const auto networkError = reply->error();
    const auto errorText = reply->errorString();
    reply->deleteLater();
    if (networkError != QNetworkReply::NoError) {
        setState(QStringLiteral("error"), QStringLiteral("社区请求失败：%1").arg(errorText));
        return;
    }

    auto document = QJsonDocument::fromJson(bytes);
    if (!document.isObject()) {
        setState(QStringLiteral("error"), QStringLiteral("社区返回了无法解析的响应"));
        return;
    }
    const auto root = document.object();
    if (root.contains(QStringLiteral("error"))) {
        setState(QStringLiteral("error"),
                 root.value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString());
        return;
    }
    auto result = root.value(QStringLiteral("result")).toObject();
    const auto content = result.value(QStringLiteral("content")).toArray();
    if (!content.isEmpty() && content.first().toObject().value(QStringLiteral("type")).toString() == QStringLiteral("text")) {
        const auto nested = QJsonDocument::fromJson(content.first().toObject().value(QStringLiteral("text")).toString().toUtf8());
        if (nested.isObject())
            result = nested.object();
    }
    if (toolName == QStringLiteral("work.list")) {
        const auto items = result.value(QStringLiteral("works")).toArray();
        m_works.clear();
        for (const auto &item : items)
            m_works.append(item.toObject().toVariantMap());
        emit worksChanged();
        setState(QStringLiteral("ready"),
                 m_works.isEmpty() ? QStringLiteral("社区暂无作品")
                                   : QStringLiteral("已加载 %1 个真实作品").arg(m_works.size()));
    }
}

void CommunityService::setState(QString state, QString label)
{
    if (m_state == state && m_statusLabel == label)
        return;
    m_state = std::move(state);
    m_statusLabel = std::move(label);
    emit stateChanged();
}

} // namespace cavo::community
