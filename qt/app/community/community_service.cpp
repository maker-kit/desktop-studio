#include "app/community/community_service.h"
#include "app/community/example_projects.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>

#include <utility>

namespace {

constexpr auto kLegacyProtocolVersion = "2025-11-25";

QJsonObject parseJsonRpcResponse(const QByteArray &bytes)
{
    const auto direct = QJsonDocument::fromJson(bytes);
    if (direct.isObject())
        return direct.object();

    // maker-cloud defaults to Streamable HTTP SSE responses.
    QByteArray eventData;
    const auto lines = bytes.split('\n');
    for (QByteArray line : lines) {
        if (line.endsWith('\r'))
            line.chop(1);
        if (line.startsWith("data:")) {
            auto value = line.mid(5);
            if (value.startsWith(' '))
                value.remove(0, 1);
            if (!eventData.isEmpty())
                eventData.append('\n');
            eventData.append(value);
            continue;
        }
        if (line.isEmpty() && !eventData.isEmpty()) {
            const auto event = QJsonDocument::fromJson(eventData);
            if (event.isObject())
                return event.object();
            eventData.clear();
        }
    }
    const auto trailing = QJsonDocument::fromJson(eventData);
    return trailing.isObject() ? trailing.object() : QJsonObject{};
}

QString toolErrorMessage(const QJsonObject &result)
{
    const auto content = result.value(QStringLiteral("content")).toArray();
    for (const auto &entry : content) {
        const auto object = entry.toObject();
        if (object.value(QStringLiteral("type")).toString() == QStringLiteral("text")) {
            const auto text = object.value(QStringLiteral("text")).toString();
            if (!text.isEmpty())
                return text;
        }
    }
    return QStringLiteral("社区工具调用失败");
}

QJsonObject toolPayload(const QJsonObject &result)
{
    const auto structured = result.value(QStringLiteral("structuredContent"));
    if (structured.isObject())
        return structured.toObject();

    // Older servers encode typed output into a text content item.
    const auto content = result.value(QStringLiteral("content")).toArray();
    for (const auto &entry : content) {
        const auto object = entry.toObject();
        if (object.value(QStringLiteral("type")).toString() != QStringLiteral("text"))
            continue;
        const auto nested = QJsonDocument::fromJson(
            object.value(QStringLiteral("text")).toString().toUtf8());
        if (nested.isObject())
            return nested.object();
    }
    return {};
}

bool validStudioArtifacts(const QVariantList &artifacts)
{
    static const QRegularExpression objectRef(
        QStringLiteral("^cavo-object:owners/[0-9a-f]{64}/[0-9a-f]{32}$"));
    static const QRegularExpression digest(QStringLiteral("^[0-9a-f]{64}$"));
    if (artifacts.size() != 2)
        return false;
    bool project = false;
    bool thumbnail = false;
    for (const auto &value : artifacts) {
        const auto artifact = value.toMap();
        const auto kind = artifact.value(QStringLiteral("kind")).toString();
        if (!objectRef.match(artifact.value(QStringLiteral("url")).toString()).hasMatch()
            || !digest.match(artifact.value(QStringLiteral("sha256")).toString()).hasMatch()
            || artifact.value(QStringLiteral("size_bytes")).toLongLong() <= 0)
            return false;
        if (kind == QStringLiteral("project") && !project) {
            project = artifact.value(QStringLiteral("mime_type")).toString()
                    == QStringLiteral("application/zip")
                && artifact.value(QStringLiteral("format_version")).toInt() > 0;
            if (!project)
                return false;
        } else if (kind == QStringLiteral("thumbnail") && !thumbnail) {
            thumbnail = artifact.value(QStringLiteral("mime_type")).toString()
                    == QStringLiteral("image/png")
                && !artifact.contains(QStringLiteral("format_version"));
            if (!thumbnail)
                return false;
        } else {
            return false;
        }
    }
    return project && thumbnail;
}

} // namespace

namespace cavo::community {

CommunityService::CommunityService(QObject *parent) : QObject(parent), m_localExamples(readExampleProjects()) {}
QString CommunityService::state() const { return m_state; }
QString CommunityService::statusLabel() const { return m_statusLabel; }
QVariantList CommunityService::works() const { return m_works; }
int CommunityService::totalWorks() const { return m_totalWorks; }
QVariantList CommunityService::localExamples() const { return m_localExamples; }
QVariantMap CommunityService::localExample(const QString &workId) const
{
    for (const auto &value : m_localExamples)
        if (value.toMap().value(QStringLiteral("work_id")).toString() == workId)
            return value.toMap();
    return {};
}
QVariantMap CommunityService::workDetail() const { return m_workDetail; }
bool CommunityService::workDetailOpenable() const
{
    return !workDetailImportArtifact().isEmpty();
}

QVariantMap CommunityService::workDetailImportArtifact() const
{
    if (m_workDetail.value("work_id").toString().isEmpty()) return {};
    static const QRegularExpression objectRef(QStringLiteral("^cavo-object:owners/[0-9a-f]{64}/[0-9a-f]{32}$"));
    static const QRegularExpression digest(QStringLiteral("^[0-9a-f]{64}$"));
    const bool model = m_workDetail.value("support").toString() == "asset";
    const auto artifacts = m_workDetail.value("artifacts").toList();
    QVariantMap selected;
    int matches = 0, thumbnails = 0;
    bool valid = false;
    for (const auto &value : artifacts) {
        const auto artifact = value.toMap();
        const auto kind = artifact.value("kind").toString();
        if (kind == "thumbnail") ++thumbnails;
        if (kind != (model ? "model" : "project")) continue;
        ++matches;
        selected = artifact;
        const auto mime = artifact.value("mime_type").toString();
        const auto byteCount = QJsonValue::fromVariant(artifact.value("size_bytes"));
        const auto size = byteCount.toInteger(-1);
        valid = (model ? (mime == "model/gltf-binary" || mime == "model/gltf+json")
                         && !artifact.contains("format_version")
                       : mime == "application/zip" && artifact.value("format_version").toInt() > 0)
            && byteCount.isDouble() && size > 0 && size <= 256LL * 1024 * 1024
            && objectRef.match(artifact.value("url").toString()).hasMatch()
            && digest.match(artifact.value("sha256").toString()).hasMatch();
    }
    if (model && (artifacts.size() != 2 || thumbnails != 1)) return {};
    return matches == 1 && valid ? selected : QVariantMap{};
}
QString CommunityService::lastPublishedWorkId() const { return m_lastPublishedWorkId; }
bool CommunityService::configured() const { return m_endpoint.isValid() && !m_endpoint.isEmpty(); }
bool CommunityService::authenticated() const { return !m_accessToken.isEmpty(); }
QString CommunityService::endpoint() const { return m_endpoint.toString(); }

void CommunityService::setEndpoint(const QString &endpoint)
{
    const QUrl next(endpoint.trimmed());
    if (next == m_endpoint)
        return;
    m_endpoint = next;
    resetSession();
    m_works.clear();
    m_totalWorks = -1;
    m_nextListOffset = 0;
    m_workDetail.clear();
    m_coverQueue.clear();
    m_lastPublishedWorkId.clear();
    setState(configured() ? QStringLiteral("idle") : QStringLiteral("unconfigured"),
             configured() ? QStringLiteral("社区已配置，尚未加载")
                          : QStringLiteral("设置 CAVO_COMMUNITY_MCP_URL 后连接真实社区"));
    emit worksChanged();
    emit workDetailChanged();
    emit lastPublishedWorkIdChanged();
    emit endpointChanged();
}

void CommunityService::setAccessToken(const QString &accessToken)
{
    const auto next = accessToken.trimmed();
    if (next == m_accessToken)
        return;
    m_accessToken = next;
    emit authenticationChanged();
}

void CommunityService::setConfigurationError(const QString &message)
{
    resetSession();
    fail(message);
}

void CommunityService::listWorks(int offset, int limit)
{
    if (offset > 0 && offset != m_nextListOffset) {
        fail(QStringLiteral("社区分页位置已变化，请重新浏览"));
        return;
    }
    if (offset <= 0) {
        for (auto it = m_coverStates.begin(); it != m_coverStates.end();) {
            if (it.value() == "error") it = m_coverStates.erase(it);
            else ++it;
        }
    }
    callTool(QStringLiteral("work.list"),
             {{QStringLiteral("offset"), qMax(0, offset)},
              {QStringLiteral("limit"), qBound(1, limit, 50)}});
}

void CommunityService::getWork(const QString &workId)
{
    const auto normalized = workId.trimmed();
    if (normalized.isEmpty()) {
        fail(QStringLiteral("作品标识不能为空"));
        return;
    }
    if (m_activeTool != "work.publish" && m_pendingTool != "work.publish") {
        m_workDetail.clear();
        emit workDetailChanged();
    }
    callTool(QStringLiteral("work.get"), {{QStringLiteral("work_id"), normalized}});
}

void CommunityService::publishWork(const QString &title, const QString &description,
                                   const QVariantList &artifacts, const QString &clientPublishId)
{
    if (!authenticated()) {
        fail(QStringLiteral("社区账号未登录，不能发布"));
        return;
    }
    if (title.trimmed().isEmpty() || !validStudioArtifacts(artifacts)) {
        fail(QStringLiteral("发布必须包含一个工程归档和一个 PNG 缩略图的受信对象引用"));
        return;
    }
    QJsonArray artifactArray;
    for (const auto &artifact : artifacts) {
        const auto object = QJsonObject::fromVariantMap(artifact.toMap());
        if (!object.isEmpty())
            artifactArray.append(object);
    }
    if (artifactArray.isEmpty()) {
        fail(QStringLiteral("发布产物引用无效"));
        return;
    }
    const auto publishId = clientPublishId.isEmpty()
        ? QUuid::createUuid().toString(QUuid::WithoutBraces)
        : clientPublishId;
    QJsonObject arguments{{QStringLiteral("token"), m_accessToken},
                          {QStringLiteral("title"), title.trimmed()},
                          {QStringLiteral("description"), description},
                          {QStringLiteral("artifacts"), artifactArray},
                          {QStringLiteral("client_publish_id"), publishId}};
    callTool(QStringLiteral("work.publish"), arguments);
}

void CommunityService::clearError()
{
    if (m_state == QStringLiteral("error"))
        setState(QStringLiteral("idle"), QStringLiteral("可以重试社区操作"));
}

void CommunityService::callTool(const QString &name, const QJsonObject &arguments)
{
    if (!configured()) {
        setState(QStringLiteral("unconfigured"), QStringLiteral("社区端点未配置，未发起网络请求"));
        return;
    }
    if (m_requestActive || !m_pendingTool.isEmpty()) {
        if (name == "work.publish" || m_activeTool == "work.publish" || m_pendingTool == "work.publish") {
            setState(QStringLiteral("loading"), QStringLiteral("已有社区请求正在处理"));
            return;
        }
        // A newer browse intent supersedes reads, including an unfinished handshake.
        ++m_generation;
        m_requestActive = false;
        m_activeTool.clear();
        m_activeArguments = {};
    }
    m_pendingTool = name;
    m_pendingArguments = arguments;
    setState(QStringLiteral("loading"), QStringLiteral("正在连接 Cavo 云社区"));
    if (m_protocolVersion.isEmpty())
        initializeSession();
    else
        sendPendingTool();
}

void CommunityService::initializeSession()
{
    QJsonObject body{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                     {QStringLiteral("id"), static_cast<qint64>(++m_requestId)},
                     {QStringLiteral("method"), QStringLiteral("initialize")},
                     {QStringLiteral("params"),
                      QJsonObject{{QStringLiteral("protocolVersion"),
                                   QString::fromLatin1(kLegacyProtocolVersion)},
                                  {QStringLiteral("capabilities"), QJsonObject{}},
                                  {QStringLiteral("clientInfo"),
                                   QJsonObject{{QStringLiteral("name"), QStringLiteral("cavo-studio")},
                                               {QStringLiteral("version"), QStringLiteral("0.1.0")}}}}}};
    postJson(body, ReplyKind::Initialize);
}

void CommunityService::sendInitialized()
{
    QJsonObject body{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                     {QStringLiteral("method"), QStringLiteral("notifications/initialized")},
                     {QStringLiteral("params"), QJsonObject{}}};
    postJson(body, ReplyKind::Initialized);
}

void CommunityService::sendPendingTool()
{
    if (m_pendingTool.isEmpty()) {
        fail(QStringLiteral("社区请求状态无效"));
        return;
    }
    m_activeTool = m_pendingTool;
    m_activeArguments = m_pendingArguments;
    m_pendingTool.clear();
    QJsonObject body{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                     {QStringLiteral("id"), static_cast<qint64>(++m_requestId)},
                     {QStringLiteral("method"), QStringLiteral("tools/call")},
                     {QStringLiteral("params"),
                      QJsonObject{{QStringLiteral("name"), m_activeTool},
                                  {QStringLiteral("arguments"), m_pendingArguments}}}};
    m_pendingArguments = {};
    postJson(body, ReplyKind::Tool);
}

void CommunityService::postJson(const QJsonObject &body, ReplyKind kind)
{
    QNetworkRequest request(m_endpoint);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setRawHeader("Accept", "application/json, text/event-stream");
    if (!m_protocolVersion.isEmpty())
        request.setRawHeader("Mcp-Protocol-Version", m_protocolVersion.toUtf8());
    if (!m_sessionId.isEmpty())
        request.setRawHeader("Mcp-Session-Id", m_sessionId.toUtf8());
    m_requestActive = true;
    auto *reply = m_network.post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    const auto generation = m_generation;
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, kind, generation] {
                if (generation != m_generation) { reply->deleteLater(); return; }
                handleReply(reply, kind);
            });
}

void CommunityService::handleReply(QNetworkReply *reply, ReplyKind kind)
{
    const auto bytes = reply->readAll();
    const auto networkError = reply->error();
    const auto errorText = reply->errorString();
    const auto responseSession = QString::fromUtf8(reply->rawHeader("Mcp-Session-Id"));
    reply->deleteLater();
    m_requestActive = false;

    if (networkError != QNetworkReply::NoError) {
        resetSession();
        fail(QStringLiteral("社区请求失败：%1").arg(errorText));
        return;
    }
    if (kind == ReplyKind::Initialized) {
        sendPendingTool();
        return;
    }

    const auto root = parseJsonRpcResponse(bytes);
    if (root.isEmpty()) {
        resetSession();
        fail(QStringLiteral("社区返回了无法解析的 MCP 响应"));
        return;
    }
    if (root.contains(QStringLiteral("error"))) {
        const auto message = root.value(QStringLiteral("error")).toObject()
                                 .value(QStringLiteral("message")).toString();
        resetSession();
        fail(message.isEmpty() ? QStringLiteral("社区 MCP 请求失败") : message);
        return;
    }

    const auto result = root.value(QStringLiteral("result")).toObject();
    if (kind == ReplyKind::Initialize) {
        const auto negotiated = result.value(QStringLiteral("protocolVersion")).toString();
        if (negotiated.isEmpty() || responseSession.isEmpty()) {
            resetSession();
            fail(QStringLiteral("社区 MCP 未返回协议版本或会话标识"));
            return;
        }
        m_protocolVersion = negotiated;
        m_sessionId = responseSession;
        sendInitialized();
        return;
    }
    handleToolResult(result);
}

void CommunityService::handleToolResult(const QJsonObject &result)
{
    const auto generation = m_generation;
    const auto tool = std::exchange(m_activeTool, QString{});
    const auto arguments = std::exchange(m_activeArguments, QJsonObject{});
    if (result.value(QStringLiteral("isError")).toBool()) {
        fail(toolErrorMessage(result));
        return;
    }
    const auto payload = toolPayload(result);
    if (payload.isEmpty()) {
        fail(QStringLiteral("社区工具未返回结构化结果"));
        return;
    }

    if (tool == QStringLiteral("work.list")) {
        if (!payload.value("items").isArray()) {
            fail(QStringLiteral("社区列表格式无效"));
            return;
        }
        const auto items = payload.value(QStringLiteral("items")).toArray();
        const auto offset = arguments.value("offset").toInt();
        const auto limit = arguments.value("limit").toInt();
        if (items.size() > limit) {
            fail(QStringLiteral("社区列表超出请求页大小"));
            return;
        }
        QSet<QString> ids;
        if (offset != 0)
            for (const auto &work : m_works) ids.insert(work.toMap().value("work_id").toString());
        QVariantList additions;
        for (const auto &item : items) {
            const auto id = item.toObject().value("work_id").toString();
            if (id.isEmpty()) { fail(QStringLiteral("社区列表缺少作品标识")); return; }
            if (!ids.contains(id)) { ids.insert(id); additions.append(item.toObject().toVariantMap()); }
        }
        if (offset == 0) m_works.clear();
        m_works.append(additions);
        m_nextListOffset = offset + items.size();
        m_totalWorks = items.size() < limit ? m_works.size() : -1;
        prepareCovers();
        emit worksChanged();
        if (generation != m_generation || m_requestActive) return;
        if (items.size() == limit) {
            if (additions.isEmpty()) { fail(QStringLiteral("社区分页未返回新的作品，请重试")); return; }
            callTool("work.list", {{"offset", m_nextListOffset}, {"limit", limit}});
            return;
        }
        setState(QStringLiteral("ready"),
                 m_works.isEmpty() ? QStringLiteral("社区暂无作品")
                                   : QStringLiteral("社区作品 · %1 件").arg(m_works.size()));
        return;
    }
    if (tool == QStringLiteral("work.get")) {
        if (payload.value("work_id").toString() != arguments.value("work_id").toString()) {
            fail(QStringLiteral("社区返回的作品与请求不一致"));
            return;
        }
        m_workDetail = payload.toVariantMap();
        prepareCovers();
        emit workDetailChanged();
        if (generation != m_generation || m_requestActive) return;
        setState(QStringLiteral("ready"), QStringLiteral("作品详情已加载"));
        return;
    }
    if (tool == QStringLiteral("work.publish")) {
        m_lastPublishedWorkId = payload.value(QStringLiteral("work_id")).toString();
        if (m_lastPublishedWorkId.isEmpty()) {
            fail(QStringLiteral("社区发布未返回作品标识"));
            return;
        }
        emit lastPublishedWorkIdChanged();
        emit workPublished(m_lastPublishedWorkId);
        setState(QStringLiteral("ready"), QStringLiteral("作品已发布并获得云端标识"));
        return;
    }
    fail(QStringLiteral("社区返回了未知工具结果"));
}

void CommunityService::resetSession()
{
    ++m_generation;
    m_sessionId.clear();
    m_protocolVersion.clear();
    m_pendingTool.clear();
    m_pendingArguments = {};
    m_activeTool.clear();
    m_activeArguments = {};
    m_requestActive = false;
}

void CommunityService::fail(QString message)
{
    ++m_generation;
    m_requestActive = false;
    m_pendingTool.clear();
    m_pendingArguments = {};
    m_activeTool.clear();
    m_activeArguments = {};
    setState(QStringLiteral("error"), std::move(message));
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
