#include "app/project/maker_sdk_adapter.h"
#include "app/project/surface_binding.h"
#include <QJsonDocument>
#include <QScopeGuard>
#include <QRegularExpression>
#include <QSet>

namespace cavo::project {

PortResult MakerSdkAdapter::startCam(std::uint64_t revision, const QJsonObject &context)
{
    if (!m_project)
        return PortResult::failure(QStringLiteral("no_project"), QStringLiteral("尚未打开 maker-sdk 工程"));
    if (m_task)
        return PortResult::failure(QStringLiteral("busy"), QStringLiteral("已有 CAM 任务正在运行"));
    const bool router = context.contains("furnitureLayoutId");
    const bool panel = context.contains("panelLayoutId");
    if (int(router) + int(panel) + int(context.contains("surfaceBindingId")) > 1
        || (context.contains("router") && !router))
        return PortResult::failure("invalid_argument", QStringLiteral("整板与表面加工范围不能混用"));
    const auto profileId = context.value(QStringLiteral("profileId")).toString(router ? "cavo-virtual-router-v1" : "cavo-virtual-c-v1");
    const auto profileVersion = context.value(QStringLiteral("profileVersion")).toString(QStringLiteral("1"));
    QJsonObject request{{QStringLiteral("schemaVersion"), 1},
                        {QStringLiteral("sourceRevision"), static_cast<qint64>(revision)},
                        {QStringLiteral("machineProfile"), QJsonObject{{QStringLiteral("id"), profileId},
                                                                       {QStringLiteral("version"), profileVersion}}},
                        {QStringLiteral("toleranceMm"), context.value(QStringLiteral("toleranceMm")).toDouble(0.05)}};
    QJsonObject frozen = request;
    if (router) {
        const auto result = freezeRouterRequest(revision, context, request, frozen);
        if (!result.ok) return result;
    }
    if (panel) {
        const auto cap = m_capabilities.value("cam").toObject().value("panelLaserCut").toObject();
        if (cap.value("requestField") != "panelLayoutId" || cap.value("planSchemaVersion") != 3
            || cap.value("coordinateSpace") != "sheet-layout" || cap.value("selection") != "audited-layout-objects"
            || cap.value("jobReader") != true || cap.value("physicalMachine") != false
            || cap.value("validation") != "virtual-runtime-only")
            return PortResult::failure("unsupported", QStringLiteral("当前 SDK 不支持排版范围板件切割"));
        const auto id = context.value("panelLayoutId").toString();
        const auto source = snapshot();
        if (!source.ok) return source;
        if (source.payload.value("revision").toInteger(-1) != qint64(revision))
            return PortResult::failure("revision_conflict", QStringLiteral("排版已变化，请重新生成板件切割"));
        QJsonArray ids;
        for (const auto &value : source.payload.value("scene").toObject().value("layers").toArray()) {
            const auto audit = value.toObject().value("cavoFurnitureLayout").toObject();
            if (audit.value("layoutId") != id || id.isEmpty()) continue;
            for (const auto &part : audit.value("parts").toArray()) ids.append(part.toObject().value("layoutObjectId"));
        }
        if (ids.isEmpty()) return PortResult::failure("invalid_layout", QStringLiteral("未找到板件排版审计"));
        request.insert("panelLayoutId", id);
        frozen.insert("panelLayoutId", id);
        frozen.insert("panelObjectIds", ids);
    }
    if (context.contains("surfaceBindingId")) {
        const auto capability = m_capabilities.value("scene3d").toObject().value("surfaceBindings").toObject().value("surfacePlan").toObject();
        if (!supportsSurfacePlan(capability) || !supportsSurfaceJob(m_capabilities.value("cam").toObject().value("surfaceEngraving").toObject()))
            return PortResult::failure("unsupported", QStringLiteral("当前 SDK 尚未提供表面专用加工计划"));
        for (const auto *field : {"surfaceBinding", "objectIds", "planeToDefinition", "boundsMm", "coordinateSpace"})
            if (context.contains(field)) return PortResult::failure("invalid_argument", QStringLiteral("表面加工范围必须由 SDK 绑定解析"));
        const auto id = context.value("surfaceBindingId").toString();
        const auto source = snapshot();
        if (!source.ok) return source;
        if (source.payload.value("revision").toInteger(-1) != qint64(revision))
            return PortResult::failure("revision_conflict", QStringLiteral("源工程已变化，请重新生成表面预览"));
        QJsonObject binding;
        for (const auto &value : source.payload.value("scene").toObject().value("space3d").toObject().value("surfaceBindings").toArray())
            if (value.toObject().value("id").toString() == id) binding = value.toObject();
        if (id.isEmpty() || binding.isEmpty())
            return PortResult::failure("invalid_binding", QStringLiteral("未找到当前表面绑定，请先添加内容"));
        request.insert("surfaceBindingId", id);
        frozen.insert("surfaceBinding", binding);
    }
    const auto requestBytes = QJsonDocument(request).toJson(QJsonDocument::Compact);
    const auto status = m_startCam(m_project, bytes(requestBytes), &m_task);
    if (status != MAKER_STATUS_OK)
        return failure(status);
    m_taskKind = TaskKind::Cam;
    m_camRequest = frozen;
    m_camCancelled = false;
    m_taskPath = context.value(QStringLiteral("jobOutputPath")).toString();
    return PortResult::success({{QStringLiteral("state"), QStringLiteral("running")}});
}

PortResult MakerSdkAdapter::pollCam()
{
    if (!m_task || m_taskKind != TaskKind::Cam)
        return PortResult::failure(QStringLiteral("no_task"), QStringLiteral("没有 CAM 任务"));
    maker_buffer output{};
    auto result = jsonResult(m_taskPoll(m_task, &output), output);
    const auto state = result.payload.value(QStringLiteral("state")).toString();
    if (result.ok && (state == "running" || state == "queued")) return result;
    const auto cleanup = qScopeGuard([&] { releaseTask(); m_taskKind = TaskKind::None; m_taskPath.clear(); m_camRequest = {}; m_camCancelled = false; });
    if (!result.ok) return result;
    // Cancellation can arrive after SDK completion but before the host accepts its artifacts.
    if (m_camCancelled) return PortResult::failure("cancelled", QStringLiteral("加工预览已取消"));
    if (state == "succeeded") {
        maker_buffer planBuffer{};
        auto plan = jsonResult(m_taskTakePlan(m_task, &planBuffer), planBuffer);
        if (!plan.ok) return plan;
        const auto current = snapshot();
        if (!current.ok) return current;
        if (result.payload.value("stale").toBool() || result.payload.value("sourceRevision") != m_camRequest.value("sourceRevision")
            || current.payload.value("revision") != m_camRequest.value("sourceRevision"))
            return PortResult::failure("stale", QStringLiteral("源工程已变化，请重新生成加工预览"));
        const auto binding = m_camRequest.value("surfaceBinding");
        const bool surface = binding.isObject();
        const bool router = m_camRequest.contains("furnitureLayoutId");
        const bool panel = m_camRequest.contains("panelLayoutId");
        if (router) {
            const auto validation = validateRouterPlan(plan.payload, result.payload, current.payload);
            if (!validation.ok) return validation;
        } else if (plan.payload.value("schemaVersion").toInt() != (panel ? 3 : surface ? 2 : 1)
            || plan.payload.value("sourceRevision") != m_camRequest.value("sourceRevision")
            || plan.payload.value("machineProfile") != m_camRequest.value("machineProfile")
            || plan.payload.value("surfaceBinding") != binding
            || (surface && (plan.payload.value("coordinateSpace") != "surface-local"
                || result.payload.value("surfaceBindingId") != binding.toObject().value("id")))
            || plan.payload.value("planHash") != result.payload.value("planHash")
            || !QRegularExpression("^sha256:[0-9a-f]{64}$").match(plan.payload.value("planHash").toString()).hasMatch()
            || plan.payload.value("unit") != "mm" || plan.payload.value("physicalMachine") != false
            || plan.payload.value("validation") != "virtual-runtime-only"
            || result.payload.value("physicalMachine") != false || result.payload.value("validation") != "virtual-runtime-only")
            return PortResult::failure("plan_mismatch", QStringLiteral("加工计划与冻结的工程、表面或任务不一致"));
        if (surface && (!surfacePlacementMatches(plan.payload, current.payload.value("scene").toObject())
            || result.payload.value("jobProfile") != plan.payload.value("machineProfile")
            || result.payload.value("jobCoordinateSpace") != "surface-local" || result.payload.value("jobUnit") != "mm"
            || !QRegularExpression("^[0-9a-f]{64}$").match(result.payload.value("jobSha256").toString()).hasMatch()
            || result.payload.value("jobBytes").toInteger() <= 0 || result.payload.value("jobMime") != "text/x-gcode"
            || result.payload.value("jobExtension") != ".gcode"))
            return PortResult::failure("plan_mismatch", QStringLiteral("SDK 表面作业摘要、机型或定位与当前板面不一致"));
        if (panel) {
            QSet<QString> expected, covered;
            for (const auto &value : m_camRequest.value("panelObjectIds").toArray()) expected.insert(value.toString());
            for (const auto &value : plan.payload.value("operations").toArray()) covered.insert(value.toObject().value("sourceObjectId").toString());
            if (plan.payload.value("panelLayoutId") != m_camRequest.value("panelLayoutId")
                || result.payload.value("panelLayoutId") != m_camRequest.value("panelLayoutId")
                || plan.payload.value("coordinateSpace") != "sheet-layout" || !plan.payload.value("panelProcess").isObject()
                || covered != expected)
                return PortResult::failure("plan_mismatch", QStringLiteral("板件切割范围与排版审计不一致"));
        }
        result.payload[QStringLiteral("plan")] = plan.payload;
        result.payload[QStringLiteral("planId")] = result.payload.value(QStringLiteral("planHash"));
        const auto preview = takePreview(result.payload);
        if (!preview.ok) return preview;
        if (!router) {
            const auto job = takeJobArtifact(m_taskPath, result.payload);
            if (!job.ok) return job;
            QJsonObject metadata;
            for (const auto *field : {"jobSha256", "jobBytes", "jobProfile", "jobCoordinateSpace", "jobUnit", "surfaceBindingId"})
                if (result.payload.contains(field)) metadata.insert(field, result.payload.value(field));
            metadata.insert("sdkDigestVerified", result.payload.value("sdkDigestVerified"));
            result.payload.insert("jobMetadata", metadata);
        }
    }
    return result;
}

PortResult MakerSdkAdapter::cancelCam()
{
    if (!m_task)
        return PortResult::success();
    if (m_taskKind != TaskKind::Cam)
        return PortResult::failure(QStringLiteral("busy"), QStringLiteral("当前运行的不是 CAM 任务"));
    const auto status = m_taskCancel(m_task);
    if (status == MAKER_STATUS_OK) m_camCancelled = true;
    return status == MAKER_STATUS_OK ? PortResult::success() : failure(status);
}

} // namespace cavo::project
