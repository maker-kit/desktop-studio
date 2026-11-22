#include "app/shell/app_controller.h"

#include <QTimer>
#include <memory>
#include <utility>

namespace cavo::shell {

void AppController::generateAgentPointPreview(ProjectContext *source, const QString &id, const QJsonObject &args)
{
    const auto reject = [source, id](const QString &code, const QString &message) {
        source->agent->completeHostTool(id, {{"ok", false}, {"error", QJsonObject{
            {"code", code}, {"message", message}, {"retryable", false}, {"details", QJsonObject{}}}}});
    };
    const auto node = args.value("node_id").toString();
    const auto frozen = source->agent->state() == "running"
        ? source->agent->turnContext().value("selected_node_id").toString() : QString{};
    if (args.value("scope") != "whole_project" || node.isEmpty() || (!frozen.isEmpty() && frozen != node)) {
        reject("unsupported_scope", QStringLiteral("请选择本次范围内的真实点集或网格节点"));
        return;
    }
    if (source->scene3d.hasFurniture() || source->scene3d.previewLocked()) {
        reject("operation_unavailable", QStringLiteral("请先返回内雕编辑态，并选择受支持的点集或网格"));
        return;
    }
    const auto previousSelection = source->scene3d.selectedNodeId();
    source->scene3d.selectNode(node);
    bool supported = source->scene3d.canSampleMesh();
    for (const auto &value : source->scene3d.nodes()) {
        const auto item = value.toMap();
        supported |= item.value("id") == node && item.value("kind") == "pointSet";
    }
    if (source->scene3d.selectedNodeId() != node || !supported) {
        source->scene3d.selectNode(previousSelection);
        reject("unsupported", QStringLiteral("节点没有可用的真实点集或 SDK 网格采样能力"));
        return;
    }

    // Setup persistence and mesh sampling can complete before the final point preview.
    auto *watch = new QTimer(source);
    watch->setSingleShot(true);
    const auto done = std::make_shared<bool>(false);
    const auto root = source->project.projectRoot();
    QPointer<agent::AgentSession> owner(source->agent.get());
    const auto finish = [this, source, owner, id, watch, done, root, reject](const QString &code, const QString &message) {
        if (std::exchange(*done, true)) return;
        watch->stop();
        watch->deleteLater();
        if (!owner || owner != source->agent.get()) return;
        if (!code.isEmpty()) { reject(code, message); return; }
        const auto plan = QJsonObject::fromVariantMap(source->scene3d.pointPlan());
        if (source != m_current || source->project.projectRoot() != root
            || plan.value("sourceRevision").toInteger(-1) != qint64(source->project.revision())
            || plan.value("physicalMachine") != QJsonValue(false)
            || plan.value("validation") != "virtual-runtime-only" || plan.value("planHash").toString().isEmpty()) {
            source->scene3d.returnToPointEditing();
            reject("revision_conflict", QStringLiteral("工程或预览已变化，请重新生成内雕预览"));
            return;
        }
        source->agent->completeHostTool(id, {{"ok", true}, {"content", QJsonObject{
            {"revision", qint64(source->project.revision())}, {"point_plan", plan},
            {"plan_hash", plan.value("planHash")}, {"point_count", plan.value("pointCount")},
            {"preview_only", true}, {"job_available", false}}},
            {"summary", QString("SDK point preview: %1 points, sourceRevision=%2, planHash=%3; preview-only, no executable device job")
                .arg(plan.value("pointCount").toInteger()).arg(plan.value("sourceRevision").toInteger())
                .arg(plan.value("planHash").toString())}});
    };
    connect(&source->scene3d, &scene3d::Scene3dSession::previewChanged, watch, [source, finish] {
        if (source->scene3d.previewState() == "ready") finish({}, {});
        else if (source->scene3d.previewState() == "error") finish("preview_failed", source->scene3d.error());
    });
    connect(&source->project, &project::ProjectSession::commandFailed, watch,
        [finish](const QString &code, const QString &message) { finish(code, message); });
    connect(source->agent.get(), &agent::AgentSession::hostToolCancelled, watch,
        [source, id, watch, done](const QString &cancelled) {
            if (cancelled != id || std::exchange(*done, true)) return;
            source->scene3d.returnToPointEditing();
            watch->stop(); watch->deleteLater();
        });
    connect(watch, &QTimer::timeout, watch, [source, finish] {
        source->scene3d.returnToPointEditing();
        finish("host_timeout", QStringLiteral("等待内雕预览超时，请读取当前状态后重试"));
    });
    watch->start(55000);
    if (!source->scene3d.generatePointPreview())
        finish("operation_rejected", QStringLiteral("当前工程无法生成内雕预览"));
}

} // namespace cavo::shell
