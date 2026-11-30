#include "app/shell/app_controller.h"
#include "app/project/surface_binding.h"
#include <QFileInfo>
#include <QFile>
#include <QCryptographicHash>
#include <QSet>
#include <QTimer>
#include <utility>

namespace cavo::shell {
namespace {
bool artifactMatches(const process::ProcessSession &process)
{
    QFile file(process.jobPath());
    if (process.jobSha256().size() != 64 || process.jobSizeBytes() <= 0
        || !file.open(QIODevice::ReadOnly) || file.size() != process.jobSizeBytes()) return false;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return hash.addData(&file) && hash.result().toHex() == process.jobSha256().toLatin1();
}
}

QString AppController::supportedPanelLayoutId(const ProjectContext &ctx) const
{
    if (ctx.project.busy() || ctx.project.sceneRevision() != ctx.project.revision()
        || ctx.scene3d.furnitureKind() != "finger-joint-box") return {};
    bool supported = false;
    for (const auto &value : ctx.project.space3d().value("definitions").toArray()) {
        const auto generator = value.toObject().value("extensions").toObject().value("generator").toObject();
        if (generator.value("id") == "finger-joint-box"
            && generator.value("params").toObject().value("virtualLaserCut").isObject()) supported = true;
    }
    if (!supported) return {};
    const auto audit = ctx.scene3d.furnitureLayoutAudit();
    if (audit.value("parts").toList().isEmpty()) return {};
    for (const auto &value : audit.value("diagnostics").toList())
        if (value.toMap().value("severity") != "info") return {};
    return audit.value("layoutId").toString();
}

bool AppController::executableJobScopeValid(const ProjectContext &ctx) const
{
    const auto plan = ctx.process.plan();
    if (plan.contains("surfaceBinding")) {
        const auto binding = plan.value("surfaceBinding").toMap();
        const auto metadata = ctx.process.jobMetadata();
        if (ctx.project.sceneRevision() != ctx.project.revision() || plan.value("schemaVersion").toInt() != 2
            || plan.value("coordinateSpace") != "surface-local" || plan.value("unit") != "mm"
            || plan.value("sourceRevision").toULongLong() != ctx.project.revision() || plan.value("planHash") != ctx.process.planId()
            || plan.contains("panelLayoutId") || plan.contains("furnitureLayoutId") || plan.contains("panelProcess")
            || plan.value("physicalMachine") != false || ctx.process.physicalMachine()
            || plan.value("validation") != "virtual-runtime-only" || ctx.process.validation() != "virtual-runtime-only"
            || plan.value("machineProfile").toMap() != QVariantMap{{"id", "cavo-virtual-c-v1"}, {"version", "1"}}
            || metadata.value("sdkDigestVerified") != true || metadata.value("jobSha256") != ctx.process.jobSha256()
            || ctx.process.jobMime() != "text/x-gcode"
            || metadata.value("jobBytes").toInteger() != ctx.process.jobSizeBytes()
            || metadata.value("jobCoordinateSpace") != "surface-local" || metadata.value("jobUnit") != "mm"
            || metadata.value("jobProfile") != QJsonValue::fromVariant(plan.value("machineProfile"))
            || metadata.value("surfaceBindingId") != QJsonValue::fromVariant(binding.value("id"))) return false;
        const auto targetNode = binding.value("nodeId").toString();
        if (ctx.scene3d.surfaceEditing()) {
            if (ctx.scene3d.surfaceContext().value("id").toString() != binding.value("id").toString()) return false;
        } else if (binding.value("scope") == "instance" && ctx.scene3d.selectedNodeId() != targetNode) return false;
        if (!project::surfacePlacementMatches(QJsonObject::fromVariantMap(plan),
            {{"space3d", ctx.project.space3d()}, {"layers", ctx.project.sceneLayers()}})) return false;
        QSet<QString> ids;
        for (const auto &value : binding.value("objectIds").toList()) ids.insert(value.toString());
        const auto operations = plan.value("operations").toList();
        if (ids.isEmpty() || operations.isEmpty()) return false;
        for (const auto &value : operations) {
            const auto op = value.toMap();
            if (!ids.contains(op.value("sourceObjectId").toString())
                || !QStringList{"engraveLine", "engraveFill", "raster"}.contains(op.value("mode").toString())) return false;
        }
        return true;
    }
    // A plate editor must never silently dispatch an existing whole-sheet job.
    if (ctx.scene3d.surfaceEditing()) return false;
    if (ctx.scene3d.nodes().isEmpty()) return !plan.contains("panelLayoutId") && !plan.contains("panelProcess");
    const auto layoutId = supportedPanelLayoutId(ctx);
    if (layoutId.isEmpty() || plan.value("panelLayoutId") != layoutId || plan.value("schemaVersion").toInt() != 3
        || plan.value("coordinateSpace") != "sheet-layout" || plan.value("sourceRevision").toULongLong() != ctx.project.revision()
        || plan.value("planHash") != ctx.process.planId() || !plan.value("panelProcess").canConvert<QVariantMap>()
        || plan.contains("surfaceBinding") || plan.contains("surfaceBindingId") || plan.contains("furnitureLayoutId")
        || plan.value("unit") != "mm" || ctx.process.physicalMachine() || !plan.contains("physicalMachine") || plan.value("physicalMachine").toBool()
        || plan.value("validation") != "virtual-runtime-only" || ctx.process.validation() != "virtual-runtime-only") return false;
    const auto profile = plan.value("machineProfile").toMap();
    if (profile.value("id") != "cavo-virtual-c-v1" || profile.value("version") != "1") return false;
    QSet<QString> expected, covered;
    for (const auto &part : ctx.scene3d.furnitureLayoutAudit().value("parts").toList())
        expected.insert(part.toMap().value("layoutObjectId").toString());
    for (const auto &operation : plan.value("operations").toList())
        covered.insert(operation.toMap().value("sourceObjectId").toString());
    return !expected.isEmpty() && !expected.contains(QString{}) && covered == expected;
}

void AppController::setupJobExecution()
{
    connect(&m_assets, &community::AssetService::diagnostic, this, [this](const QString &event, const QJsonObject &metadata) {
        if (metadata.value("ticket_purpose") != "job") return;
        auto record = jobDiagnosticMetadata();
        for (auto it = metadata.begin(); it != metadata.end(); ++it) record.insert(it.key(), it.value());
        m_device.logJobDiagnostic(event, record);
    });
    const auto changed = [this] {
        if (m_workflow == Workflow::JobGenerating) m_jobPreparationIndex = 0;
        else if (m_workflow == Workflow::JobUpload || m_workflow == Workflow::JobTicket || m_workflow == Workflow::JobSynchronizing) m_jobPreparationIndex = 1;
        else {
            const auto stage = m_device.dispatchStage();
            if (stage == "awaiting_download_acceptance" || stage == "awaiting_downloaded") m_jobPreparationIndex = 2;
            else if (stage == "awaiting_loaded") m_jobPreparationIndex = 3;
            else if (stage == "awaiting_homed") m_jobPreparationIndex = 4;
            else if (stage == "ready_to_start" || stage == "awaiting_start_confirmation") m_jobPreparationIndex = 5;
            else if (stage == "awaiting_running" || stage == "running") m_jobPreparationIndex = 6;
            else if (stage == "finished") m_jobPreparationIndex = 7;
        }
        emit jobExecutionChanged();
    };
    connect(this, &AppController::workflowChanged, this, changed);
    connect(this, &AppController::activeContextChanged, this, changed);
    connect(&m_device, &device::DeviceSession::jobChanged, this, changed);
    connect(&m_device, &device::DeviceSession::stateChanged, this, changed);
    connect(&m_device, &device::DeviceSession::stateChanged, this, [this] {
        if (m_workflow == Workflow::JobSynchronizing) QTimer::singleShot(0, this, &AppController::continueJobPreparation);
    });
    connect(&m_assets, &community::AssetService::progressChanged, this, changed);
    connect(&m_assets, &community::AssetService::progressChanged, this, [this] {
        if (m_workflow != Workflow::JobUpload) return;
        auto metadata = jobDiagnosticMetadata();
        metadata.insert("uploaded_bytes", m_assets.uploadedBytes());
        metadata.insert("upload_total_bytes", m_assets.uploadTotalBytes());
        m_device.logJobDiagnostic("artifact_upload_progress", metadata);
    });
    connect(&m_assets, &community::AssetService::artifactUploaded, this, [this](const QString &purpose, const QVariantMap &artifact) {
        if (m_workflow != Workflow::JobUpload || purpose != "job") return;
        auto metadata = jobDiagnosticMetadata();
        metadata.insert("artifact_sha256", artifact.value("sha256").toString());
        metadata.insert("artifact_bytes", artifact.value("size_bytes").toLongLong());
        metadata.insert("ticket_valid", jobOwnershipValid() && artifact.value("sha256") == m_jobOwnership.value("jobSha256")
            && artifact.value("size_bytes").toLongLong() == m_jobOwnership.value("jobSizeBytes").toLongLong());
        m_device.logJobDiagnostic("artifact_uploaded", metadata);
    });
    connect(&m_assets, &community::AssetService::failed, this, [this](const QString &code, const QString &) {
        if (m_workflow != Workflow::JobUpload && m_workflow != Workflow::JobTicket) return;
        auto metadata = jobDiagnosticMetadata(); metadata.insert("failure_code", code);
        m_device.logJobDiagnostic("artifact_transfer_failed", metadata);
    });
    connect(&m_device, &device::DeviceSession::startConfirmationRequested, this, [this](const QString &) {
        if (!jobStartConfirmation().isEmpty()) emit jobStartConfirmationRequested();
        else { m_device.cancelStartConfirmation(); showToast(QStringLiteral("工程、加工计划或设备状态已变化，未启动作业")); }
    });
}

QJsonObject AppController::jobDiagnosticMetadata() const
{
    return {{"owner_context_id", m_jobOwnership.value("ownerContextId").toString()},
        {"source_revision", qint64(m_jobOwnership.value("projectRevision").toULongLong())},
        {"plan_id", m_jobOwnership.value("planId").toString()},
        {"artifact_sha256", m_jobOwnership.value("jobSha256").toString()},
        {"artifact_bytes", m_jobOwnership.value("jobSizeBytes").toLongLong()}};
}

bool AppController::jobOwnershipValid(bool includeRuntime) const
{
    return m_workflowOwner && m_workflowOwner == m_current
        && m_jobOwnership.value("ownerContextId") == m_workflowOwner->id
        && m_jobOwnership.value("projectRevision").toULongLong() == m_workflowOwner->project.revision()
        && m_jobOwnership.value("planId").toString() == m_workflowOwner->process.planId()
        && m_jobOwnership.value("artifactHash").toString() == m_workflowOwner->process.artifactHash()
        && m_jobOwnership.value("jobSha256").toString() == m_workflowOwner->process.jobSha256()
        && m_jobOwnership.value("jobSizeBytes").toLongLong() == m_workflowOwner->process.jobSizeBytes()
        && m_jobOwnership.value("panelLayoutId").toString() == m_workflowOwner->process.plan().value("panelLayoutId").toString()
        && m_jobOwnership.value("surfaceBindingId").toString() == m_workflowOwner->process.plan().value("surfaceBinding").toMap().value("id").toString()
        && m_jobOwnership.value("jobMetadata").toJsonObject() == m_workflowOwner->process.jobMetadata()
        && (!m_workflowOwner->process.plan().contains("surfaceBinding")
            || m_jobOwnership.value("surfacePlacement").toMap() == m_workflowOwner->process.plan().value("surfacePlacement").toMap())
        && executableJobScopeValid(*m_workflowOwner) && artifactMatches(m_workflowOwner->process)
        && (!includeRuntime || m_jobOwnership.value("runtimeId").toString() == m_device.runtimeId())
        && m_jobOwnership.value("deviceId").toString() == m_device.deviceId()
        && m_workflowOwner->process.canStart() && m_device.connectionState() == "connected"
        && (m_workflowOwner->process.physicalMachine() || m_device.simulated());
}

bool AppController::canRestartJobPreparation() const
{
    return m_workflow == Workflow::JobRunning && jobOwnershipValid(false)
        && !m_workflowOwner->process.physicalMachine() && !m_workflowOwner->project.busy()
        && m_assets.configured() && m_device.canAbandonPreparation();
}

bool AppController::restartJobPreparation()
{
    if (!canRestartJobPreparation()) {
        m_device.logJobDiagnostic("preparation_restart_rejected", jobDiagnosticMetadata());
        showToast(QStringLiteral("工程、产物或设备状态已变化，不能放弃旧准备并重新准备")); return false;
    }
    m_device.logJobDiagnostic("preparation_restart_confirmed", jobDiagnosticMetadata());
    if (!m_device.abandonPreparation()) return false;
    finishWorkflow(QStringLiteral("已放弃本地旧准备，正在重新准备"));
    prepareJob();
    return workflowBusy();
}

QVariantMap AppController::jobStartConfirmation() const
{
    if (m_workflow != Workflow::JobRunning || !jobOwnershipValid() || !m_device.startReady()
        || (m_device.dispatchStage() != "awaiting_start_confirmation" && m_device.dispatchStage() != "ready_to_start")) return {};
    return {{"jobId", m_jobOwnership.value("jobId")}, {"deviceId", m_device.deviceId()},
        {"projectTitle", m_workflowOwner->project.title()}, {"simulated", m_device.simulated()},
        {"scopeLabel", m_jobOwnership.value("scopeLabel")},
        {"estimatedSeconds", m_workflowOwner->process.plan().value("estimatedSeconds")}};
}

bool AppController::requestJobStartConfirmation()
{
    return jobOwnershipValid() && m_device.requestStartConfirmation();
}

bool AppController::confirmJobStart(const QString &jobId)
{
    if (!jobOwnershipValid() || m_jobOwnership.value("jobId").toString() != jobId || !m_device.confirmStart(jobId)) {
        m_device.cancelStartConfirmation(); showToast(QStringLiteral("作业或设备状态已变化，请重新检查后启动")); return false;
    }
    return true;
}

void AppController::cancelJobStartConfirmation() { m_device.cancelStartConfirmation(); }

void AppController::prepareJob()
{
    if (aiDraft() || proposalScene()) return;
    if (workflowBusy() || projectContext().project.busy() || m_device.connectionState() != "connected" || !m_assets.configured()) {
        showToast(QStringLiteral("请先连接设备、配置对象存储并等待当前操作完成")); return;
    }
    const bool surface = projectContext().scene3d.surfaceEditing();
    const auto surfaceId = projectContext().scene3d.surfaceContext().value("id").toString();
    const auto planSurface = projectContext().process.plan().value("surfaceBinding").toMap().value("id").toString();
    if (projectContext().process.canStart() && (!surface || planSurface == surfaceId)) { startJob(); return; }
    m_jobOwnership = {{"ownerContextId", projectContext().id}, {"projectRevision", projectContext().project.revision()}};
    m_device.logJobDiagnostic("preparation_generation_started", jobDiagnosticMetadata());
    if (surface) {
        m_jobOwnership.insert("surfaceBindingId", surfaceId);
        generateCam();
    } else if (!projectContext().scene3d.nodes().isEmpty()) {
        const auto layoutId = supportedPanelLayoutId(projectContext());
        if (layoutId.isEmpty()) { m_jobOwnership.clear(); showToast(QStringLiteral("当前三维场景仅支持预览，或板件排版检查未通过")); return; }
        m_jobOwnership.insert("panelLayoutId", layoutId);
        generatePanelPreview();
    } else generateCam();
    if (projectContext().process.state() == "generating") setWorkflow(Workflow::JobGenerating, QStringLiteral("正在生成真实 G-code"));
    else { m_jobOwnership.clear(); showToast(projectContext().process.statusLabel()); }
}

void AppController::continueJobPreparation()
{
    if (m_workflow == Workflow::JobSynchronizing) {
        if (m_device.connectionState() == "recovering") return;
        const auto ticket = std::exchange(m_jobDownloadTicket, {});
        if (!jobOwnershipValid(false) || ticket.isEmpty()) {
            m_device.logJobDiagnostic("download_snapshot_guard_rejected", jobDiagnosticMetadata());
            failWorkflow(QStringLiteral("下发前状态同步失败，或工程、计划、产物已变化；未发送下载命令")); return;
        }
        m_jobOwnership.insert("runtimeId", m_device.runtimeId());
        m_device.logJobDiagnostic("download_snapshot_guard_ready", jobDiagnosticMetadata());
        setWorkflow(Workflow::JobRunning, QStringLiteral("设备正在下载、装载并回零，启动前需要确认"));
        m_device.startJob({{"file_url", ticket.value("url")}});
        return;
    }
    if (m_workflow != Workflow::JobGenerating || !m_workflowOwner || m_workflowOwner->project.busy()) return;
    if (m_jobOwnership.value("ownerContextId") != m_workflowOwner->id
        || m_jobOwnership.value("projectRevision").toULongLong() != m_workflowOwner->project.revision()
        || (!m_jobOwnership.value("surfaceBindingId").toString().isEmpty()
            && m_jobOwnership.value("surfaceBindingId").toString() != m_workflowOwner->scene3d.surfaceContext().value("id").toString())
        || (!m_jobOwnership.value("panelLayoutId").toString().isEmpty()
            && m_jobOwnership.value("panelLayoutId").toString() != supportedPanelLayoutId(*m_workflowOwner))) {
        failWorkflow(QStringLiteral("生成期间工程已变化，请重新准备加工")); return;
    }
    if (m_workflowOwner->process.state() == "ready") {
        auto metadata = jobDiagnosticMetadata();
        metadata.insert("plan_id", m_workflowOwner->process.planId());
        metadata.insert("artifact_sha256", m_workflowOwner->process.jobSha256());
        metadata.insert("artifact_bytes", m_workflowOwner->process.jobSizeBytes());
        m_device.logJobDiagnostic("preparation_generation_ready", metadata);
        if (m_device.connectionState() != "connected" || !m_assets.configured()) failWorkflow(QStringLiteral("生成期间连接状态已变化，请重新准备加工"));
        else startJob();
    }
    else if (m_workflowOwner->process.state() != "generating") {
        auto metadata = jobDiagnosticMetadata(); metadata.insert("process_state", m_workflowOwner->process.state());
        m_device.logJobDiagnostic("preparation_generation_failed", metadata);
        failWorkflow(m_workflowOwner->process.statusLabel());
    }
}

void AppController::cancelJobPreparation()
{
    if (m_workflow == Workflow::JobSynchronizing) {
        m_jobDownloadTicket = {}; finishWorkflow(QStringLiteral("已取消准备加工"));
    } else if (m_workflow == Workflow::JobGenerating) {
        emit m_workflowOwner->project.camCancelRequested(); finishWorkflow(QStringLiteral("已取消准备加工"));
    } else if (m_workflow == Workflow::JobUpload || m_workflow == Workflow::JobTicket) {
        m_assets.cancelTransfer(); finishWorkflow(QStringLiteral("已取消准备加工"));
    } else if (m_workflow == Workflow::JobRunning) m_device.cancelJob();
}

QVariantList AppController::jobPreparationSteps() const
{
    if (m_jobOwnership.isEmpty()) return {};
    const QStringList labels{QStringLiteral("生成 G-code"), QStringLiteral("上传作业"), QStringLiteral("下载作业"),
        QStringLiteral("装载作业"), QStringLiteral("设备回零"), QStringLiteral("确认启动"), QStringLiteral("加工")};
    QVariantList steps;
    for (int i = 0; i < labels.size(); ++i) {
        QString state = i < m_jobPreparationIndex ? "done" : i == m_jobPreparationIndex ? "current" : "waiting";
        QString detail;
        if (i == 1 && state == "current" && m_assets.uploadTotalBytes() > 0)
            detail = QStringLiteral("%1 / %2 B").arg(m_assets.uploadedBytes()).arg(m_assets.uploadTotalBytes());
        if (i == 1 && state == "current" && m_workflow == Workflow::JobSynchronizing) detail = QStringLiteral("下发前同步设备");
        if (i == 2 && state == "current" && m_device.jobPhase() == "downloading" && m_device.downloadReceived() >= 0)
            detail = m_device.downloadTotal() > 0
                ? QStringLiteral("%1 / %2 B").arg(m_device.downloadReceived()).arg(m_device.downloadTotal())
                : QStringLiteral("已接收 %1 B").arg(m_device.downloadReceived());
        if (state == "current" && m_device.dispatchStage() == "terminal_unknown") { state = "unknown"; detail.clear(); }
        else if (state == "current" && m_device.dispatchStage() == "failed") state = "failed";
        else if (state == "current" && m_device.dispatchStage() == "cancelled") state = "cancelled";
        steps.append(QVariantMap{{"label", labels[i]}, {"state", state}, {"detail", detail}});
    }
    return steps;
}

void AppController::startJob()
{
    if (aiDraft() || proposalScene()) return;
    const auto reject = [this](const QString &message) {
        if (m_workflow == Workflow::JobGenerating) failWorkflow(message);
        else showToast(message);
    };
    if (!executableJobScopeValid(projectContext())) {
        reject(QStringLiteral("作业与当前板面或排版范围不一致，请重新生成对应的虚拟加工；铣削与内雕仍仅支持预览"));
        return;
    }
    if (workflowBusy() && m_workflow != Workflow::JobGenerating) {
        showToast(QStringLiteral("请等待当前操作完成：%1").arg(m_workflowStatus));
        return;
    }
    if (!projectContext().process.canStart() || !QFileInfo::exists(projectContext().process.jobPath())) {
        reject(QStringLiteral("当前 CAM 没有可验证的 JobArtifact"));
        return;
    }
    if (m_device.connectionState() != QStringLiteral("connected")) {
        reject(QStringLiteral("设备尚未连接，不能下发作业"));
        return;
    }
    if (!projectContext().process.physicalMachine()
        && (projectContext().process.validation() != QStringLiteral("virtual-runtime-only")
            || !m_device.simulated())) {
        reject(QStringLiteral("虚拟 CAM 只允许下发到明确标记 simulated=true 的设备"));
        return;
    }
    if (!m_assets.configured()) {
        reject(QStringLiteral("作业下发需要配置 IoT 对象存储服务"));
        return;
    }
    if (!artifactMatches(projectContext().process)) {
        reject(QStringLiteral("JobArtifact 缺少 SDK 原始摘要或大小，请重新生成")); return;
    }
    m_jobArtifact.clear();
    m_jobOwnership = {{"ownerContextId", projectContext().id},
        {"projectRevision", projectContext().project.revision()},
        {"planId", projectContext().process.planId()},
        {"artifactHash", projectContext().process.artifactHash()},
        {"jobSha256", projectContext().process.jobSha256()},
        {"jobSizeBytes", projectContext().process.jobSizeBytes()},
        {"panelLayoutId", projectContext().process.plan().value("panelLayoutId").toString()},
        {"surfaceBindingId", projectContext().process.plan().value("surfaceBinding").toMap().value("id").toString()},
        {"jobMetadata", projectContext().process.jobMetadata()},
        {"surfacePlacement", projectContext().process.plan().value("surfacePlacement")},
        {"scopeLabel", projectContext().process.plan().contains("surfaceBinding")
            ? projectContext().scene3d.surfaceName() + QStringLiteral(" · 板面雕刻 · 局部毫米坐标") : QStringLiteral("整工程加工")},
        {"deviceId", m_device.deviceId()}, {"runtimeId", m_device.runtimeId()},
        {"jobId", QString{}}};
    m_device.logJobDiagnostic("preparation_upload_started", jobDiagnosticMetadata());
    setWorkflow(Workflow::JobUpload, QStringLiteral("正在上传 maker-sdk JobArtifact"));
    m_assets.uploadFile(QStringLiteral("job"), projectContext().process.jobPath(), projectContext().process.jobMime());
}


void AppController::handleDownloadTicket(const QString &purpose, const QJsonObject &ticket)
{
    if (m_workflow != Workflow::JobTicket || purpose != QStringLiteral("job.download"))
        return;
    auto metadata = jobDiagnosticMetadata();
    metadata.insert("ticket_purpose", purpose);
    metadata.insert("ticket_valid", ticket.value("method").toString() == "GET" && !ticket.value("url").toString().isEmpty());
    m_device.logJobDiagnostic("download_ticket_received", metadata);
    if (ticket.value(QStringLiteral("method")).toString() != QStringLiteral("GET")
        || ticket.value(QStringLiteral("url")).toString().isEmpty()) {
        failWorkflow(QStringLiteral("作业下载票据无效"));
        return;
    }
    if (!jobOwnershipValid()) {
        m_device.logJobDiagnostic("download_ownership_rejected", jobDiagnosticMetadata());
        failWorkflow(QStringLiteral("上传期间工程、加工计划或设备状态已变化，请重新生成后下发"));
        return;
    }
    m_jobDownloadTicket = ticket;
    setWorkflow(Workflow::JobSynchronizing, QStringLiteral("下发前正在同步设备作业与位置快照"));
    if (!m_device.synchronizeState()) {
        m_jobDownloadTicket = {}; failWorkflow(QStringLiteral("下发前无法同步设备状态，未发送下载命令"));
    }
}


void AppController::handleJobState(const QJsonObject &state, bool activeDispatch)
{
    if (m_workflow != Workflow::JobRunning || !activeDispatch || !m_workflowOwner
        || m_jobOwnership.value("ownerContextId") != m_workflowOwner->id
        || m_jobOwnership.value("jobId").toString().isEmpty()
        || m_jobOwnership.value("jobId").toString() != state.value("job_id").toString()
        || (!state.value("device_id").toString().isEmpty()
            && m_jobOwnership.value("deviceId").toString() != state.value("device_id").toString()))
        return;
    const auto phase = state.value(QStringLiteral("phase")).toString();
    if (phase == QStringLiteral("failed") || phase == QStringLiteral("cancelled")) {
        const auto reason = state.value(QStringLiteral("reason"));
        auto message = reason.toObject().value(QStringLiteral("message")).toString();
        if (message.isEmpty())
            message = reason.toString(phase == QStringLiteral("cancelled")
                                          ? QStringLiteral("设备作业已取消")
                                          : QStringLiteral("设备作业失败"));
        failWorkflow(message);
        return;
    }
    if (phase == QStringLiteral("finished")) {
        m_jobArtifact.clear();
        finishWorkflow(QStringLiteral("设备权威状态已确认作业完成"));
        return;
    }
    if (!phase.isEmpty())
        setWorkflow(Workflow::JobRunning,
                    QStringLiteral("设备作业阶段：%1").arg(phase));
}

}
