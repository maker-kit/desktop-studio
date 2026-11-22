#pragma once

#include "app/shell/project_context.h"
#include <QPointer>
#include <QSet>
#include "app/community/asset_service.h"
#include "app/community/community_service.h"
#include "app/device/device_session.h"
#include "app/account/device_access.h"
#include "app/layout/layout_session.h"
#include "app/process/process_session.h"
#include "app/project/project_session.h"
#include "app/project/project_library.h"
#include "app/scene3d/scene3d_session.h"

#include <QObject>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

namespace cavo::shell {
class FurnitureProposal;

class AppController : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(cavo::project::ProjectSession *project READ project NOTIFY activeContextChanged)
    Q_PROPERTY(cavo::canvas::InkProjectSession *ink READ ink NOTIFY activeContextChanged)
    Q_PROPERTY(cavo::scene3d::Scene3dSession *scene3d READ scene3d NOTIFY activeContextChanged)
    Q_PROPERTY(cavo::project::ProjectLibrary *projectLibrary READ projectLibrary CONSTANT)
    Q_PROPERTY(cavo::layout::LayoutSession *layout READ layout NOTIFY activeContextChanged)
    Q_PROPERTY(cavo::process::ProcessSession *process READ process NOTIFY activeContextChanged)
    Q_PROPERTY(cavo::community::CommunityService *community READ community CONSTANT)
    Q_PROPERTY(cavo::community::AssetService *assets READ assets CONSTANT)
    Q_PROPERTY(cavo::device::DeviceSession *device READ device CONSTANT)
    Q_PROPERTY(cavo::account::DeviceAccess *deviceAccess READ deviceAccess CONSTANT)
    Q_PROPERTY(cavo::agent::AgentSession *agent READ agent NOTIFY activeContextChanged)
    Q_PROPERTY(cavo::agent::AgentSettings *agentSettings READ agentSettings CONSTANT)
    Q_PROPERTY(QVariantList projectTabs READ projectTabs NOTIFY projectTabsChanged)
    Q_PROPERTY(QVariantList furnitureProposals READ furnitureProposals NOTIFY furnitureProposalsChanged)
    Q_PROPERTY(cavo::scene3d::Scene3dSession *proposalScene READ proposalScene NOTIFY furnitureProposalsChanged)
    Q_PROPERTY(QVariantMap previewProposal READ previewProposal NOTIFY furnitureProposalsChanged)
    Q_PROPERTY(bool aiDraft READ aiDraft NOTIFY activeContextChanged)
    Q_PROPERTY(QString startupPrompt READ startupPrompt NOTIFY projectTabsChanged)
    Q_PROPERTY(bool projectOpening READ projectOpening NOTIFY projectTabsChanged)
    Q_PROPERTY(QString activeContextId READ activeContextId NOTIFY activeContextChanged)
    Q_PROPERTY(quint64 activationGeneration READ activationGeneration NOTIFY activeContextChanged)
    Q_PROPERTY(QVariantMap viewState READ viewState WRITE setViewState NOTIFY activeContextChanged)
    Q_PROPERTY(QVariantMap projectCloseRequest READ projectCloseRequest NOTIFY closeRequestChanged)
    Q_PROPERTY(bool darkMode READ darkMode WRITE setDarkMode NOTIFY darkModeChanged)
    Q_PROPERTY(QString themeName READ themeName WRITE setThemeName NOTIFY themeNameChanged)
    Q_PROPERTY(qreal assistantWidth READ assistantWidth WRITE setAssistantWidth NOTIFY assistantWidthChanged)
    Q_PROPERTY(QString toast READ toast NOTIFY toastChanged)
    Q_PROPERTY(bool workflowBusy READ workflowBusy NOTIFY workflowChanged)
    Q_PROPERTY(QString workflowStatus READ workflowStatus NOTIFY workflowChanged)
    Q_PROPERTY(QVariantMap jobStartConfirmation READ jobStartConfirmation NOTIFY jobExecutionChanged)
    Q_PROPERTY(QVariantList jobPreparationSteps READ jobPreparationSteps NOTIFY jobExecutionChanged)
    Q_PROPERTY(bool canRestartJobPreparation READ canRestartJobPreparation NOTIFY jobExecutionChanged)
    Q_PROPERTY(QString selectedObjectId READ selectedObjectId NOTIFY selectedObjectChanged)
    Q_PROPERTY(QString defaultProjectDirectory READ defaultProjectDirectory CONSTANT)
    Q_PROPERTY(QVariantList patterns READ patterns CONSTANT)
    Q_PROPERTY(QVariantList borderPreviews READ borderPreviews CONSTANT)

public:
    agent::AgentSettings *agentSettings() const { return agent::AgentSettings::instance(); }
    explicit AppController(QObject *parent = nullptr);

    [[nodiscard]] project::ProjectSession *project();
    canvas::InkProjectSession *ink() { return &projectContext().ink; }
    scene3d::Scene3dSession *scene3d() { return &projectContext().scene3d; }
    project::ProjectLibrary *projectLibrary() { return &m_projectLibrary; }
    [[nodiscard]] layout::LayoutSession *layout();
    [[nodiscard]] process::ProcessSession *process();
    [[nodiscard]] community::CommunityService *community();
    [[nodiscard]] community::AssetService *assets();
    [[nodiscard]] device::DeviceSession *device();
    account::DeviceAccess *deviceAccess() { return &m_deviceAccess; }
    [[nodiscard]] agent::AgentSession *agent();
    [[nodiscard]] bool darkMode() const;
    void setDarkMode(bool darkMode);
    QString themeName() const { return m_darkMode ? m_darkTheme : m_lightTheme; }
    void setThemeName(const QString &name);
    qreal assistantWidth() const { return m_assistantWidth; }
    void setAssistantWidth(qreal width);
    [[nodiscard]] QString toast() const;
    [[nodiscard]] bool workflowBusy() const;
    [[nodiscard]] QString workflowStatus() const;
    [[nodiscard]] QString selectedObjectId() const;
    [[nodiscard]] QString defaultProjectDirectory() const;
    [[nodiscard]] QVariantList patterns() const;
    [[nodiscard]] QVariantList borderPreviews() const;
    Q_INVOKABLE QString localPath(const QUrl &url) const;

    QVariantList projectTabs() const;
    QVariantList furnitureProposals() const;
    scene3d::Scene3dSession *proposalScene() const;
    QVariantMap previewProposal() const;
    bool aiDraft() const { return bool(projectContext().draftStorage); }
    QString startupPrompt() const { return projectContext().initialPrompt; }
    Q_INVOKABLE bool startFromPrompt(const QString &prompt);
    Q_INVOKABLE bool previewFurnitureProposal(const QString &id);
    Q_INVOKABLE void endFurnitureProposalPreview();
    Q_INVOKABLE bool openFurnitureProposal(const QString &id, const QString &parentDirectory = {});
    Q_INVOKABLE void discardFurnitureProposal(const QString &id);
    bool projectOpening() const { return !m_opening.isNull(); }
    QString activeContextId() const { return projectContext().id; }
    quint64 activationGeneration() const { return m_activationGeneration; }
    QVariantMap viewState() const { return projectContext().viewState; }
    void setViewState(const QVariantMap &value) { projectContext().viewState = value; }
    QVariantMap projectCloseRequest() const;
    Q_INVOKABLE bool activateProject(const QString &id);
    Q_INVOKABLE bool requestCloseProject(const QString &id);
    Q_INVOKABLE bool confirmProjectClose(const QString &choice);
    Q_INVOKABLE bool requestExit();
    Q_INVOKABLE void cancelActivation();
    Q_INVOKABLE void dismissToast();
    Q_INVOKABLE void generateCam();
    Q_INVOKABLE bool generateFurniturePreview(qreal toolDiameter, qreal stepDown);
    Q_INVOKABLE bool generatePanelPreview();
    Q_INVOKABLE void cancelFurniturePreview();
    Q_INVOKABLE bool exportFurniturePlan(const QString &destination, const QString &sourceRoot,
                                         qulonglong revision, const QString &planHash);
    Q_INVOKABLE void beginProcessEdit();
    Q_INVOKABLE bool createProject(const QString &name, const QString &parentDirectory);
    Q_INVOKABLE void openProjectArchive(const QUrl &source);
    Q_INVOKABLE bool openProjectDirectory(const QUrl &source, const QString &relocatedId = {});
    Q_INVOKABLE bool openRecentProject(const QString &id);
    Q_INVOKABLE void confirmProjectSwitch(const QString &choice);
    Q_INVOKABLE bool renameCurrentProject(const QString &title);
    Q_INVOKABLE void addRectangle();
    Q_INVOKABLE void addMountainPattern();
    Q_INVOKABLE void applyPattern(const QString &key, const QVariantMap &geometry);
    Q_INVOKABLE bool setSelectedBorder(const QVariantMap &design);
    Q_INVOKABLE bool removeSelectedBorder(const QString &id, qulonglong revision, const QString &root);
    Q_INVOKABLE void addText(const QString &content);
    Q_INVOKABLE void createText();
    Q_INVOKABLE void updateText(const QString &id, const QString &content);
    Q_INVOKABLE void setSceneObjectTransform(const QString &id, const QVariantList &transform);
    Q_INVOKABLE void importImage(const QUrl &source);
    Q_INVOKABLE void selectSceneObject(const QString &id);
    Q_INVOKABLE void moveSceneObject(const QString &id, qreal dxMm, qreal dyMm);
    Q_INVOKABLE void scaleSelectedObject(qreal factor);
    Q_INVOKABLE void rotateSelectedObject(qreal degrees);
    Q_INVOKABLE void setSelectedTransform(qreal xMm, qreal yMm, qreal scale,
                                          qreal rotationDegrees);
    Q_INVOKABLE void setSelectedProcess(qreal powerPercent, qreal feedMmMin,
                                        int repeat, qreal lineIntervalMm);
    Q_INVOKABLE void setSelectedProcessMode(const QString &mode);
    Q_INVOKABLE void deleteSelectedObject();
    Q_INVOKABLE void capturePhoto();
    Q_INVOKABLE void startJob();
    Q_INVOKABLE void prepareJob();
    Q_INVOKABLE bool requestJobStartConfirmation();
    Q_INVOKABLE bool confirmJobStart(const QString &jobId);
    Q_INVOKABLE void cancelJobStartConfirmation();
    Q_INVOKABLE void cancelJobPreparation();
    bool canRestartJobPreparation() const;
    Q_INVOKABLE bool restartJobPreparation();
    QVariantMap jobStartConfirmation() const;
    QVariantList jobPreparationSteps() const;
    Q_INVOKABLE void openSelectedCommunityWork(const QString &parentDirectory = QString(),
                                              const QString &modelImportMode = QStringLiteral("strict"));
    Q_INVOKABLE void refreshCommunity();
    Q_INVOKABLE void openLocalExample(const QString &workId);
    Q_INVOKABLE QString preparePublishThumbnail();
    Q_INVOKABLE void publishCurrentProject(const QString &thumbnailPath);
    Q_INVOKABLE void publishThumbnailFailed();
    Q_INVOKABLE void showToast(const QString &message);

signals:
    void activeContextChanging();
    void activeContextChanged();
    void projectTabsChanged();
    void furnitureProposalsChanged();
    void closeRequestChanged();
    void projectCloseRequested();
    void projectCloseCompleted();
    void exitApproved();
    void coverCaptureRequested(cavo::project::ProjectSession *owner, quint64 captureId,
                               const QVariantList &objects, const QString &outputPath);
    void projectSwitchConfirmationRequested();
    void projectSwitchCancelled();
    void projectViewRequested();
    void projectCreationFailed(const QString &message);
    void inlineTextEditRequested(const QString &id);
    void localExampleOpening();
    void localExamplePreviewRequested(const QVariantMap &work);
    void darkModeChanged();
    void themeNameChanged();
    void assistantWidthChanged();
    void toastChanged();
    void workflowChanged();
    void jobExecutionChanged();
    void jobStartConfirmationRequested();
    void selectedObjectChanged();

private:
    void configureCommunity();
    enum class Workflow {
        Idle,
        CameraTicket,
        CameraWaiting,
        CameraCompleting,
        CameraDownloading,
        JobUpload,
        JobGenerating,
        JobSynchronizing,
        JobTicket,
        JobRunning,
        LocalImporting,
        CommunityDownloading,
        CommunityImporting,
        CommunityModelCreating,
        CommunityModelImporting,
        CommunityModelSaving,
        PublishThumbnail,
        PublishSaving,
        PublishChecking,
        PublishExporting,
        PublishUploadProject,
        PublishUploadThumbnail,
        PublishMcp,
        PublishVerifying
    };

    bool artworkEditable() const;
    void setWorkflow(Workflow workflow, const QString &status);
    void failWorkflow(const QString &message);
    void finishWorkflow(const QString &message);
    void handleCameraState(const QJsonObject &state);
    void handleUploadTicket(const QString &purpose, const QJsonObject &ticket);
    void handleDownloadTicket(const QString &purpose, const QJsonObject &ticket);
    void handleArtifactUploaded(const QString &purpose, const QVariantMap &artifact);
    void handleArtifactDownloaded(const QString &path, const QVariantMap &artifact);
    void handleJobState(const QJsonObject &state, bool activeDispatch);
    void verifyPublishedWork();
    void clearWorkflowFiles();
    void executeHostTool(ProjectContext *source, const QString &requestId, const QString &tool, const QJsonObject &arguments);
    QJsonObject agentContext(ProjectContext *source) const;
    static QJsonObject agentSceneOverview(QJsonObject snapshot);
    bool executeDomainTool(ProjectContext *source, const QString &requestId, const QString &tool, const QJsonObject &arguments);
    void generateAgentPointPreview(ProjectContext *source, const QString &requestId, const QJsonObject &arguments);
    bool executeAgentInkTool(ProjectContext *source, const QString &requestId, const QString &tool, const QJsonObject &arguments);
    void startFurnitureProposal(ProjectContext *source, const QString &requestId, const QJsonObject &arguments);
    FurnitureProposal *findFurnitureProposal(const QString &id) const;
    [[nodiscard]] QJsonObject selectedSceneObject() const;
    [[nodiscard]] QJsonObject sceneObject(const QString &id) const;
    bool replaceSelectedTransform(qreal scale, qreal degrees);
    void setupProjectLibrary();
    void setupJobExecution();
    void continueJobPreparation();
    bool jobOwnershipValid(bool includeRuntime = true) const;
    QString supportedPanelLayoutId(const ProjectContext &context) const;
    bool executableJobScopeValid(const ProjectContext &context) const;
    QJsonObject jobDiagnosticMetadata() const;
    bool requestProjectSwitch(const QString &kind, const QVariantMap &arguments);
    bool executeProjectSwitch();
    void importProjectArchiveNow(const QUrl &source);
    void openLocalExampleNow(const QString &workId);
    void openSelectedCommunityWorkNow(const QVariantMap &artifact, const QString &parentDirectory);
    void continueCommunityModelImport();
    void continuePublishAfterSave();

    ProjectContext &projectContext() const { return *m_current; }
    ProjectContext *makeContext();
    void bindContext(ProjectContext *context);
    void bindAgent(ProjectContext *context);
    void adoptProposalConversation(ProjectContext *target, FurnitureProposal *proposal);
    void bindProjectWorkflows(ProjectContext *context);
    bool switchAllowed(ProjectContext *target = nullptr);
    bool activateContext(ProjectContext *context);
    void contextOpened(ProjectContext *context);
    void discardOpening(ProjectContext *context);
    void finishClose(ProjectContext *context);
    void nextExitConfirmation();
    ProjectContext *m_current = nullptr;
    QPointer<ProjectContext> m_opening;
    QPointer<ProjectContext> m_workflowOwner;
    QList<ProjectContext *> m_contexts;
    QSet<QString> m_agentSceneOverviews;
    QHash<QString, QPointer<agent::AgentSession>> m_agentOperationOwners;
    QList<FurnitureProposal *> m_furnitureProposals;
    QString m_openingProposalId;
    QString m_sdkLibraryPath;
    quint64 m_activationGeneration = 0;
    bool m_activationCancelled = false;
    QString m_deferredActivation;
    QPointer<ProjectContext> m_closeTarget;
    quint64 m_closeGeneration = 0, m_closeRevision = 0;
    bool m_closeAfterSave = false, m_exiting = false;
    QList<ProjectContext *> m_exitQueue;
    project::ProjectLibrary m_projectLibrary;
    QString m_pendingProjectSwitch;
    QVariantMap m_pendingProjectArguments;
    community::CommunityService m_community;
    community::AssetService m_assets;
    device::DeviceSession m_device;
    account::DeviceAccess m_deviceAccess;
    QString m_toast;
    QString m_workflowStatus = QStringLiteral("就绪");
    QString m_pendingCaptureId;
    QString m_pendingImageId;
    QString m_pendingPhotoPath;
    QString m_pendingPhotoLabel;
    QJsonObject m_pendingPhoto;
    QString m_communityArchivePath;
    QString m_communityImportRoot;
    QVariantMap m_communityImportArtifact;
    bool m_communityModelCreated = false;
    QString m_communityModelImportMode = QStringLiteral("strict");
    QString m_localImportRoot;
    QString m_preparedThumbnailPath;
    QString m_publishArchivePath;
    QString m_publishThumbnailPath;
    QString m_publishedWorkId;
    QVariantMap m_publishProjectArtifact;
    QVariantMap m_publishThumbnailArtifact;
    QVariantMap m_jobArtifact;
    QVariantMap m_jobOwnership;
    QJsonObject m_jobDownloadTicket;
    Workflow m_workflow = Workflow::Idle;
    int m_jobPreparationIndex = 0;
    bool m_darkMode = false;
    QString m_lightTheme = QStringLiteral("tiffany");
    QString m_darkTheme = QStringLiteral("tiffany");
    qreal m_assistantWidth = 320;
};

} // namespace cavo::shell
