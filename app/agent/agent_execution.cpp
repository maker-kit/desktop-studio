#include "app/agent/agent_session.h"
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QUuid>

namespace cavo::agent {
namespace {
// Execution facts come from host results, never from the model's final prose.
QJsonObject summarize(const QVariantList &steps)
{
    int unresolved = 0, recovered = 0;
    bool modified = false, candidate = false, applied = false, rejected = false, staged = false;
    for (const auto &value : steps) {
        const auto step = value.toMap();
        if (step.value("state") == "error" || step.value("state") == "cancelled") {
            if (step.value("recoveredBy").toString().isEmpty()) ++unresolved;
            else ++recovered;
        }
        const auto effect = step.value("effect").toString();
        modified |= effect == "modified";
        candidate |= effect == "candidate_ready";
        applied |= effect == "candidate_applied";
        rejected |= effect == "candidate_rejected";
        staged |= effect == "workspace_updated";
    }
    QString execution = "response_only", summary = QStringLiteral("回复已结束；没有工程修改记录");
    if (staged) { execution = "workspace_updated"; summary = QStringLiteral("工作副本已更新，尚未确认写入当前工程"); }
    if (rejected) { execution = "candidate_rejected"; summary = QStringLiteral("已拒绝候选；原工程未修改"); }
    if (applied) { execution = "candidate_applied"; summary = QStringLiteral("已应用到画布，可继续编辑"); }
    if (candidate) { execution = "candidate_ready"; summary = QStringLiteral("候选已生成，等待应用到画布或拒绝"); }
    if (modified) { execution = "modified"; summary = QStringLiteral("工程修改已确认"); }
    if (unresolved) {
        execution = modified || candidate || applied ? "partial" : "unresolved";
        summary = modified || candidate || applied ? summary + QStringLiteral("；仍有操作未完成")
            : QStringLiteral("回复已结束；请求的操作未完成，请展开执行详情查看原因");
    } else if (recovered) summary += QStringLiteral("；先前失败的尝试已由后续操作完成");
    return {{"terminal", "completed"}, {"execution", execution}, {"summary", summary},
        {"unresolved_count", unresolved}, {"recovered_count", recovered}};
}

QJsonObject updateExecution(QJsonObject outcome, const QVariantList &steps)
{
    const auto execution = summarize(steps);
    if (outcome.isEmpty() || outcome.value("terminal") == "completed") return execution;
    for (const auto &key : {"execution", "unresolved_count", "recovered_count"}) outcome.insert(key, execution.value(key));
    outcome.insert("execution_summary", execution.value("summary"));
    return outcome;
}
}

void AgentSession::beginToolStep(const QString &id, const QString &tool, const QJsonObject &args)
{
    const auto target = args.value("object_id").toString(m_turnContext.value("selected_object_id").toString());
    const auto surface = m_turnContext.value("surface").toObject().value("id").toString(
        m_turnContext.value("selected_node_id").toString());
    QString action = tool;
    QJsonObject intent;
    if (tool == "mako__furniture__generate") {
        action += "/" + args.value("action").toString("proposal");
        const auto design = args.value("design").toObject();
        QJsonObject target;
        for (const auto &key : {"kind", "id", "widthMm", "depthMm", "heightMm", "materialThicknessMm", "fingerWidthMm", "holeArrays"})
            if (design.contains(key)) target.insert(key, design.value(key));
        target.insert("lid_kind", design.value("lid").toObject().value("kind"));
        intent = {{"design_target", target}, {"params", args.value("params")}, {"scope", args.value("scope")}, {"node_id", args.value("node_id")}};
    } else if (tool == "mako__project__apply") {
        // Include the requested value and target: a different text/style update is
        // not evidence that an earlier failed write was recovered.
        intent = args; intent.remove("expected_revision");
        intent.insert("object_id", target); intent.insert("surface", surface);
    } else { intent = args; intent.remove("expected_revision"); }
    const auto key = QCryptographicHash::hash(action.toUtf8() + QJsonDocument(intent).toJson(QJsonDocument::Compact),
        QCryptographicHash::Sha256).toHex();
    m_toolSteps.append(QVariantMap{{"id", id}, {"tool", tool}, {"state", "running"},
        {"actionKey", QString::fromLatin1(key)}, {"action", action},
        {"revision", args.value("expected_revision").toInteger()}, {"message", QStringLiteral("正在执行")}});
}

void AgentSession::settleToolStep(const QString &id, const QJsonObject &result)
{
    QString recoveredKey;
    for (auto &value : m_toolSteps) {
        auto step = value.toMap();
        if (step.value("id") != id || step.value("state") != "running") continue;
        const bool ok = result.value("ok").toBool();
        const auto content = result.value("content").toObject();
        step["state"] = ok ? "done" : "error";
        step["message"] = ok ? QStringLiteral("操作已返回结果") : result.value("error").toObject().value("message").toString();
        if (!ok) step["errorDetail"] = QString::fromUtf8(QJsonDocument(result.value("error").toObject()).toJson(QJsonDocument::Indented));
        QString effect;
        const auto action = step.value("action").toString();
        const auto tool = step.value("tool").toString();
        if (ok && action == "mako__furniture__generate/proposal" && content.value("state") == "ready"
            && !content.value("proposal_id").toString().isEmpty()) {
            effect = "candidate_ready"; step["proposalId"] = content.value("proposal_id").toString();
        } else if (ok && content.value("revision").toInteger() >= step.value("revision").toLongLong()
            && ((tool == "mako__project__apply" && !content.value("object_id").toString().isEmpty()
                 && QStringList{"created", "updated", "unchanged"}.contains(content.value("operation").toString()))
                || (action == "mako__furniture__generate/edit" && (content.contains("panel_design") || content.contains("furniture_params"))))) {
            effect = "modified";
        } else if (ok && content.value("revision").toInteger() > step.value("revision").toLongLong()
            && (tool == "mako__project__apply" || tool == "mako__project__refresh" || tool == "mako__project__history")) {
            // SDK apply mutates the authoritative project directly. checkout is
            // only a workspace operation, and check is never write evidence.
            effect = "modified";
        } else if (ok && tool == "mako__project__checkout") {
            effect = "workspace_updated";
        }
        step["effect"] = effect;
        // Keep just execution evidence in the transcript; full raw tool payloads
        // remain in Core's taskline. No request/prompt or credential is copied.
        QVariantMap evidence;
        for (const auto &key : {"revision", "scene_revision", "operation", "object_id", "surface_node_id", "surface_binding_id", "proposal_id", "sizeMm", "letterSpacingMm", "transform"})
            if (content.contains(key)) evidence.insert(key, content.value(key).toVariant());
        step["evidence"] = evidence;
        if (ok && (effect == "modified" || effect == "candidate_ready")) recoveredKey = step.value("actionKey").toString();
        value = step;
        break;
    }
    if (!recoveredKey.isEmpty()) {
        for (auto &value : m_toolSteps) {
            auto previous = value.toMap();
            if (previous.value("id") == id) break;
            if (previous.value("state") == "error" && previous.value("actionKey") == recoveredKey
                && previous.value("recoveredBy").toString().isEmpty()) {
                previous["recoveredBy"] = id; value = previous;
            }
        }
    }
    emit toolStepsChanged();
}

QJsonObject AgentSession::executionOutcome() const { return summarize(m_toolSteps); }

void AgentSession::archiveTurn()
{
    if (m_turnId.isEmpty() || m_outcome.isEmpty()) return;
    int index = -1;
    for (int i = m_messages.size() - 1; i >= 0; --i) {
        const auto message = m_messages[i].toMap();
        if (message.value("turnId") == m_turnId && message.value("role") == "assistant") { index = i; break; }
    }
    if (index < 0) {
        if (m_toolSteps.isEmpty()) return;
        m_messages.append(QVariantMap{{"id", QUuid::createUuid().toString(QUuid::WithoutBraces)},
            {"role", "assistant"}, {"turnId", m_turnId}, {"text", ""}, {"model", m_actualModel}});
        index = m_messages.size() - 1;
    }
    auto message = m_messages[index].toMap();
    message["toolSteps"] = m_toolSteps;
    message["outcome"] = m_outcome.toVariantMap();
    m_messages[index] = message;
    emit messagesChanged();
}

void AgentSession::recordProposalDecision(const QString &proposalId, const QString &decision)
{
    if (decision != "applied" && decision != "rejected") return;
    const auto update = [&](QVariantList &steps) {
        bool changed = false;
        for (auto &value : steps) {
            auto step = value.toMap();
            if (step.value("proposalId") != proposalId) continue;
            step["effect"] = "candidate_" + decision; value = step; changed = true;
        }
        return changed;
    };
    if (update(m_toolSteps)) {
        m_outcome = updateExecution(m_outcome, m_toolSteps); m_statusLabel = m_outcome.value("summary").toString();
        emit toolStepsChanged(); emit stateChanged();
    }
    for (auto &value : m_messages) {
        auto message = value.toMap(); auto steps = message.value("toolSteps").toList();
        if (!update(steps)) continue;
        message["toolSteps"] = steps;
        message["outcome"] = updateExecution(QJsonObject::fromVariantMap(message.value("outcome").toMap()), steps).toVariantMap();
        value = message;
    }
    emit messagesChanged();
}
} // namespace cavo::agent
