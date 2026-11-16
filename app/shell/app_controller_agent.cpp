#include "app/shell/app_controller.h"
#include <QJsonArray>
#include <QTimer>
#include <QtMath>

namespace cavo::shell {
void AppController::executeHostTool(ProjectContext *source, const QString &requestId, const QString &tool,
                                    const QJsonObject &arguments)
{
    if (executeAgentInkTool(source, requestId, tool, arguments)) return;
    if (executeDomainTool(source, requestId, tool, arguments)) return;
    if ((tool == QStringLiteral("mako__project__apply") || tool == QStringLiteral("mako__project__checkout")
         || tool == QStringLiteral("mako__project__refresh")) && (workflowBusy() || m_opening || m_closeTarget)) {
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
