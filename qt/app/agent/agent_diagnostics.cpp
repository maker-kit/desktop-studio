#include "app/agent/agent_diagnostics.h"
#include "app/agent/agent_tool_manifest.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMutex>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUuid>

namespace cavo::agent {
namespace {
QString correlation(const QString &value)
{
    if (value.isEmpty()) return {};
    const QUuid uuid(value);
    return uuid.isNull() ? QString::fromLatin1(QCryptographicHash::hash(value.toUtf8(), QCryptographicHash::Sha256).toHex().left(16))
                         : uuid.toString(QUuid::WithoutBraces);
}

const QHash<QString, QString> &errors()
{
    static const QHash<QString, QString> labels{
        {"missing_key", "尚未配置模型凭证"}, {"auth_failed", "模型服务认证失败"},
        {"rate_limited", "模型服务请求受限，请稍后重试"}, {"endpoint_unreachable", "无法连接模型服务"},
        {"service_unavailable", "模型服务暂时不可用，请稍后按当前版本重试，或切换模型"},
        {"model_not_found", "模型服务未找到所选模型"}, {"unsupported_param", "模型服务不支持当前请求参数"},
        {"model_unavailable", "当前模型在此地区不可用，请选择其他可用模型"},
        {"context_length_exceeded", "模型上下文长度不足，本轮已中断"},
        {"context_budget_exceeded", "上下文输入超出运行库预算，本轮已中断；可开启新对话，缩小任务后重新发送"},
        {"budget_exceeded", "本轮已达到运行步数或资源预算；请检查已有结果，缩小剩余任务后继续"},
        {"cancelled", "已停止"}, {"timeout", "模型或工具请求超时"},
        {"worker_missing", "工具运行器不可用"}, {"tool_failed", "工具执行失败"},
        {"outcome_unknown", "工具结果尚不能确认"}, {"internal", "运行库发生内部错误"},
        {"agent_busy", "当前 AI 回合仍在运行"}, {"agent_image", "图片格式或大小无效"},
        {"agent_configuration", "请在设置中完成 AI 模型配置"},
        {"agent_images_disabled", "当前模型未启用图片输入"},
        {"agent_images_unavailable", "运行库不支持图片输入"},
        {"agent_submit", "运行库未接受本次请求"},
        {"host_tool_complete", "工具结果未能交回运行库"}, {"agent_cancel", "停止请求未能交回运行库"},
        {"host_tool_poll", "读取宿主工具请求失败"}, {"agent_event_poll", "读取运行库事件失败"},
        {"agent_stream_closed", "运行库在返回终态前关闭了事件流"},
        {"agent_protocol", "运行库返回了无效的协议事件"},
        {"mako_library_load", "无法加载 AI 运行库"}, {"mako_upgrade_required", "AI 运行库需要升级"},
        {"mako_symbol_missing", "AI 运行库接口不完整"}, {"mako_task_directory", "无法创建 AI 会话目录"},
        {"mako_engine_create", "AI 会话启动失败"}, {"mako_tools_register", "宿主工具注册失败"},
        {"agent_configuration_switch", "模型配置切换失败，原会话保留"},
        {"agent_conversation_reset", "新对话未能开启，旧会话记录保留"},
        {"host_busy", "工程或设备仍在处理其他操作"}, {"inactive_context", "来源工程已不再活动"},
        {"invalid_argument", "工具参数无效"}, {"invalid_host_request", "宿主工具请求无效"},
        {"operation_unavailable", "当前操作不可用"}, {"process_read_only", "当前加工状态不允许编辑"},
        {"revision_conflict", "工程版本已变化，请按当前版本操作"},
        {"unsupported", "当前能力尚不支持该操作"}, {"unsupported_scope", "当前修改范围不支持该操作"},
        {"proposal_not_applied", "候选尚未应用，请先应用到画布"},
        {"tool_not_available", "当前宿主未提供该工具"}
    };
    return labels;
}
}

AgentDiagnostics::AgentDiagnostics() : m_sessionId(QUuid::createUuid().toString(QUuid::WithoutBraces)) {}

QString AgentDiagnostics::path()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/logs/agent.jsonl";
}

void AgentDiagnostics::begin(const QString &turnId)
{
    m_turnId = turnId;
    m_elapsed.start();
    record("submitted");
}

QJsonObject AgentDiagnostics::failure(const QString &code, const QString &message, int httpStatus, bool retryable)
{
    auto safeCode = errors().contains(code) ? code : QStringLiteral("internal");
    const auto runtimeCode = safeCode;
    // Older Core releases report upstream 5xx as internal/non-retryable.
    // Classify only structured HTTP status; provider prose is never interpreted.
    if (httpStatus == 500 || httpStatus == 502 || httpStatus == 503 || httpStatus == 504)
        safeCode = "service_unavailable";
    if (httpStatus == 429) safeCode = "rate_limited";
    if (httpStatus == 408) safeCode = "timeout";
    const bool transient = safeCode == "service_unavailable" || safeCode == "rate_limited"
        || safeCode == "endpoint_unreachable" || safeCode == "timeout";
    QJsonObject result{{"code", safeCode}, {"summary", errors().value(safeCode)}, {"retryable", retryable || transient}};
    if (runtimeCode != safeCode) result.insert("runtime_code", runtimeCode);
    if (httpStatus >= 100 && httpStatus <= 599) result.insert("http_status", httpStatus);
    // Preserve useful budget facts without copying arbitrary provider/host text.
    if (safeCode == "context_budget_exceeded") {
        static const QRegularExpression budget("request estimate ([0-9]{1,12}) exceeds hard input budget ([0-9]{1,12})");
        const auto match = budget.match(message);
        if (match.hasMatch()) {
            result.insert("request_estimate", match.captured(1).toDouble());
            result.insert("hard_input_budget", match.captured(2).toDouble());
            result.insert("summary", result.value("summary").toString()
                + QStringLiteral("（%1 / %2）").arg(match.captured(1), match.captured(2)));
        }
        static const QRegularExpression schemas("tool_schema_bytes=([0-9]{1,12})");
        const auto schema = schemas.match(message);
        if (schema.hasMatch()) result.insert("tool_schema_bytes", schema.captured(1).toDouble());
        static const QRegularExpression messages("message_bytes=\\{system:([0-9]{1,12}),user:([0-9]{1,12}),assistant:([0-9]{1,12}),tool:([0-9]{1,12}),other:([0-9]{1,12})\\}");
        const auto sizes = messages.match(message);
        if (sizes.hasMatch()) {
            int capture = 1;
            for (const auto &role : {"system", "user", "assistant", "tool", "other"})
                result.insert(QStringLiteral("message_bytes_") + role, sizes.captured(capture++).toDouble());
        }
    }
    return result;
}

void AgentDiagnostics::record(const QString &phase, const QJsonObject &metadata) const
{
    static QMutex mutex;
    const QMutexLocker lock(&mutex);
    static const QStringList phases{"submitted", "accepted", "model", "generating", "tool_requested", "tool_dispatched",
        "tool_completed", "tool_cancelled", "cancel_requested", "terminal", "stream_reset", "model_route", "host_stage", "scope"};
    if (!phases.contains(phase)) return;
    QJsonObject entry{{"time", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
        {"session_id", m_sessionId}, {"turn_id", correlation(m_turnId)}, {"phase", phase},
        {"elapsed_ms", m_elapsed.isValid() ? m_elapsed.elapsed() : 0}};
    for (const auto &key : {"run_id", "request_id", "attempt_id", "call_id"}) {
        const auto id = correlation(metadata.value(key).toString());
        if (!id.isEmpty()) entry.insert(key, id);
    }
    const auto tool = metadata.value("tool").toString();
    if (tool == "mako__core__detail_get" || tool == "mako__furniture__generate") entry.insert("tool", tool);
    for (const auto &value : studioToolManifest().value("tools").toArray())
        if (value.toObject().value("name").toString() == tool) entry.insert("tool", tool);
    for (const auto &key : {"state", "terminal"}) {
        const auto state = metadata.value(key).toString();
        if (QStringList{"in_progress", "succeeded", "failed", "cancelled", "timed_out", "completed", "error", "done"}.contains(state))
            entry.insert(key, state);
    }
    if (QStringList{"response_only", "workspace_updated", "candidate_ready", "candidate_applied", "candidate_rejected",
        "modified", "partial", "unresolved"}.contains(metadata.value("execution").toString()))
        entry.insert("execution", metadata.value("execution"));
    for (const auto &key : {"unresolved_count", "recovered_count"})
        if (metadata.value(key).isDouble() && metadata.value(key).toInt() >= 0) entry.insert(key, metadata.value(key));
    const auto purpose = metadata.value("purpose").toString();
    const auto stage = metadata.value("stage").toString();
    if (QStringList{"selected", "cooldown", "failed", "succeeded", "sdk_submit", "snapshot_ready"}.contains(stage)) entry.insert("stage", stage);
    if (purpose == "compaction" || purpose == "advance") entry.insert("purpose", purpose);
    const auto httpStatus = metadata.value("http_status").toInt();
    if (httpStatus >= 100 && httpStatus <= 599) entry.insert("http_status", httpStatus);
    const auto runtimeCode = metadata.value("runtime_code").toString();
    if (errors().contains(runtimeCode)) entry.insert("runtime_code", runtimeCode);
    if (metadata.contains("code")) {
        const auto safe = failure(metadata.value("code").toString(), {}, metadata.value("http_status").toInt(),
                                  metadata.value("retryable").toBool());
        for (auto it = safe.begin(); it != safe.end(); ++it) entry.insert(it.key(), it.value());
    }
    static const QRegularExpression scopeId("^[A-Za-z0-9._:-]{1,128}$");
    for (const auto &key : {"selected_node_id", "selected_object_id"})
        if (scopeId.match(metadata.value(key).toString()).hasMatch()) entry.insert(key, metadata.value(key));
    if (metadata.value("surface_editing").isBool()) entry.insert("surface_editing", metadata.value("surface_editing"));
    for (const auto &key : {"request_estimate", "hard_input_budget", "tool_elapsed_ms", "request_elapsed_ms", "tool_schema_bytes",
        "message_bytes_system", "message_bytes_user", "message_bytes_assistant", "message_bytes_tool", "message_bytes_other"})
        if (metadata.value(key).isDouble() && metadata.value(key).toDouble() >= 0) entry.insert(key, metadata.value(key));
    const auto filePath = path();
    QDir directory(QFileInfo(filePath).absolutePath());
    if (!directory.exists() && !QDir().mkpath(directory.path())) return;
    QFile::setPermissions(directory.path(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    QFile file(filePath);
    if (file.size() >= 512 * 1024) {
        QFile::remove(filePath + ".2");
        if (QFile::exists(filePath + ".1") && !QFile::rename(filePath + ".1", filePath + ".2")) return;
        if (!file.rename(filePath + ".1")) return;
        file.setFileName(filePath);
    }
    // Establish owner-only permissions before appending any diagnostic metadata.
    if (!file.open(QIODevice::ReadWrite | QIODevice::Append)) return;
    if (!file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) return;
    file.write(QJsonDocument(entry).toJson(QJsonDocument::Compact) + '\n');
}

} // namespace cavo::agent
