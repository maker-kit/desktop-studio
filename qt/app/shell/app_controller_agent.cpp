#include "app/shell/app_controller.h"
#include "app/canvas/artwork_render.h"
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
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

QJsonObject AppController::agentSceneOverview(QJsonObject snapshot)
{
    auto scene = snapshot.value("scene").toObject();
    QJsonArray layers;
    for (const auto &value : scene.value("layers").toArray()) {
        const auto source = value.toObject();
        // Generator/CAM setup payloads are available in the explicit full snapshot.
        QJsonObject layer;
        for (const auto &key : {"id", "name", "locked", "visible"})
            if (source.contains(key)) layer.insert(key, source.value(key));
        layers.append(layer);
    }
    scene.insert("layers", layers);
    QJsonArray objects;
    for (const auto &value : scene.value("objects").toArray()) {
        auto object = value.toObject();
        const auto path = object.value(object.value("kind") == "text" ? "outlineD" : "d").toString();
        QJsonObject geometry;
        for (const auto &key : {"d", "outlineD", "glyphs"}) {
            // Keep short editable paths; their source is smaller and more useful than a hash.
            if (QLatin1String(key) == "d" && object.value(key).toString().toUtf8().size() <= 256) continue;
            if (object.contains(key)) geometry.insert(key, object.take(key));
        }
        if (!geometry.isEmpty()) {
            const auto bytes = QJsonDocument(geometry).toJson(QJsonDocument::Compact);
            object.insert("geometry_summary", QJsonObject{{"bytes", bytes.size()},
                {"sha256", QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex())}});
            const auto bounds = canvas::parseCanonicalPath(path).boundingRect();
            if (!bounds.isEmpty()) object.insert("localBoundsMm", QJsonArray{bounds.x(), bounds.y(), bounds.width(), bounds.height()});
        }
        objects.append(object);
    }
    scene.insert("objects", objects);
    auto space = scene.value("space3d").toObject();
    if (!space.isEmpty()) {
        QJsonArray definitions;
        QJsonObject generators;
        for (const auto &value : space.value("definitions").toArray()) {
            auto definition = value.toObject();
            auto extensions = definition.value("extensions").toObject();
            auto generator = extensions.value("generator").toObject();
            if (generator.contains("params")) {
                const auto id = generator.value("id").toString();
                const auto params = generator.take("params");
                // Share identical generator parameters, keeping per-part differences explicit.
                if (!generators.contains(id)) generators.insert(id, params);
                else if (generators.value(id) != params) generator.insert("params", params);
                extensions.insert("generator", generator);
                definition.insert("extensions", extensions);
            }
            definitions.append(definition);
        }
        space.insert("definitions", definitions);
        if (!generators.isEmpty()) space.insert("generator_params", generators);
        scene.insert("space3d", space);
    }
    snapshot.insert("scene", scene);
    snapshot.insert("geometry_details", "Call project.scene with detail:true; read large results with detail_get.");
    return snapshot;
}

void AppController::executeHostTool(ProjectContext *source, const QString &requestId, const QString &tool,
                                    const QJsonObject &arguments)
{
    const bool candidateOnly = source->draftStorage || (source == m_current && proposalScene());
    const bool proposal = tool == "mako__furniture__generate"
        && arguments.value("action").toString("proposal") == "proposal";
    const bool read = QStringList{"mako__studio__status", "mako__device__status", "mako__community__status",
        "mako__project__scene", "mako__project__check", "mako__cam__status"}.contains(tool);
    if (candidateOnly && !read && !proposal) {
        source->agent->completeHostTool(requestId, {{"ok", false}, {"error", QJsonObject{
            {"code", "proposal_not_applied"}, {"message", QStringLiteral("当前是只读候选预览。调整方案请生成独立候选；用户点击对应气泡下的“应用到画布”后才能直接编辑。")},
            {"retryable", false}, {"details", QJsonObject{{"stop_turn", true}}}}}});
        return;
    }
    if (executeAgentInkTool(source, requestId, tool, arguments)) return;
    if (executeDomainTool(source, requestId, tool, arguments)) return;
    const bool mutation = tool == "mako__project__apply" || tool == "mako__project__checkout" || tool == "mako__project__refresh";
    const auto reject = [&](const QString &code, const QString &message) {
        source->agent->completeHostTool(requestId, {{"ok", false}, {"error", QJsonObject{
            {"code", code}, {"message", message}, {"retryable", false}, {"details", QJsonObject{}}}}});
    };
    if (mutation && source != m_current) {
        reject("inactive_context", QStringLiteral("请回到原工程后再修改")); return;
    }
    if (tool == "mako__project__apply") {
        const auto edits = arguments.value("edits").toArray();
        if (!arguments.value("edits").isArray() || edits.isEmpty()) {
            reject("invalid_argument", QStringLiteral("edits需非空命令数组；文字用object_id+text/text_style/transform。")); return;
        }
        for (const auto &value : edits) {
            const auto edit = value.toObject();
            if (!value.isObject() || edit.value("kind").toString().isEmpty()) {
                reject("invalid_argument", QStringLiteral("edits需kind/id。文字用object_id+text_style:{sizeMm}，位置用transform；不传outlineD。")); return;
            }
            const auto kind = edit.value("kind").toString();
            const bool idsRequired = kind == "deleteObjects" || kind == "translateObjects";
            const bool idRequired = QStringList{"setObjectTransform", "replacePath", "replaceText", "replaceInkDrawing",
                "setRoundedRectangleGeometry", "adoptRoundedRectangle", "setObjectBorder", "offsetPath",
                "set3dNodeTransform", "delete3dNodeSubtree", "reparent3dNode"}.contains(kind);
            if ((idRequired && edit.value("id").toString().isEmpty())
                || (idsRequired && (!edit.value("ids").isArray() || edit.value("ids").toArray().isEmpty()))) {
                reject("invalid_argument", QStringLiteral("edits缺id/ids；文字用顶层object_id+text/text_style/transform。")); return;
            }
        }
    }
    if (mutation && source->agent->state() == "running") {
        const auto scope = source->agent->turnContext();
        const auto object = scope.value("selected_object_id").toString(), node = scope.value("selected_node_id").toString();
        if ((!object.isEmpty() || !node.isEmpty()) && (tool != "mako__project__apply"
            || !editsStayInSelection(arguments.value("edits").toArray(), object, node))) {
            reject("unsupported_scope", QStringLiteral("超出固定选择范围。文字用板面内object_id+text_style；整盒尺寸需先取消部件选择后发送。")); return;
        }
    }
    const auto phase = m_device.jobPhase();
    if (mutation && (source->process.state() == "ready" || source->scene3d.previewLocked()
        || QStringList{"downloading", "downloaded", "loaded", "running"}.contains(phase))) {
        reject("process_read_only", QStringLiteral("请先返回编辑态再修改工程")); return;
    }
    if (mutation && (workflowBusy() || m_opening || m_closeTarget)) {
        source->agent->completeHostTool(requestId, {{"ok", false},
            {"error", QJsonObject{{"code", "host_busy"}, {"message", "请等待当前工程或设备操作完成"},
                                   {"retryable", true}, {"details", QJsonObject{}}}}});
        return;
    }
    QJsonObject content;
    if (tool.startsWith("mako__project__"))
        m_agentOperationOwners.insert(source->id + "/" + requestId, source->agent.get());
    if (tool == QStringLiteral("mako__studio__status")) {
        content = agentContext(source);
        // CAM has its own status tool; avoid repeating it in a parallel status batch.
        content.remove("cam");
        content.remove("device");
        content.remove("furniture_params");
        content.remove("panel_design");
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
        if (arguments.contains("furniture_schema")) {
            const auto properties = source->project.furnitureRequestSchema().value("properties").toObject();
            if (properties.isEmpty()) {
                reject("unsupported", QStringLiteral("当前 Maker SDK 未提供家具生成请求结构，请更新 SDK 后重试"));
                return;
            }
            const auto family = arguments.value("furniture_schema").toString();
            QJsonObject schema;
            if (family == "params") schema = properties.value(family).toObject();
            else {
                for (const auto &entry : properties.value("design").toObject().value("oneOf").toArray()) {
                    const auto variant = entry.toObject();
                    if (variant.value("properties").toObject().value("kind").toObject().value("const") != family) continue;
                    schema = variant;
                    break;
                }
            }
            if (arguments.contains("schema_property"))
                schema = schema.value("properties").toObject().value(arguments.value("schema_property").toString()).toObject();
            if (schema.isEmpty()) {
                reject("invalid_argument", QStringLiteral("未找到指定的家具类型或参数"));
                return;
            }
            source->agent->completeHostTool(requestId, {{"ok", true}, {"content", schema}});
            return;
        }
        if (source->project.snapshotHostProject(requestId)) {
            if (!arguments.value("detail").toBool()) m_agentSceneOverviews.insert(source->id + "/" + requestId);
            return;
        }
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
        source->agent->completeHostTool(requestId,
            {{QStringLiteral("ok"), false},
             {QStringLiteral("error"), QJsonObject{{QStringLiteral("code"), QStringLiteral("tool_not_available")},
                                                    {QStringLiteral("message"), QStringLiteral("宿主未注册该能力")},
                                                    {QStringLiteral("retryable"), false},
                                                    {QStringLiteral("details"), QJsonObject{}}}}});
        return;
    }
    if (content.contains(QStringLiteral("error"))) {
        source->agent->completeHostTool(requestId,
            {{QStringLiteral("ok"), false},
             {QStringLiteral("error"), QJsonObject{{QStringLiteral("code"), QStringLiteral("invalid_host_request")},
                                                    {QStringLiteral("message"), content.value(QStringLiteral("error")).toString()},
                                                    {QStringLiteral("retryable"), false},
                                                    {QStringLiteral("details"), QJsonObject{}}}}});
        return;
    }
    source->agent->completeHostTool(requestId,
        {{QStringLiteral("ok"), true},
         {QStringLiteral("content"), content},
         {QStringLiteral("summary"), QStringLiteral("Read current Cavo Studio state")},
         {QStringLiteral("metadata"), QJsonObject{{QStringLiteral("source"), QStringLiteral("maker-desktop")}}}});
}

} // namespace cavo::shell
