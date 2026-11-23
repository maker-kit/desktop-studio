#include "app/shell/app_controller.h"
#include "app/shell/furniture_proposal.h"
#include <utility>
#include <QFileInfo>

namespace cavo::shell {

void AppController::continuePublishAfterSave()
{
    if (m_workflow != Workflow::PublishSaving) return;
    if (!m_workflowOwner || m_workflowOwner->project.dirty()) {
        failWorkflow(QStringLiteral("工程在保存后已变化，请重新保存再发布"));
        return;
    }
    setWorkflow(Workflow::PublishChecking, QStringLiteral("正在检查 AI 工作区一致性"));
    if (!m_workflowOwner->project.checkWorkspace())
        failWorkflow(QStringLiteral("无法检查 maker-sdk 工作区"));
}

void AppController::setupProjectLibrary()
{
    connect(&m_projectLibrary, &project::ProjectLibrary::failed, this, &AppController::showToast);
    const auto invalidatePlans = [this] {
        for (auto *ctx : m_contexts) ctx->process.invalidate(QStringLiteral("设备连接、能力或标定已变化"));
    };
    const auto preserveVirtualPreparation = [this] {
        return m_workflowOwner && m_workflowOwner == m_current && !m_workflowOwner->process.physicalMachine()
            && m_device.simulated() && (m_workflow == Workflow::JobSynchronizing
                || (m_workflow == Workflow::JobRunning && m_device.preparationNotStarted()));
    };
    connect(&m_device, &device::DeviceSession::stateChanged, this,
            [this, invalidatePlans, preserveVirtualPreparation, connection = m_device.connectionState(),
             camera = m_device.cameraAvailable(), simulated = m_device.simulated(), deviceId = m_device.deviceId()]() mutable {
        auto nextConnection = m_device.connectionState();
        // A one-shot snapshot refresh is not a transport disconnect.
        if (nextConnection == "recovering" && (m_workflow == Workflow::JobSynchronizing || preserveVirtualPreparation()))
            nextConnection = "connected";
        if (connection == nextConnection && camera == m_device.cameraAvailable()
            && simulated == m_device.simulated() && deviceId == m_device.deviceId()) return;
        connection = nextConnection; camera = m_device.cameraAvailable(); simulated = m_device.simulated(); deviceId = m_device.deviceId();
        invalidatePlans();
    });
    auto contextChanged = [invalidatePlans, preserveVirtualPreparation, previous = QJsonObject{}](const QJsonObject &state) mutable {
        auto next = previous;
        for (const auto *key : {"device_id", "runtime_id", "capability_revision", "workspace_id",
                                "calibration_id", "calibration_revision", "calibration"})
            if (state.contains(key)) next.insert(key, state.value(key));
        if (next == previous) return;
        auto oldInputs = previous, newInputs = next;
        oldInputs.remove("runtime_id"); newInputs.remove("runtime_id");
        const bool runtimeOnly = oldInputs == newInputs;
        previous = next;
        // Keep the frozen virtual artifact for the explicit abandon/reprepare gate.
        if (runtimeOnly && preserveVirtualPreparation()) return;
        invalidatePlans();
    };
    connect(&m_device, &device::DeviceSession::cameraStateReceived, this, contextChanged);
    connect(&m_device, &device::DeviceSession::jobStateReceived, this,
            [contextChanged](const QJsonObject &state, bool) mutable { contextChanged(state); });
}

bool AppController::renameCurrentProject(const QString &title)
{
    if (aiDraft() || proposalScene()) return false;
    if (workflowBusy() || projectContext().project.busy() || !projectContext().project.canRename()) return false;
    projectContext().saveAfterRename = projectContext().project.renameProject(title);
    return projectContext().saveAfterRename;
}

bool AppController::requestProjectSwitch(const QString &kind, const QVariantMap &arguments)
{
    if (m_closeTarget) return false;
    if (kind == QStringLiteral("open")) {
        const auto root = QFileInfo(arguments.value("path").toString()).canonicalFilePath();
        for (auto *ctx : m_contexts)
            if (!root.isEmpty() && root == ctx->project.projectRoot()) return activateProject(ctx->id);
    }
    if (!switchAllowed()) { emit projectSwitchCancelled(); return false; }
    m_pendingProjectSwitch = kind;
    m_pendingProjectArguments = arguments;
    m_activationCancelled = false;
    emit activeContextChanging();
    if (m_activationCancelled) { m_pendingProjectSwitch.clear(); emit projectSwitchCancelled(); return false; }
    if (projectContext().project.busy()) return true;
    return executeProjectSwitch();
}

void AppController::confirmProjectSwitch(const QString &choice)
{
    if (choice == QStringLiteral("cancel")) { m_pendingProjectSwitch.clear(); emit projectSwitchCancelled(); }
}

bool AppController::executeProjectSwitch()
{
    if (m_pendingProjectSwitch.isEmpty() || projectContext().project.busy() || workflowBusy() || m_opening) return false;
    const auto kind = std::exchange(m_pendingProjectSwitch, {});
    const auto arguments = std::exchange(m_pendingProjectArguments, {});
    if (kind == "proposal") {
        auto *proposal = findFurnitureProposal(arguments.value("proposalId").toString());
        if (!proposal || !proposal->sourceSettled() || proposal->sourceId != activeContextId() || proposal->state() != "opening") {
            if (proposal) proposal->openFailed();
            emit projectSwitchCancelled();
            return false;
        }
        m_openingProposalId = proposal->id;
    }
    auto *candidate = makeContext();
    m_opening = candidate;
    emit projectTabsChanged();
    bool accepted = true;
    if (kind == QStringLiteral("create"))
        accepted = candidate->project.createNewProject(arguments.value("parent").toString(), arguments.value("name").toString());
    else if (kind == QStringLiteral("open") || kind == "proposal") {
        candidate->relocatedId = arguments.value("relocatedId").toString();
        accepted = candidate->project.openProject(arguments.value("path").toString());
    } else if (kind == QStringLiteral("import")) importProjectArchiveNow(arguments.value("url").toUrl());
    else if (kind == QStringLiteral("example")) openLocalExampleNow(arguments.value("id").toString());
    else if (kind == QStringLiteral("community")) {
        m_communityModelImportMode = arguments.value("modelImportMode", QStringLiteral("strict")).toString();
        openSelectedCommunityWorkNow(arguments.value("artifact").toMap(), arguments.value("parent").toString());
    }
    if (!accepted || (!candidate->project.busy() && !workflowBusy())) {
        discardOpening(candidate);
        emit projectSwitchCancelled();
        return false;
    }
    return true;
}

bool AppController::createProject(const QString &name, const QString &parentDirectory)
{
    return requestProjectSwitch(QStringLiteral("create"), {{"name", name}, {"parent", parentDirectory}});
}

bool AppController::openProjectDirectory(const QUrl &source, const QString &relocatedId)
{
    if (!source.isLocalFile())
        return false;
    return requestProjectSwitch(QStringLiteral("open"), {{"path", source.toLocalFile()}, {"relocatedId", relocatedId}});
}

bool AppController::openRecentProject(const QString &id)
{
    const auto record = m_projectLibrary.record(id);
    if (record.isEmpty())
        return false;
    return openProjectDirectory(QUrl::fromLocalFile(record.value("root").toString()));
}

void AppController::openProjectArchive(const QUrl &source)
{
    requestProjectSwitch(QStringLiteral("import"), {{"url", source}});
}

void AppController::openLocalExample(const QString &workId)
{
    const auto work = m_community.localExample(workId);
    if (work.value("support").toString() != QStringLiteral("editable")) {
        openLocalExampleNow(workId);
        return;
    }
    requestProjectSwitch(QStringLiteral("example"), {{"id", workId}});
}

void AppController::openSelectedCommunityWork(const QString &parentDirectory, const QString &modelImportMode)
{
    if (modelImportMode != "strict" && (modelImportMode != "geometryOnly"
        || !project()->scene3dCapabilities().value("gltfImportModes").toStringList().contains(modelImportMode))) {
        showToast(QStringLiteral("当前 SDK 不支持所选模型导入模式"));
        return;
    }
    const auto artifact = m_community.workDetailImportArtifact();
    if (artifact.isEmpty()) {
        showToast(QStringLiteral("所选社区作品没有可用的工程归档或模型"));
        return;
    }
    requestProjectSwitch(QStringLiteral("community"), {{"parent", parentDirectory}, {"artifact", artifact},
        {"modelImportMode", modelImportMode}});
}

} // namespace cavo::shell
