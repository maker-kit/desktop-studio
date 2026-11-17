#include "app/shell/app_controller.h"
#include <QFileInfo>
#include <QTimer>

namespace cavo::shell {
void AppController::setupJobExecution()
{
    const auto changed = [this] {
        if (m_workflow == Workflow::JobGenerating) m_jobPreparationIndex = 0;
        else if (m_workflow == Workflow::JobUpload || m_workflow == Workflow::JobTicket) m_jobPreparationIndex = 1;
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
    connect(&m_assets, &community::AssetService::progressChanged, this, changed);
    connect(&m_device, &device::DeviceSession::startConfirmationRequested, this, [this](const QString &) {
        if (!jobStartConfirmation().isEmpty()) emit jobStartConfirmationRequested();
        else { m_device.cancelStartConfirmation(); showToast(QStringLiteral("工程、加工计划或设备状态已变化，未启动作业")); }
    });
}

bool AppController::jobOwnershipValid() const
{
    return m_workflowOwner && m_workflowOwner == m_current
        && m_jobOwnership.value("ownerContextId") == m_workflowOwner->id
        && m_jobOwnership.value("projectRevision").toULongLong() == m_workflowOwner->project.revision()
        && m_jobOwnership.value("planId").toString() == m_workflowOwner->process.planId()
        && m_jobOwnership.value("artifactHash").toString() == m_workflowOwner->process.artifactHash()
        && m_jobOwnership.value("jobSha256").toString() == m_workflowOwner->process.jobSha256()
        && m_jobOwnership.value("jobSizeBytes").toLongLong() == m_workflowOwner->process.jobSizeBytes()
        && m_jobOwnership.value("runtimeId").toString() == m_device.runtimeId()
        && m_jobOwnership.value("deviceId").toString() == m_device.deviceId()
        && m_workflowOwner->process.canStart() && m_device.connectionState() == "connected"
        && (m_workflowOwner->process.physicalMachine() || m_device.simulated());
}

QVariantMap AppController::jobStartConfirmation() const
{
    if (m_workflow != Workflow::JobRunning || !jobOwnershipValid() || !m_device.startReady()
        || (m_device.dispatchStage() != "awaiting_start_confirmation" && m_device.dispatchStage() != "ready_to_start")) return {};
    return {{"jobId", m_jobOwnership.value("jobId")}, {"deviceId", m_device.deviceId()},
        {"projectTitle", m_workflowOwner->project.title()}, {"simulated", m_device.simulated()},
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
    if (workflowBusy() || projectContext().project.busy() || m_device.connectionState() != "connected" || !m_assets.configured()) {
        showToast(QStringLiteral("请先连接设备、配置对象存储并等待当前操作完成")); return;
    }
    if (projectContext().process.canStart()) { startJob(); return; }
    m_jobOwnership = {{"ownerContextId", projectContext().id}, {"projectRevision", projectContext().project.revision()}};
    generateCam();
    if (projectContext().process.state() == "generating") setWorkflow(Workflow::JobGenerating, QStringLiteral("正在生成真实 G-code"));
    else { m_jobOwnership.clear(); showToast(projectContext().process.statusLabel()); }
}

void AppController::continueJobPreparation()
{
    if (m_workflow != Workflow::JobGenerating || !m_workflowOwner || m_workflowOwner->project.busy()) return;
    if (m_jobOwnership.value("ownerContextId") != m_workflowOwner->id
        || m_jobOwnership.value("projectRevision").toULongLong() != m_workflowOwner->project.revision()) {
        failWorkflow(QStringLiteral("生成期间工程已变化，请重新准备加工")); return;
    }
    if (m_workflowOwner->process.state() == "ready") {
        if (m_device.connectionState() != "connected" || !m_assets.configured()) failWorkflow(QStringLiteral("生成期间连接状态已变化，请重新准备加工"));
        else startJob();
    }
    else if (m_workflowOwner->process.state() != "generating") failWorkflow(m_workflowOwner->process.statusLabel());
}

void AppController::cancelJobPreparation()
{
    if (m_workflow == Workflow::JobGenerating) {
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
        if (i == 2 && state == "current" && m_device.jobPhase() == "downloading" && m_device.jobProgress() >= 0)
            detail = QString::number(m_device.jobProgress()) + "%";
        if (state == "current" && m_device.dispatchStage() == "terminal_unknown") state = "unknown";
        else if (state == "current" && m_device.dispatchStage() == "failed") state = "failed";
        else if (state == "current" && m_device.dispatchStage() == "cancelled") state = "cancelled";
        steps.append(QVariantMap{{"label", labels[i]}, {"state", state}, {"detail", detail}});
    }
    return steps;
}

void AppController::startJob()
{
    const auto reject = [this](const QString &message) {
        if (m_workflow == Workflow::JobGenerating) failWorkflow(message);
        else showToast(message);
    };
    if (!projectContext().scene3d.nodes().isEmpty()) {
        reject(QStringLiteral("三维部件与表面尚未开放设备加工"));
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
    if (projectContext().process.jobSha256().size() != 64 || projectContext().process.jobSizeBytes() <= 0) {
        reject(QStringLiteral("JobArtifact 缺少 SDK 原始摘要或大小，请重新生成")); return;
    }
    m_jobArtifact.clear();
    m_jobOwnership = {{"ownerContextId", projectContext().id},
        {"projectRevision", projectContext().project.revision()},
        {"planId", projectContext().process.planId()},
        {"artifactHash", projectContext().process.artifactHash()},
        {"jobSha256", projectContext().process.jobSha256()},
        {"jobSizeBytes", projectContext().process.jobSizeBytes()},
        {"deviceId", m_device.deviceId()}, {"runtimeId", m_device.runtimeId()},
        {"jobId", QString{}}};
    setWorkflow(Workflow::JobUpload, QStringLiteral("正在上传 maker-sdk JobArtifact"));
    m_assets.uploadFile(QStringLiteral("job"), projectContext().process.jobPath(), projectContext().process.jobMime());
}


void AppController::handleDownloadTicket(const QString &purpose, const QJsonObject &ticket)
{
    if (m_workflow != Workflow::JobTicket || purpose != QStringLiteral("job.download"))
        return;
    if (ticket.value(QStringLiteral("method")).toString() != QStringLiteral("GET")
        || ticket.value(QStringLiteral("url")).toString().isEmpty()) {
        failWorkflow(QStringLiteral("作业下载票据无效"));
        return;
    }
    if (!jobOwnershipValid()) {
        failWorkflow(QStringLiteral("上传期间工程、加工计划或设备状态已变化，请重新生成后下发"));
        return;
    }
    setWorkflow(Workflow::JobRunning, QStringLiteral("设备正在下载、装载并回零，启动前需要确认"));
    m_device.startJob({{QStringLiteral("file_url"), ticket.value(QStringLiteral("url"))}});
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
