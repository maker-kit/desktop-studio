#include "app/shell/app_controller.h"

#include <QJsonArray>
#include <QTimer>
#include <functional>
#include <utility>

namespace cavo::shell {
namespace {
void complete(ProjectContext *source, const QString &id, const QJsonObject &content)
{
    source->agent->completeHostTool(id, {{"ok", true}, {"content", content},
        {"summary", "Authoritative maker-desktop operation completed"}});
}
void reject(ProjectContext *source, const QString &id, const QString &code, const QString &message)
{
    source->agent->completeHostTool(id, {{"ok", false}, {"error", QJsonObject{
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
    QPointer<agent::AgentSession> owner(source->agent.get());
    const auto finish = [source, owner, id, watch, done](const QString &code, const QString &message,
                                                const QJsonObject &content = {}) {
        if (std::exchange(*done, true)) return;
        watch->stop();
        if (!owner || owner != source->agent.get()) { watch->deleteLater(); return; }
        if (code.isEmpty()) complete(source, id, content);
        else reject(source, id, code, message);
        watch->deleteLater();
    };
    QObject::connect(&source->project, &project::ProjectSession::commandFailed, watch,
        [finish](const QString &code, const QString &message) { finish(code, message); });
    QObject::connect(watch, &QTimer::timeout, watch, [finish] {
        finish("host_timeout", QStringLiteral("等待 SDK 完成超时，请读取工程状态后重试"));
    });
    QObject::connect(source->agent.get(), &agent::AgentSession::hostToolCancelled, watch,
        [source, id, watch, done, cam](const QString &cancelled) {
            if (cancelled != id || std::exchange(*done, true)) return;
            if (cam && source->process.state() == "generating") emit source->project.camCancelRequested();
            watch->stop(); watch->deleteLater();
        });
    QObject::connect(&source->project, &project::ProjectSession::busyChanged, watch,
        [source, owner, id, result, finish, done] {
            if (!*done && owner == source->agent.get() && !source->project.busy() && source->project.sceneRevision() == source->project.revision()) {
                source->agent->recordHostStage(id, "snapshot_ready");
                finish({}, {}, result());
            }
        });
    watch->start(55000);
    source->agent->recordHostStage(id, "sdk_submit");
    if (!start()) finish("operation_rejected", QStringLiteral("工程状态或参数不允许此操作"));
}
}

QJsonObject AppController::agentContext(ProjectContext *source) const
{
    QJsonObject context{{"context_id", source->id}, {"project", source->project.title()},
        {"revision", qint64(source->project.revision())}, {"scene_revision", qint64(source->project.sceneRevision())},
        {"unit", "mm"},
        {"cam", QJsonObject{{"state", source->process.state()}, {"stale", source->process.stale()},
            {"job_available", !source->process.jobPath().isEmpty()},
            {"physicalMachine", source->process.physicalMachine()}, {"validation", source->process.validation()}}},
        {"device", QJsonObject{{"connection_state", m_device.connectionState()}, {"job_phase", m_device.jobPhase()}}}};
    if (source->draftStorage || (source == m_current && proposalScene())) {
        context.insert("creation_mode", "independent_proposal");
        context.insert("read_only", true);
        context.insert("next_action", "Generate an independent furniture proposal with complete design/params. The canvas is a read-only SDK candidate preview. User clicks Apply in its Chat card before editing; do not mutate or save this source. A ready proposal completes generation, no extra reads are needed to verify it.");
        if (source == m_current && proposalScene()) context.insert("preview_proposal_id", source->previewProposalId);
    }
    if (!source->selectedObjectId.isEmpty() && (source->scene3d.nodes().isEmpty() || source->scene3d.surfaceEditing())
        && !source->object(source->selectedObjectId).isEmpty()) context.insert("selected_object_id", source->selectedObjectId);
    // The scope chip names a layout plate when no 3D node is picked; freeze the
    // same part so what the user sees is what the turn may edit.
    auto selectedNode = source->scene3d.selectedNodeId();
    if (selectedNode.isEmpty() && !source->selectedObjectId.isEmpty() && !source->scene3d.surfaceEditing()) {
        const auto extensions = source->object(source->selectedObjectId).value("extensions").toObject();
        const auto part = extensions.value("partId").toString();
        if (extensions.value("derivedFrom") == "furniture-part" && source->scene3d.hasNode(part)) selectedNode = part;
    }
    if (!selectedNode.isEmpty()) context.insert("selected_node_id", selectedNode);
    if (!selectedNode.isEmpty() && !source->scene3d.surfaceEditing()) {
        auto capability = source->scene3d.surfaceCapability(selectedNode);
        // The selected node is already frozen above; geometry belongs to the
        // surface-view result rather than every subsequent model request.
        capability.remove("node_id"); capability.remove("boundsMm"); capability.remove("cam_supported");
        context.insert("selected_surface", capability);
    }
    if (source->scene3d.surfaceEditing())
        context.insert("surface", QJsonObject{{"id", source->scene3d.surfaceContext().value("id")},
            {"name", source->scene3d.surfaceName()}, {"editable", true},
            {"boundsMm", QJsonObject::fromVariantMap(source->scene3d.surfaceBounds())}});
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
    auto cam = context.value("cam").toObject();
    const auto pointPlan = QJsonObject::fromVariantMap(source->scene3d.pointPlan());
    QJsonObject points{{"state", source->scene3d.previewState()}, {"job_available", false}, {"physicalMachine", false}};
    for (const auto &key : {"sourceRevision", "planHash", "pointCount", "validation"})
        if (pointPlan.contains(key)) points.insert(key, pointPlan.value(key));
    cam.insert("glass_points", points);
    context.insert("cam", cam);
    context.insert("capabilities", QJsonObject{{"glass_points", QJsonObject{
        {"supported", !source->project.scene3dCapabilities().value("pointSimulation").toMap().isEmpty()},
        {"has_points", source->scene3d.hasPoints()}, {"can_sample_selected_mesh", source->scene3d.canSampleMesh()},
        {"preview_only", true}}}, {"model_strokes", "2D source+PNG; not human input"}});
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
    const bool text = tool == "mako__project__apply" && args.contains("text");
    if (!generate && !history && !view && !cam && !edit && !text) return false;
    const auto fail = [&](const QString &code, const QString &message) { reject(source, id, code, message); return true; };
    if (source != m_current) return fail("inactive_context", QStringLiteral("原工程已切到后台，请回到该工程后重试"));
    if (args.value("expected_revision").toInteger(-1) != qint64(source->project.revision()))
        return fail("revision_conflict", QStringLiteral("工程在处理期间已修改，本次未覆盖，请按当前工程重试"));
    if (edit && args.value("action") == "cancel") {
        if (source->process.state() == "generating") emit source->project.camCancelRequested();
        if (source->scene3d.previewLocked()) source->scene3d.returnToPointEditing();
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
        if (mode == "surface") {
            const auto frozen = source->agent->state() == "running" ? source->agent->turnContext().value("selected_node_id").toString() : QString{};
            // The frozen selection is the target the user pointed at; node_id is
            // only required when nothing was selected at submit.
            const auto node = args.value("node_id").toString(frozen);
            if (!frozen.isEmpty() && frozen != node)
                return fail("unsupported_scope", QStringLiteral("表面目标与提交时的部件范围不一致"));
            if (node.isEmpty() || !source->scene3d.hasNode(node)) {
                // An unknown ID is a correctable argument, not an unsupported
                // capability: return the real targets so the next step can act.
                source->agent->completeHostTool(id, {{"ok", false}, {"error", QJsonObject{
                    {"code", "invalid_argument"}, {"message", QStringLiteral("node_id 不是当前场景中的板件，请从 editable_surfaces 中选择")},
                    {"retryable", true}, {"details", QJsonObject{{"editable_surfaces", source->scene3d.editableSurfaceTargets()}}}}}});
                return true;
            }
            const auto capability = source->scene3d.surfaceCapability(node);
            if (!capability.value("editable").toBool()) {
                source->agent->completeHostTool(id, {{"ok", false}, {"error", QJsonObject{
                    {"code", "unsupported"}, {"message", capability.value("reason")}, {"retryable", false},
                    {"details", QJsonObject{{"stop_turn", true}, {"surface_capability", capability}}}}}});
                return true;
            }
            source->scene3d.selectNode(node);
            if (source->scene3d.selectedNodeId() != node || !source->scene3d.beginSurfaceEdit())
                return fail("unsupported", QStringLiteral("当前部件没有可编辑的外表面"));
            complete(source, id, {{"revision", qint64(source->project.revision())}, {"view", "surface"},
                {"surface_node_id", source->scene3d.surfaceTargetId()},
                {"surface_binding_id", source->scene3d.surfaceContext().value("id")},
                {"surface_name", source->scene3d.surfaceName()}, {"boundsMm", QJsonObject::fromVariantMap(source->scene3d.surfaceBounds())}});
            return true;
        }
        if (!source->scene3d.hasFurniture() || !QStringList{"whole", "explode", "layout", "assembly"}.contains(mode))
            return fail("unsupported", QStringLiteral("当前工程不支持该板件视图"));
        source->scene3d.endSurfaceEdit();
        source->scene3d.setViewMode(mode);
        if (args.contains("explosion")) source->scene3d.setExplosion(args.value("explosion").toDouble());
        if (args.contains("assembly_step")) source->scene3d.setAssemblyStep(args.value("assembly_step").toInt());
        complete(source, id, {{"view", source->scene3d.viewMode()}});
        return true;
    }
    if (edit) {
        if (args.value("action") != "return_to_edit") return fail("invalid_argument", QStringLiteral("未知加工操作"));
        source->scene3d.returnToPointEditing();
        beginProcessEdit();
        complete(source, id, agentContext(source).value("cam").toObject());
        return true;
    }
    const bool proposal = generate && args.value("action").toString("proposal") == "proposal";
    if (source->process.state() == "ready" && !proposal && !(history && args.value("action") == "save"))
        return fail("process_read_only", QStringLiteral("请先返回参数编辑态再修改工程"));
    const auto result = [this, source, cam] {
        const auto context = agentContext(source);
        QJsonObject content{{"revision", qint64(source->project.revision())},
            {"scene_revision", qint64(source->project.sceneRevision())},
            {"can_undo", source->project.canUndo()}, {"can_redo", source->project.canRedo()},
            {"dirty", source->project.dirty()}};
        // Editing results carry the changed design; full CAM data belongs to CAM operations/status.
        if (cam) content.insert("cam", context.value("cam"));
        else content.insert("cam_stale", source->process.stale());
        for (const auto &key : {"furniture_params", "panel_design"})
            if (context.contains(key)) content.insert(key, context.value(key));
        if (source->scene3d.surfaceEditing()) {
            QJsonArray ids;
            for (const auto &value : source->scene3d.surfaceObjects()) ids.append(value.toMap().value("id").toString());
            content.insert("surface_object_ids", ids);
        }
        return content;
    };
    if (text) {
        const auto frozen = source->agent->state() == "running" ? source->agent->turnContext().value("selected_node_id").toString() : QString{};
        const auto frozenObject = source->agent->state() == "running" ? source->agent->turnContext().value("selected_object_id").toString() : QString{};
        const auto target = args.value("object_id").toString(frozenObject);
        if (args.contains("edits") || args.contains("ink") || args.value("text").toString().trimmed().isEmpty()
            || (!source->scene3d.nodes().isEmpty() && !source->scene3d.surfaceEditing())
            || (!frozen.isEmpty() && frozen != source->scene3d.surfaceTargetId())
            || (!frozenObject.isEmpty() && frozenObject != target))
            return fail("unsupported_scope", QStringLiteral("文字需要二维工程或当前绑定表面，且不能超出提交时的选择范围"));
        const auto currentObjects = [source] {
            return source->scene3d.surfaceEditing() ? source->scene3d.surfaceObjects() : source->project.sceneObjects();
        };
        QStringList beforeIds;
        for (const auto &value : currentObjects()) beforeIds.append(value.toMap().value("id").toString());
        const auto textResult = [source, target, beforeIds, currentObjects](const QString &operation) {
            QJsonObject object;
            for (const auto &value : currentObjects()) {
                const auto candidate = QJsonObject::fromVariantMap(value.toMap());
                if (target.isEmpty() ? candidate.value("kind") == "text" && !beforeIds.contains(candidate.value("id").toString())
                                     : candidate.value("id") == target) { object = candidate; break; }
            }
            QJsonObject content{{"revision", qint64(source->project.revision())},
                {"scene_revision", qint64(source->project.sceneRevision())}, {"operation", operation},
                {"object_id", object.value("id")}, {"text", object.value("content")}, {"object_count", currentObjects().size()}};
            if (source->scene3d.surfaceEditing()) {
                content.insert("surface_node_id", source->scene3d.surfaceTargetId());
                content.insert("surface_binding_id", source->scene3d.surfaceContext().value("id"));
                content.insert("surface_name", source->scene3d.surfaceName());
            }
            return content;
        };
        if (!target.isEmpty()) {
            const auto object = source->object(target);
            if (object.value("kind") != "text") return fail("unsupported_scope", QStringLiteral("目标不是当前范围内可编辑的文字"));
            if (source->scene3d.surfaceEditing()) {
                bool onSurface = false;
                for (const auto &value : source->scene3d.surfaceObjects())
                    onSurface |= value.toMap().value("id").toString() == target;
                if (!onSurface) return fail("unsupported_scope", QStringLiteral("目标文字不属于当前绑定表面"));
            }
            if (object.value("content") == args.value("text")) { complete(source, id, textResult("unchanged")); return true; }
            runProjectTool(source, id, [source, object, args] {
                return source->project.updateText(object, args.value("text").toString());
            }, [textResult] { return textResult("updated"); });
        } else {
            runProjectTool(source, id, [this, source, args] { addText(args.value("text").toString()); return source->project.busy(); },
                [textResult] { return textResult("created"); });
        }
        return true;
    }
    if (generate) {
        if (args.contains("params") == args.contains("design"))
            return fail("invalid_argument", QStringLiteral("params 与 design 必须且只能提供一个"));
        const auto frozen = source->agent->state() == "running" ? source->agent->turnContext().value("selected_node_id").toString() : QString{};
        if (args.value("scope") == "selected_part") {
            const auto node = args.value("node_id").toString();
            auto proposed = args.value("design").toObject();
            auto current = QJsonObject::fromVariantMap(source->scene3d.furnitureParams());
            current.insert("kind", "fingerJointBox");
            const auto oldHoles = current.take("holeArrays").toArray(), newHoles = proposed.take("holeArrays").toArray();
            if (proposal || args.value("action") != "edit" || source->scene3d.furnitureKind() != "finger-joint-box"
                || source->scene3d.selectedPanelRole() != "front" || node != source->scene3d.selectedNodeId()
                || current != proposed || (!frozen.isEmpty() && frozen != node))
                return fail("unsupported_scope", QStringLiteral("局部编辑只支持当前前板孔阵列，不能修改整盒尺寸或其他板件"));
            QJsonArray oldOthers, newOthers; QVariantList front;
            for (const auto &value : oldHoles) if (value.toObject().value("partRole") != "front") oldOthers.append(value);
            for (const auto &value : newHoles) {
                if (value.toObject().value("partRole") == "front") front.append(value.toObject().toVariantMap());
                else newOthers.append(value);
            }
            if (oldOthers != newOthers) return fail("unsupported_scope", QStringLiteral("本次只允许修改前板孔阵列"));
            runProjectTool(source, id, [source, node, front] {
                return source->scene3d.setFrontHoleArrays(node, source->project.revision(), front);
            }, result);
            return true;
        }
        if (args.value("scope") != "whole_project" || (!proposal && !frozen.isEmpty()))
            return fail("unsupported_scope", QStringLiteral("修改整盒尺寸需要整工程范围，请先清除部件选择"));
        if (proposal) { startFurnitureProposal(source, id, args); return true; }
        if (args.value("action") != "edit") return fail("invalid_argument", QStringLiteral("未知板件生成操作"));
        if (args.contains("design") && source->scene3d.hasFurniture()
            && (source->scene3d.furnitureKind() != "finger-joint-box"
                || args.value("design").toObject().value("id") != QJsonValue::fromVariant(source->scene3d.furnitureParams().value("id"))))
            return fail("unsupported_scope", QStringLiteral("更换工程类型或设计身份请生成独立方案"));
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
        if (kind == "glass_points") {
            generateAgentPointPreview(source, id, args);
        } else if (kind == "table_router") {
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
