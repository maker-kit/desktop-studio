#include "app/project/maker_sdk_adapter.h"
#include "app/project/surface_binding.h"
#include <QJsonDocument>
#include <QScopeGuard>
#include <QRegularExpression>

namespace cavo::project {

PortResult MakerSdkAdapter::startCam(std::uint64_t revision, const QJsonObject &context)
{
    if (!m_project)
        return PortResult::failure(QStringLiteral("no_project"), QStringLiteral("尚未打开 maker-sdk 工程"));
    if (m_task)
        return PortResult::failure(QStringLiteral("busy"), QStringLiteral("已有 CAM 任务正在运行"));
    const bool router = context.contains("furnitureLayoutId");
    if (router && context.contains("surfaceBindingId"))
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
    if (context.contains("surfaceBindingId")) {
        const auto capability = m_capabilities.value("scene3d").toObject().value("surfaceBindings").toObject().value("surfacePlan").toObject();
        if (!supportsSurfacePlan(capability))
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
        if (router) {
            const auto validation = validateRouterPlan(plan.payload, result.payload, current.payload);
            if (!validation.ok) return validation;
        } else if (plan.payload.value("schemaVersion").toInt() != (surface ? 2 : 1)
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
        result.payload[QStringLiteral("plan")] = plan.payload;
        result.payload[QStringLiteral("planId")] = result.payload.value(QStringLiteral("planHash"));
        const auto preview = takePreview(result.payload);
        if (!preview.ok) return preview;
        if (!router) {
            const auto job = takeJobArtifact(m_taskPath, result.payload);
            if (!job.ok) return job;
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
