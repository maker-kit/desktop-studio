#include "app/shell/app_controller.h"

#include <QJsonArray>
#include <QTimer>
#include <functional>
#include <utility>

namespace cavo::shell {
namespace {
void complete(ProjectContext *source, const QString &id, const QJsonObject &content)
{
    source->agent.completeHostTool(id, {{"ok", true}, {"content", content},
        {"summary", "Authoritative maker-desktop operation completed"}});
}
void reject(ProjectContext *source, const QString &id, const QString &code, const QString &message)
{
    source->agent.completeHostTool(id, {{"ok", false}, {"error", QJsonObject{
        {"code", code}, {"message", message}, {"retryable", code == "revision_conflict" || code == "host_busy"},
        {"details", QJsonObject{}}}}});
}

// SDK acceptance is not completion: wait for the resulting authoritative snapshot.
void runProjectTool(ProjectContext *source, const QString &id, const std::function<bool()> &start,
                    const std::function<QJsonObject()> &result, bool cam = false)
{
    auto *watch = new QTimer(source);
    watch->setSingleShot(true);
    const auto done = std::make_shared<bool>(false);
    const auto finish = [source, id, watch, done](const QString &code, const QString &message,
                                                const QJsonObject &content = {}) {
        if (std::exchange(*done, true)) return;
        watch->stop();
        if (code.isEmpty()) complete(source, id, content);
        else reject(source, id, code, message);
        watch->deleteLater();
    };
    QObject::connect(&source->project, &project::ProjectSession::commandFailed, watch,
        [finish](const QString &code, const QString &message) { finish(code, message); });
    QObject::connect(watch, &QTimer::timeout, watch, [finish] {
        finish("host_timeout", QStringLiteral("等待 SDK 完成超时，请读取工程状态后重试"));
    });
    QObject::connect(&source->agent, &agent::AgentSession::hostToolCancelled, watch,
        [source, id, watch, done, cam](const QString &cancelled) {
            if (cancelled != id || std::exchange(*done, true)) return;
            if (cam && source->process.state() == "generating") emit source->project.camCancelRequested();
            watch->stop(); watch->deleteLater();
        });
    QObject::connect(&source->project, &project::ProjectSession::busyChanged, watch,
        [source, result, finish] {
            if (!source->project.busy() && source->project.sceneRevision() == source->project.revision())
                finish({}, {}, result());
        });
    watch->start(55000);
    if (!start()) finish("operation_rejected", QStringLiteral("工程状态或参数不允许此操作"));
}
}

QJsonObject AppController::agentContext(ProjectContext *source) const
{
    QJsonObject context{{"context_id", source->id}, {"project", source->project.title()},
        {"revision", qint64(source->project.revision())}, {"scene_revision", qint64(source->project.sceneRevision())},
        {"unit", "mm"}, {"layout_locked", source->layout.locked()},
        {"cam", QJsonObject{{"state", source->process.state()}, {"stale", source->process.stale()},
            {"job_available", !source->process.jobPath().isEmpty()},
            {"physicalMachine", source->process.physicalMachine()}, {"validation", source->process.validation()}}},
        {"device", QJsonObject{{"connection_state", m_device.connectionState()}, {"job_phase", m_device.jobPhase()}}}};
    if (!source->selectedObjectId.isEmpty()) context.insert("selected_object_id", source->selectedObjectId);
    if (!source->scene3d.selectedNodeId().isEmpty()) context.insert("selected_node_id", source->scene3d.selectedNodeId());
    if (source->scene3d.surfaceEditing()) context.insert("surface", source->scene3d.surfaceContext());
    // Unselected IDs are available through the scene tool, not repeated on every turn.
    context.insert("object_count", source->project.sceneObjects().size());
    context.insert("node_count", source->project.space3d().value("nodes").toArray().size());
    auto params = QJsonObject::fromVariantMap(source->scene3d.furnitureParams());
    if (source->scene3d.furnitureKind() == "finger-joint-box") {
        params.insert("kind", "fingerJointBox");
        context.insert("panel_design", params);
    } else if (!params.isEmpty()) context.insert("furniture_params", params);
    const auto plan = QJsonObject::fromVariantMap(source->process.plan());
    if (!plan.isEmpty()) {
        auto cam = context.value("cam").toObject();
        for (const auto &key : {"process", "sourceRevision", "planHash"})
            if (plan.contains(key)) cam.insert(key, plan.value(key));
        context.insert("cam", cam);
    }
    return context;
}

bool AppController::executeDomainTool(ProjectContext *source, const QString &id, const QString &tool,
                                     const QJsonObject &args)
{
    if (tool == "mako__cam__status") { complete(source, id, agentContext(source).value("cam").toObject()); return true; }
    const bool generate = tool == "mako__furniture__generate";
    const bool history = tool == "mako__project__history";
    const bool view = tool == "mako__scene__view";
    const bool cam = tool == "mako__cam__generate";
    const bool edit = tool == "mako__cam__edit";
    if (!generate && !history && !view && !cam && !edit) return false;
    const auto fail = [&](const QString &code, const QString &message) { reject(source, id, code, message); return true; };
    if (source != m_current) return fail("inactive_context", QStringLiteral("原工程已切到后台，请回到该工程后重试"));
    if (args.value("expected_revision").toInteger(-1) != qint64(source->project.revision()))
        return fail("revision_conflict", QStringLiteral("工程在处理期间已修改，本次未覆盖，请按当前工程重试"));
    if (edit && args.value("action") == "cancel") {
        if (source->process.state() == "generating") emit source->project.camCancelRequested();
        complete(source, id, {{"cancel_requested", true}, {"state", source->process.state()}});
        return true;
    }
    const auto phase = m_device.jobPhase();
    if (workflowBusy() || m_opening || m_closeTarget || source->project.busy()
        || phase == "downloading" || phase == "downloaded" || phase == "loaded" || phase == "running")
        return fail("host_busy", QStringLiteral("请等待当前工程或设备操作完成"));
    if (source->project.sceneRevision() != source->project.revision())
        return fail("revision_conflict", QStringLiteral("等待当前场景快照更新后重试"));
    if (view) {
        const auto mode = args.value("mode").toString();
        if (!source->scene3d.hasFurniture() || !QStringList{"whole", "explode", "layout", "assembly"}.contains(mode))
            return fail("unsupported", QStringLiteral("当前工程不支持该板件视图"));
        source->scene3d.setViewMode(mode);
        if (args.contains("explosion")) source->scene3d.setExplosion(args.value("explosion").toDouble());
        if (args.contains("assembly_step")) source->scene3d.setAssemblyStep(args.value("assembly_step").toInt());
        complete(source, id, {{"view", source->scene3d.viewMode()}});
        return true;
    }
    if (edit) {
        if (args.value("action") != "return_to_edit") return fail("invalid_argument", QStringLiteral("未知加工操作"));
        beginProcessEdit();
        complete(source, id, agentContext(source).value("cam").toObject());
        return true;
    }
    const bool proposal = generate && args.value("action").toString("proposal") == "proposal";
    if (source->process.state() == "ready" && !proposal && !(history && args.value("action") == "save"))
        return fail("process_read_only", QStringLiteral("请先返回参数编辑态再修改工程"));
    const auto result = [this, source] {
        const auto context = agentContext(source);
        QJsonObject content{{"revision", qint64(source->project.revision())},
            {"scene_revision", qint64(source->project.sceneRevision())},
            {"can_undo", source->project.canUndo()}, {"can_redo", source->project.canRedo()},
            {"dirty", source->project.dirty()}, {"cam", context.value("cam")}};
        for (const auto &key : {"furniture_params", "panel_design"})
            if (context.contains(key)) content.insert(key, context.value(key));
        return content;
    };
    if (generate) {
        if (args.value("scope") != "whole_project")
            return fail("unsupported_scope", QStringLiteral("SDK 仅支持整工程板件重生成，不支持只改选中板件的几何"));
        if (args.contains("params") == args.contains("design"))
            return fail("invalid_argument", QStringLiteral("params 与 design 必须且只能提供一个"));
        if (proposal) { startFurnitureProposal(source, id, args); return true; }
        if (args.value("action") != "edit") return fail("invalid_argument", QStringLiteral("未知板件生成操作"));
        runProjectTool(source, id, [source, args] {
            return args.contains("design")
                ? source->project.generateFurnitureDesign(source->project.revision(), args.value("design").toObject())
                : source->project.generateFurniture(source->project.revision(), [&] {
                    auto params = QJsonObject::fromVariantMap(source->scene3d.furnitureParams());
                    const auto changes = args.value("params").toObject();
                    for (auto it = changes.begin(); it != changes.end(); ++it) params.insert(it.key(), it.value());
                    return params;
                }());
        }, result);
    } else if (history) {
        const auto action = args.value("action").toString();
        if ((action == "undo" && !source->project.canUndo()) || (action == "redo" && !source->project.canRedo())
            || !QStringList{"undo", "redo", "save"}.contains(action))
            return fail("operation_unavailable", QStringLiteral("当前没有可用的撤销、重做或保存操作"));
        runProjectTool(source, id, [source, action] {
            if (action == "save") return source->project.saveProject();
            return source->project.applyCommand(action == "undo" ? "history.undo" : "history.redo");
        }, result);
    } else if (cam) {
        const auto kind = args.value("kind").toString();
        if (kind == "table_router") {
            if (args.value("scope") != "whole_project") return fail("unsupported_scope", QStringLiteral("整板刀路必须使用整工程范围"));
            runProjectTool(source, id, [this, args] {
                return generateFurniturePreview(args.value("tool_diameter_mm").toDouble(3.175), args.value("step_down_mm").toDouble(3));
            }, result, true);
        } else if (kind == "box_virtual") {
            if (args.value("scope") != "whole_project") return fail("unsupported_scope", QStringLiteral("板式盒加工必须使用整工程范围"));
            runProjectTool(source, id, [this] { return generatePanelPreview(); }, result, true);
        } else if (kind == "nameplate" || kind == "selected_surface") {
            if ((kind == "selected_surface") != source->scene3d.surfaceEditing()
                || args.value("scope") != (kind == "selected_surface" ? "selected_surface" : "whole_project"))
                return fail("unsupported_scope", QStringLiteral("加工范围与当前编辑表面不一致"));
            runProjectTool(source, id, [this, source] { generateCam(); return source->process.state() == "generating"; }, result, true);
        } else return fail("unsupported", QStringLiteral("当前加工类型尚未接入"));
    }
    return true;
}
}
