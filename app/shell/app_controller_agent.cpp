#include "app/shell/app_controller.h"
#include <QJsonArray>
#include <QStringList>
#include <QTimer>
#include <QtMath>

namespace cavo::shell {
namespace {
bool editsStayInSelection(const QJsonArray &edits, const QString &object, const QString &node)
{
    for (const auto &value : edits) {
        const auto edit = value.toObject();
        const auto kind = edit.value("kind").toString();
        if (!object.isEmpty()) {
            if (kind == "deleteObjects" || kind == "translateObjects") {
                const auto ids = edit.value("ids").toArray();
                if (ids.isEmpty()) return false;
                for (const auto &id : ids) if (id != object) return false;
            } else if (kind == "addObject") {
                if (edit.value("object").toObject().value("id") != object) return false;
            } else if (!QStringList{"setObjectTransform", "replacePath", "replaceText", "replaceInkDrawing",
                                    "setRoundedRectangleGeometry", "adoptRoundedRectangle", "setObjectBorder", "offsetPath"}.contains(kind)
                       || edit.value("id") != object) return false;
        } else if (kind == "setPointEngravingSetup") {
            if (edit.value("setup").toObject().value("nodeId") != node) return false;
        } else if (!QStringList{"set3dNodeTransform", "delete3dNodeSubtree", "reparent3dNode"}.contains(kind)
                   || edit.value("id") != node) return false;
    }
    return true;
}
}

void AppController::executeHostTool(ProjectContext *source, const QString &requestId, const QString &tool,
                                    const QJsonObject &arguments)
{
    if (executeAgentInkTool(source, requestId, tool, arguments)) return;
    if (executeDomainTool(source, requestId, tool, arguments)) return;
    const bool mutation = tool == "mako__project__apply" || tool == "mako__project__checkout" || tool == "mako__project__refresh";
    const auto reject = [&](const QString &code, const QString &message) {
        source->agent.completeHostTool(requestId, {{"ok", false}, {"error", QJsonObject{
            {"code", code}, {"message", message}, {"retryable", false}, {"details", QJsonObject{}}}}});
    };
    if (mutation && source != m_current) {
        reject("inactive_context", QStringLiteral("请回到原工程后再修改")); return;
    }
    if (mutation && source->agent.state() == "running") {
        const auto scope = source->agent.turnContext();
        const auto object = scope.value("selected_object_id").toString(), node = scope.value("selected_node_id").toString();
        if ((!object.isEmpty() || !node.isEmpty()) && (tool != "mako__project__apply"
            || !editsStayInSelection(arguments.value("edits").toArray(), object, node))) {
            reject("unsupported_scope", QStringLiteral("修改超出了发送时固定的选择范围")); return;
        }
    }
    const auto phase = m_device.jobPhase();
    if (mutation && (source->process.state() == "ready" || source->scene3d.previewLocked()
        || QStringList{"downloading", "downloaded", "loaded", "running"}.contains(phase))) {
        reject("process_read_only", QStringLiteral("请先返回编辑态再修改工程")); return;
    }
    if (mutation && (workflowBusy() || m_opening || m_closeTarget)) {
        source->agent.completeHostTool(requestId, {{"ok", false},
            {"error", QJsonObject{{"code", "host_busy"}, {"message", "请等待当前工程或设备操作完成"},
                                   {"retryable", true}, {"details", QJsonObject{}}}}});
        return;
    }
    QJsonObject content;
    if (tool == QStringLiteral("mako__studio__status")) {
        content = agentContext(source);
    } else if (tool == QStringLiteral("mako__device__status")) {
        content = {{QStringLiteral("connection_state"), m_device.connectionState()},
                   {QStringLiteral("job_phase"), m_device.jobPhase()},
                   {QStringLiteral("job_progress"), m_device.jobProgress()},
                   {QStringLiteral("camera_available"), m_device.cameraAvailable()}};
    } else if (tool == QStringLiteral("mako__community__status")) {
        content = {{QStringLiteral("state"), m_community.state()},
                   {QStringLiteral("configured"), m_community.configured()},
                   {QStringLiteral("loaded_work_count"), m_community.works().size()}};
    } else if (tool == QStringLiteral("mako__project__apply")) {
        const auto accepted = source->project.applyHostEdits(
            requestId,
            arguments.value(QStringLiteral("expected_revision")).toInteger(),
            arguments.value(QStringLiteral("edits")).toArray());
        if (accepted)
            return;
        content = {{QStringLiteral("error"), QStringLiteral("project or arguments unavailable")}};
    } else if (tool == QStringLiteral("mako__project__scene")) {
        if (source->project.snapshotHostProject(requestId))
            return;
        content = {{QStringLiteral("error"), QStringLiteral("project unavailable")}};
    } else if (tool == QStringLiteral("mako__project__check")) {
        if (source->project.checkHostWorkspace(requestId))
            return;
        content = {{QStringLiteral("error"), QStringLiteral("project unavailable")}};
    } else if (tool == QStringLiteral("mako__project__checkout")) {
        if (source->project.checkoutHostWorkspace(
                requestId, arguments.value(QStringLiteral("expected_revision")).toInteger()))
            return;
        content = {{QStringLiteral("error"), QStringLiteral("project or revision unavailable")}};
    } else if (tool == QStringLiteral("mako__project__refresh")) {
        if (source->project.refreshHostWorkspace(
                requestId,
                arguments.value(QStringLiteral("expected_revision")).toInteger(),
                arguments.value(QStringLiteral("workspace_base_token")).toString()))
            return;
        content = {{QStringLiteral("error"), QStringLiteral("project or workspace token unavailable")}};
    } else {
        source->agent.completeHostTool(requestId,
            {{QStringLiteral("ok"), false},
             {QStringLiteral("error"), QJsonObject{{QStringLiteral("code"), QStringLiteral("tool_not_available")},
                                                    {QStringLiteral("message"), QStringLiteral("宿主未注册该能力")},
                                                    {QStringLiteral("retryable"), false},
                                                    {QStringLiteral("details"), QJsonObject{}}}}});
        return;
    }
    if (content.contains(QStringLiteral("error"))) {
        source->agent.completeHostTool(requestId,
            {{QStringLiteral("ok"), false},
             {QStringLiteral("error"), QJsonObject{{QStringLiteral("code"), QStringLiteral("invalid_host_request")},
                                                    {QStringLiteral("message"), content.value(QStringLiteral("error")).toString()},
                                                    {QStringLiteral("retryable"), false},
                                                    {QStringLiteral("details"), QJsonObject{}}}}});
        return;
    }
    source->agent.completeHostTool(requestId,
        {{QStringLiteral("ok"), true},
         {QStringLiteral("content"), content},
         {QStringLiteral("summary"), QStringLiteral("Read current Cavo Studio state")},
         {QStringLiteral("metadata"), QJsonObject{{QStringLiteral("source"), QStringLiteral("maker-desktop")}}}});
}

} // namespace cavo::shell
