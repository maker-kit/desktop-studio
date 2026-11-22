#include "app/agent/mako_worker.h"

#include <QDir>
#include <QJsonDocument>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QtEndian>
#include <cstring>

namespace cavo::agent {
namespace {

template<typename Function>
bool resolve(QLibrary &library, const char *symbol, Function &function)
{
    function = reinterpret_cast<Function>(library.resolve(symbol));
    return function != nullptr;
}

QJsonObject coreHostResult(QJsonObject result)
{
    // Core accepts a closed error enum; keep the domain code as model-readable detail.
    if (result.value("ok").toBool()) return result;
    auto error = result.value("error").toObject();
    const auto domain = error.value("code").toString();
    if (QStringList{"invalid_arguments", "conflict", "permission_denied", "cancelled", "timeout", "unavailable", "failed"}.contains(domain))
        return result;
    QString code = "failed";
    if (domain == "revision_conflict" || domain == "inactive_context") code = "conflict";
    else if (domain == "unsupported_scope" || domain == "read_only" || domain == "process_read_only") code = "permission_denied";
    else if (domain.startsWith("invalid_") || domain == "operation_rejected") code = "invalid_arguments";
    else if (domain == "host_timeout") code = "timeout";
    else if (domain == "host_busy" || domain == "unsupported" || domain == "operation_unavailable"
             || domain == "tool_not_available" || domain == "unsaved_ink" || domain.endsWith("_unavailable")) code = "unavailable";
    else error.insert("retryable", false);
    auto details = error.value("details").toObject();
    details.insert("studio_code", domain);
    error.insert("code", code); error.insert("details", details);
    result.insert("error", error);
    return result;
}

} // namespace

MakoWorker::MakoWorker(Config config, QObject *parent)
    : QObject(parent), m_config(std::move(config)), m_library(m_config.libraryPath)
{
    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(30);
    connect(m_pollTimer, &QTimer::timeout, this, &MakoWorker::poll);
}

MakoWorker::~MakoWorker()
{
    m_pollTimer->stop();
    destroyRun();
    destroyEngine();
}

void MakoWorker::initializeRuntime()
{
    initialize();
}

void MakoWorker::submit(const QString &text, const QByteArray &image, const QString &mime,
                        const AgentConfiguration &configuration, const QJsonObject &context)
{
    if (text.trimmed().isEmpty())
        return;
    if (m_run) {
        emit failed(QStringLiteral("agent_busy"), QStringLiteral("当前 AI 回合仍在运行"));
        return;
    }
    if (!image.isEmpty() && (image.size() > 8 * 1024 * 1024
                            || (mime != QStringLiteral("image/png") && mime != QStringLiteral("image/jpeg")))) {
        emit failed(QStringLiteral("agent_image"), QStringLiteral("图片格式或大小无效"));
        return;
    }
    if (!configuration.apiKey.isEmpty() && !m_secrets.contains(configuration.apiKey))
        m_secrets.append(configuration.apiKey);
    if (!configuration.complete()) {
        emit failed(QStringLiteral("agent_configuration"), QStringLiteral("请在设置 → AI 模型中填写 Base URL、模型 ID 和 API Key"));
        return;
    }
    if (!image.isEmpty() && !configuration.imageSupport) {
        emit failed(QStringLiteral("agent_images_disabled"), QStringLiteral("所选模型未启用图片输入，请在设置 → AI 模型中启用或移除图片"));
        return;
    }
    if (!m_engine) m_config.model = configuration;
    if (!initialize() || !applyConfiguration(configuration))
        return;

    auto bytes = text.toUtf8();
    if (!context.isEmpty()) {
        auto hint = context;
        // Freeze only actionable scope/revision/capability hints. Full scene,
        // counts, design and live status remain available via the existing tools;
        // no geometry or duplicate context identifiers belong in every user turn.
        for (const auto &key : {"device", "cam", "furniture_params", "panel_design", "context_id", "project", "node_count", "object_count"}) hint.remove(key);
        if (hint.value("scene_revision") == hint.value("revision")) hint.remove("scene_revision");
        const auto capabilities = hint.value("capabilities").toObject();
        QJsonObject available;
        for (const auto &key : {"text_edit", "furniture_edit_scope"})
            if (capabilities.contains(key)) available.insert(key, capabilities.value(key));
        if (available.isEmpty()) hint.remove("capabilities"); else hint.insert("capabilities", available);
        if (hint.contains("surface")) {
            auto surface = hint.value("surface").toObject();
            // The selected node identifies the plate to the model. Binding IDs
            // stay in the full frozen host context; no tool accepts them as input.
            surface.remove("id"); surface.remove("node_id"); surface.remove("boundsMm");
            hint.insert("surface", surface);
            available.remove("text_edit"); // surface.editable is the same fact.
            available.remove("furniture_edit_scope"); // Furniture edits need 3D, not this surface.
            if (available.isEmpty()) hint.remove("capabilities"); else hint.insert("capabilities", available);
        }
        bytes += "\n\n<maker_context>\n" + QJsonDocument(hint).toJson(QJsonDocument::Compact)
            + "\n</maker_context>";
    }
    MakoRun *run = nullptr;
    int32_t code;
    QByteArray frame(4, '\0'); // Empty image frame is valid for text-only *_with_options.
    if (!image.isEmpty()) {
        // Snapshot bytes travel inline; the worker never reopens the user's file.
        const auto encoded = image.toBase64();
        const auto mimeBytes = mime.toUtf8();
        frame.resize(4 + 1 + 2 + mimeBytes.size() + 4 + encoded.size());
        auto *cursor = reinterpret_cast<uchar *>(frame.data());
        qToLittleEndian<quint32>(1, cursor); cursor += 4;
        *cursor++ = 1;
        qToLittleEndian<quint16>(mimeBytes.size(), cursor); cursor += 2;
        memcpy(cursor, mimeBytes.constData(), mimeBytes.size()); cursor += mimeBytes.size();
        qToLittleEndian<quint32>(encoded.size(), cursor); cursor += 4;
        memcpy(cursor, encoded.constData(), encoded.size());
    }
    if (configuration.automatic) {
        const auto submit = m_hasSubmitted ? m_continueOptions : m_submitOptions;
        if (!submit) { emit failed("mako_upgrade_required", "Auto requires model routing options"); return; }
        auto routing = configuration.coreOptions().value("routing").toObject();
        QJsonArray requirements{"chat"};
        if (!m_config.toolManifest.value("tools").toArray().isEmpty()) requirements.append("tools");
        if (!image.isEmpty()) requirements.append("image");
        routing.insert("requires", requirements);
        const auto options = QJsonDocument(QJsonObject{{"routing", routing}}).toJson(QJsonDocument::Compact);
        code = submit(m_engine, reinterpret_cast<const uint8_t *>(bytes.constData()), bytes.size(),
            reinterpret_cast<const uint8_t *>(frame.constData()), frame.size(),
            reinterpret_cast<const uint8_t *>(options.constData()), options.size(), &run);
    } else if (!image.isEmpty()) {
        const auto submit = m_hasSubmitted ? m_continueInput : m_submitInput;
        if (!submit) { emit failed("agent_images_unavailable", "Image input ABI unavailable"); return; }
        code = submit(m_engine, reinterpret_cast<const uint8_t *>(bytes.constData()), bytes.size(),
            reinterpret_cast<const uint8_t *>(frame.constData()), frame.size(), &run);
    } else {
        code = m_hasSubmitted
            ? m_continue(m_engine, reinterpret_cast<const uint8_t *>(bytes.constData()), bytes.size(), &run)
            : m_submit(m_engine, reinterpret_cast<const uint8_t *>(bytes.constData()), bytes.size(), &run);
    }
    if (code != MAKO_OK || !run) {
        emit failed(QStringLiteral("agent_submit"), lastError());
        return;
    }
    m_run = run;
    m_hasSubmitted = true;
    m_terminalSeen = false;
    emit runStarted();
    m_pollTimer->start();
}

void MakoWorker::completeTool(const QString &requestId, const QJsonObject &result)
{
    if (!m_engine || !m_run)
        return;
    const auto requestBytes = requestId.toUtf8();
    const auto resultBytes = QJsonDocument(coreHostResult(result)).toJson(QJsonDocument::Compact);
    const auto code = m_completeHostTool(
        m_engine, reinterpret_cast<const std::uint8_t *>(requestBytes.constData()), requestBytes.size(),
        reinterpret_cast<const std::uint8_t *>(resultBytes.constData()), resultBytes.size());
    if (code != MAKO_OK)
        failRun(QStringLiteral("host_tool_complete"), lastError());
    else if (!result.value("ok").toBool() && result.value("error").toObject().value("details").toObject().value("stop_turn").toBool())
        cancel();
}

void MakoWorker::cancel()
{
    if (m_run && m_cancel(m_run) != MAKO_OK)
        failRun(QStringLiteral("agent_cancel"), lastError());
}

void MakoWorker::close()
{
    m_pollTimer->stop();
    if (m_run)
        m_cancel(m_run);
    destroyRun();
    destroyEngine();
}

void MakoWorker::startNewConversation()
{
    if (m_run || !m_engine) {
        emit failed("agent_conversation_reset", QStringLiteral("当前会话尚不能重新开启"));
        return;
    }
    QTemporaryDir directory(m_config.taskDirectory + "/conversation-XXXXXX");
    if (!directory.isValid()) {
        emit failed("agent_conversation_reset", QStringLiteral("无法创建新对话，旧记录保留"));
        return;
    }
    MakoEngine *candidate = nullptr;
    if (!createCandidate(m_config.model, directory.path(), {}, &candidate)) return;
    m_pollTimer->stop();
    m_engineDestroy(m_engine);
    m_engine = candidate;
    m_hasSubmitted = false;
    m_terminalSeen = false;
    directory.setAutoRemove(false);
    emit conversationStarted();
}

void MakoWorker::poll()
{
    if (!m_engine)
        return;

    for (int count = 0; count < 32; ++count) {
        int32_t code = MAKO_POLL_EMPTY;
        const auto bytes = pollBytes(m_pollHostTool, m_engine, code);
        if (code == MAKO_POLL_EMPTY)
            break;
        if (code != MAKO_POLL_OK) {
            failRun(QStringLiteral("host_tool_poll"), lastError());
            return;
        }
        const auto message = QJsonDocument::fromJson(bytes).object();
        const auto requestId = message.value(QStringLiteral("request_id")).toString();
        if (requestId.isEmpty() || !message.value("type").isString()) {
            failRun("agent_protocol", "invalid host-tool envelope");
            return;
        }
        if (message.value(QStringLiteral("type")).toString() == QStringLiteral("call")) {
            QJsonObject metadata{{"phase", "tool_dispatched"}};
            for (const auto &key : {"run_id", "call_id", "request_id", "tool"}) metadata.insert(key, message.value(key));
            emit diagnosticEvent(metadata);
            emit hostToolRequested(requestId, message.value(QStringLiteral("tool")).toString(),
                                   message.value(QStringLiteral("arguments")).toObject());
        } else if (message.value(QStringLiteral("type")).toString() == QStringLiteral("cancel"))
            emit hostToolCancelled(requestId);
    }

    if (!m_run)
        return;
    for (int count = 0; count < 64; ++count) {
        int32_t code = MAKO_POLL_EMPTY;
        const auto bytes = pollBytes(m_pollEvent, m_run, code);
        if (code == MAKO_POLL_EMPTY)
            break;
        if (code == MAKO_POLL_CLOSED) {
            if (!m_terminalSeen)
                emit failed(QStringLiteral("agent_stream_closed"),
                            QStringLiteral("mako-core 在终态事件前关闭了事件流"));
            destroyRun();
            m_pollTimer->stop();
            break;
        }
        if (code != MAKO_POLL_OK) {
            failRun(QStringLiteral("agent_event_poll"), lastError());
            return;
        }
        const auto envelope = QJsonDocument::fromJson(bytes).object();
        const auto event = redact(envelope.value(QStringLiteral("event"))).toObject();
        const auto type = event.value(QStringLiteral("type")).toString();
        if (type.isEmpty()) {
            failRun("agent_protocol", "invalid event envelope");
            return;
        }
        if (type == "model_usage" || type == "model_route" || type == "error" || type == "done"
            || type == "action_request" || type == "action_result") {
            QJsonObject metadata{{"run_id", envelope.value("run_id")},
                {"phase", type == "action_request" ? "tool_requested" : type == "action_result" ? "tool_completed" : type == "model_route" ? "model_route" : "model"}};
            for (const auto &key : {"request_id", "attempt_id", "call_id", "tool", "state", "purpose", "http_status", "retryable", "stage"})
                if (event.contains(key)) metadata.insert(key, event.value(key));
            if (type == "error") {
                metadata.insert("code", event.value("reason").toString(event.value("code").toString()));
                metadata.insert("state", "failed");
            }
            if (type == "model_route" && !event.value("reason").isNull()) metadata.insert("code", event.value("reason"));
            if (type == "action_result") {
                metadata.insert("state", event.value("is_error").toBool() ? "error" : "done");
                if (event.value("is_error").toBool()) metadata.insert("code", event.value("error_reason").toString("tool_failed"));
            }
            emit diagnosticEvent(metadata);
        }
        if (type == QStringLiteral("done") || type == QStringLiteral("error"))
            m_terminalSeen = true;
        emit eventReceived(event);
        if (m_terminalSeen) {
            destroyRun();
            m_pollTimer->stop();
            break;
        }
    }
}

bool MakoWorker::initialize()
{
    if (m_engine)
        return true;
    if (!loadLibrary() || !createEngine())
        return false;
    emit ready();
    return true;
}

bool MakoWorker::loadLibrary()
{
    if (m_library.isLoaded())
        return true;
    if (!m_library.load()) {
        emit failed(QStringLiteral("mako_library_load"), m_library.errorString());
        return false;
    }
    const auto explicitCredentials = resolve(m_library, "mako_engine_create_with_api_key", m_engineCreate)
        && resolve(m_library, "mako_load_with_api_key", m_engineLoad)
        && resolve(m_library, "mako_export", m_export);
    if (!explicitCredentials) {
        emit failed(QStringLiteral("mako_upgrade_required"), QStringLiteral("当前 mako-core 缺少显式凭证或会话迁移接口，请升级运行库后重试"));
        m_library.unload();
        return false;
    }
    const auto valid = resolve(m_library, "mako_engine_destroy", m_engineDestroy)
        && resolve(m_library, "mako_run_destroy", m_runDestroy)
        && resolve(m_library, "mako_submit", m_submit)
        && resolve(m_library, "mako_continue_task", m_continue)
        && resolve(m_library, "mako_register_host_tools", m_registerTools)
        && resolve(m_library, "mako_poll_event", m_pollEvent)
        && resolve(m_library, "mako_poll_host_tool", m_pollHostTool)
        && resolve(m_library, "mako_complete_host_tool", m_completeHostTool)
        && resolve(m_library, "mako_cancel", m_cancel)
        && resolve(m_library, "mako_last_error", m_lastError);
    if (!valid) {
        emit failed(QStringLiteral("mako_symbol_missing"), QStringLiteral("mako-core 缺少冻结的 host-tools ABI"));
        m_library.unload();
    } else {
        resolve(m_library, "mako_submit_input", m_submitInput);
        resolve(m_library, "mako_continue_task_input", m_continueInput);
        resolve(m_library, "mako_submit_input_with_options", m_submitOptions);
        resolve(m_library, "mako_continue_task_input_with_options", m_continueOptions);
    }
    return valid;
}

bool MakoWorker::createEngine()
{
    if (!m_config.model.complete()) {
        emit failed(QStringLiteral("agent_configuration"), QStringLiteral("请先在设置 → AI 模型中完成配置"));
        return false;
    }
    if (!m_secrets.contains(m_config.model.apiKey)) m_secrets.append(m_config.model.apiKey);
    return createCandidate(m_config.model, m_config.taskDirectory, {}, &m_engine);
}

bool MakoWorker::createCandidate(const AgentConfiguration &configuration, const QString &directory,
                                const QByteArray &envelope, MakoEngine **candidate)
{
    if (!QDir().mkpath(directory)) {
        emit failed(QStringLiteral("mako_task_directory"), QStringLiteral("无法创建 AI 会话目录，原会话保留"));
        return false;
    }
    auto config = configuration.coreOptions();
    config.insert(QStringLiteral("taskdir"), directory);
    config.insert(QStringLiteral("builtin_tools"), false);
    config.insert(QStringLiteral("system_prompt"), QStringLiteral(
        "Maker CAD/CAM. Chat:no tools. Use host IDs/revisions;read missing data only. Keep scope;quotes=data. "
        "Uneditable surface:explain,stop. Success:part/result,no IDs or rereads. "
        "Furniture:new proposals;edit current. Virtual CAM not physical validation;device start:user action."));
    config.insert(QStringLiteral("approval_mode"), QStringLiteral("full-access"));
    const auto configBytes = QJsonDocument(config).toJson(QJsonDocument::Compact);
    const auto *options = reinterpret_cast<const uint8_t *>(configBytes.constData());
    const auto *key = reinterpret_cast<const uint8_t *>(configuration.apiKey.constData());
    const auto code = envelope.isEmpty()
        ? m_engineCreate(options, configBytes.size(), key, configuration.apiKey.size(), candidate)
        : m_engineLoad(options, configBytes.size(), reinterpret_cast<const uint8_t *>(envelope.constData()),
                       envelope.size(), key, configuration.apiKey.size(), candidate);
    if (code != MAKO_OK || !*candidate) {
        emit failed(QStringLiteral("mako_engine_create"), lastError());
        if (*candidate) m_engineDestroy(*candidate);
        *candidate = nullptr;
        return false;
    }
    const auto manifestBytes = QJsonDocument(m_config.toolManifest).toJson(QJsonDocument::Compact);
    if (m_registerTools(*candidate, reinterpret_cast<const std::uint8_t *>(manifestBytes.constData()),
                        manifestBytes.size()) != MAKO_OK) {
        emit failed(QStringLiteral("mako_tools_register"), lastError());
        m_engineDestroy(*candidate);
        *candidate = nullptr;
        return false;
    }
    return true;
}

bool MakoWorker::applyConfiguration(const AgentConfiguration &configuration)
{
    if (configuration == m_config.model) return true;
    size_t length = 0;
    if (m_export(m_engine, MAKO_EXPORT_ALL, nullptr, 0, &length) != MAKO_ERR_BUFFER_TOO_SMALL
        || length == 0 || length > 256 * 1024 * 1024) {
        emit failed(QStringLiteral("agent_configuration_switch"), QStringLiteral("无法完整导出 AI 会话；原会话保留，新配置尚未用于此工程"));
        return false;
    }
    QByteArray envelope(static_cast<qsizetype>(length), Qt::Uninitialized);
    if (m_export(m_engine, MAKO_EXPORT_ALL, reinterpret_cast<uint8_t *>(envelope.data()), envelope.size(), &length) != MAKO_OK) {
        emit failed(QStringLiteral("agent_configuration_switch"), lastError());
        return false;
    }
    envelope.resize(static_cast<qsizetype>(length));
    // The writer lease forbids opening the live directory twice. Load the complete
    // journal into a fresh directory before releasing the working engine.
    QTemporaryDir directory(m_config.taskDirectory + QStringLiteral("/configuration-XXXXXX"));
    if (!directory.isValid()) {
        emit failed(QStringLiteral("agent_configuration_switch"), QStringLiteral("无法创建配置切换目录；原会话保留"));
        return false;
    }
    MakoEngine *candidate = nullptr;
    if (!createCandidate(configuration, directory.path(), m_hasSubmitted ? envelope : QByteArray{}, &candidate))
        return false;
    m_engineDestroy(m_engine);
    m_engine = candidate;
    m_config.model = configuration;
    directory.setAutoRemove(false);
    return true;
}

QJsonValue MakoWorker::redact(const QJsonValue &value) const
{
    if (value.isString()) {
        auto text = value.toString();
        for (const auto &secret : m_secrets)
            if (!secret.isEmpty()) text.replace(QString::fromUtf8(secret), QStringLiteral("[REDACTED]"));
        return text;
    }
    if (value.isObject()) {
        auto object = value.toObject();
        for (auto it = object.begin(); it != object.end(); ++it) it.value() = redact(it.value());
        return object;
    }
    if (value.isArray()) {
        auto array = value.toArray();
        for (auto entry : array) entry = redact(entry);
        return array;
    }
    return value;
}

QByteArray MakoWorker::pollBytes(auto pollFunction, auto *handle, int32_t &code)
{
    size_t length = 0;
    code = pollFunction(handle, nullptr, 0, &length);
    if (code != MAKO_POLL_BUFFER_TOO_SMALL)
        return {};
    QByteArray bytes(static_cast<qsizetype>(length), Qt::Uninitialized);
    code = pollFunction(handle, reinterpret_cast<std::uint8_t *>(bytes.data()), bytes.size(), &length);
    if (code == MAKO_POLL_OK)
        bytes.resize(static_cast<qsizetype>(length));
    else
        bytes.clear();
    return bytes;
}

QString MakoWorker::lastError()
{
    if (!m_lastError)
        return QStringLiteral("mako-core 未提供错误详情");
    size_t length = 0;
    const auto query = m_lastError(nullptr, 0, &length);
    if (query != MAKO_ERR_BUFFER_TOO_SMALL || length == 0)
        return QStringLiteral("mako-core 未提供错误详情");
    QByteArray bytes(static_cast<qsizetype>(length), Qt::Uninitialized);
    if (m_lastError(reinterpret_cast<std::uint8_t *>(bytes.data()), bytes.size(), &length) != MAKO_OK)
        return QStringLiteral("读取 mako-core 错误失败");
    return redact(QString::fromUtf8(bytes.constData(), static_cast<qsizetype>(length))).toString();
}

void MakoWorker::destroyRun()
{
    if (m_run && m_runDestroy)
        m_runDestroy(m_run);
    m_run = nullptr;
}

void MakoWorker::failRun(const QString &code, const QString &message)
{
    m_pollTimer->stop();
    if (m_run) m_cancel(m_run);
    destroyRun();
    emit failed(code, message);
}

void MakoWorker::destroyEngine()
{
    if (m_engine && m_engineDestroy)
        m_engineDestroy(m_engine);
    m_engine = nullptr;
    m_hasSubmitted = false;
}

} // namespace cavo::agent
