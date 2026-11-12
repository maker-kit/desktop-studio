#pragma once

#include "app/agent/agent_session.h"
#include "app/community/asset_service.h"
#include "app/community/community_service.h"
#include "app/device/device_session.h"
#include "app/layout/layout_session.h"
#include "app/process/process_session.h"
#include "app/project/project_session.h"
#include "app/project/project_library.h"
#include "app/scene3d/scene3d_session.h"

#include <QObject>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

namespace cavo::shell {

class AppController : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(cavo::project::ProjectSession *project READ project CONSTANT)
    Q_PROPERTY(cavo::scene3d::Scene3dSession *scene3d READ scene3d CONSTANT)
    Q_PROPERTY(cavo::project::ProjectLibrary *projectLibrary READ projectLibrary CONSTANT)
    Q_PROPERTY(cavo::layout::LayoutSession *layout READ layout CONSTANT)
    Q_PROPERTY(cavo::process::ProcessSession *process READ process CONSTANT)
    Q_PROPERTY(cavo::community::CommunityService *community READ community CONSTANT)
    Q_PROPERTY(cavo::community::AssetService *assets READ assets CONSTANT)
    Q_PROPERTY(cavo::device::DeviceSession *device READ device CONSTANT)
    Q_PROPERTY(cavo::agent::AgentSession *agent READ agent CONSTANT)
    Q_PROPERTY(bool darkMode READ darkMode WRITE setDarkMode NOTIFY darkModeChanged)
    Q_PROPERTY(QString toast READ toast NOTIFY toastChanged)
    Q_PROPERTY(bool workflowBusy READ workflowBusy NOTIFY workflowChanged)
    Q_PROPERTY(QString workflowStatus READ workflowStatus NOTIFY workflowChanged)
    Q_PROPERTY(QString selectedObjectId READ selectedObjectId NOTIFY selectedObjectChanged)
    Q_PROPERTY(QString defaultProjectDirectory READ defaultProjectDirectory CONSTANT)
    Q_PROPERTY(QVariantList patterns READ patterns CONSTANT)
    Q_PROPERTY(QVariantList borderPreviews READ borderPreviews CONSTANT)

public:
    explicit AppController(QObject *parent = nullptr);

    [[nodiscard]] project::ProjectSession *project();
    scene3d::Scene3dSession *scene3d() { return &m_scene3d; }
    project::ProjectLibrary *projectLibrary() { return &m_projectLibrary; }
    [[nodiscard]] layout::LayoutSession *layout();
    [[nodiscard]] process::ProcessSession *process();
    [[nodiscard]] community::CommunityService *community();
    [[nodiscard]] community::AssetService *assets();
    [[nodiscard]] device::DeviceSession *device();
    [[nodiscard]] agent::AgentSession *agent();
    [[nodiscard]] bool darkMode() const;
    void setDarkMode(bool darkMode);
    [[nodiscard]] QString toast() const;
    [[nodiscard]] bool workflowBusy() const;
    [[nodiscard]] QString workflowStatus() const;
    [[nodiscard]] QString selectedObjectId() const;
    [[nodiscard]] QString defaultProjectDirectory() const;
    [[nodiscard]] QVariantList patterns() const;
    [[nodiscard]] QVariantList borderPreviews() const;
    Q_INVOKABLE QString localPath(const QUrl &url) const;

    Q_INVOKABLE void dismissToast();
    Q_INVOKABLE void generateCam();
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
    Q_INVOKABLE void openSelectedCommunityWork();
    Q_INVOKABLE void refreshCommunity();
    Q_INVOKABLE void openLocalExample(const QString &workId);
    Q_INVOKABLE QString preparePublishThumbnail();
    Q_INVOKABLE void publishCurrentProject(const QString &thumbnailPath);
    Q_INVOKABLE void publishThumbnailFailed();

signals:
    void projectSwitchConfirmationRequested();
    void projectSwitchCancelled();
    void projectViewRequested();
    void inlineTextEditRequested(const QString &id);
    void localExampleOpening();
    void localExamplePreviewRequested(const QVariantMap &work);
    void darkModeChanged();
    void toastChanged();
    void workflowChanged();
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
        JobTicket,
        JobRunning,
        LocalImporting,
        CommunityDownloading,
        CommunityImporting,
        PublishSaving,
        PublishChecking,
        PublishExporting,
        PublishUploadProject,
        PublishUploadThumbnail,
        PublishMcp,
        PublishVerifying
    };

    void showToast(const QString &message);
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
    void executeHostTool(const QString &requestId, const QString &tool, const QJsonObject &arguments);
    [[nodiscard]] QJsonObject selectedSceneObject() const;
    [[nodiscard]] QJsonObject sceneObject(const QString &id) const;
    bool replaceSelectedTransform(qreal scale, qreal degrees);
    void setupProjectLibrary();
    bool requestProjectSwitch(const QString &kind, const QVariantMap &arguments);
    bool executeProjectSwitch();
    void importProjectArchiveNow(const QUrl &source);
    void openLocalExampleNow(const QString &workId);
    void openSelectedCommunityWorkNow();
    void continuePublishAfterSave();

    project::ProjectSession m_project;
    scene3d::Scene3dSession m_scene3d{&m_project, this};
    project::ProjectLibrary m_projectLibrary;
    QString m_pendingProjectSwitch;
    QVariantMap m_pendingProjectArguments;
    QString m_relocatedProjectId;
    bool m_switchAfterSave = false;
    bool m_saveAfterRename = false;
    layout::LayoutSession m_layout;
    process::ProcessSession m_process;
    community::CommunityService m_community;
    community::AssetService m_assets;
    device::DeviceSession m_device;
    agent::AgentSession m_agent;
    QString m_toast;
    QString m_workflowStatus = QStringLiteral("就绪");
    QString m_pendingCaptureId;
    QString m_pendingImageId;
    QString m_pendingPhotoPath;
    QString m_pendingPhotoLabel;
    QString m_photoBackgroundPath;
    QJsonObject m_pendingPhoto;
    QString m_communityArchivePath;
    QString m_communityImportRoot;
    QString m_localImportRoot;
    QString m_preparedThumbnailPath;
    QString m_publishArchivePath;
    QString m_publishThumbnailPath;
    QString m_publishedWorkId;
    QVariantMap m_publishProjectArtifact;
    QVariantMap m_publishThumbnailArtifact;
    QVariantMap m_jobArtifact;
    Workflow m_workflow = Workflow::Idle;
    bool m_darkMode = false;
    QString m_selectedObjectId;
    QString m_pendingSelectionId;
    bool m_editCreatedText = false;
};

} // namespace cavo::shell
