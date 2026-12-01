#pragma once

#include "app/project/maker_sdk_port.h"
#include "app/project/geometry_asset.h"

#include <QObject>
#include <QHash>
#include <QJsonArray>
#include <QThread>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

namespace cavo::project {

class MakerSdkWorker;

class ProjectSession final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool sdkAvailable READ sdkAvailable NOTIFY sdkAvailableChanged)
    Q_PROPERTY(QString providerName READ providerName NOTIFY sdkAvailableChanged)
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(bool canRename READ canRename NOTIFY titleChanged)
    Q_PROPERTY(QStringList supportedBorderStyles READ supportedBorderStyles NOTIFY capabilitiesChanged)
    Q_PROPERTY(QString projectRoot READ projectRoot NOTIFY projectRootChanged)
    Q_PROPERTY(qulonglong revision READ revision NOTIFY revisionChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY dirtyChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)
    Q_PROPERTY(QString workspaceState READ workspaceState NOTIFY workspaceStateChanged)
    Q_PROPERTY(QVariantList sceneObjects READ sceneObjects NOTIFY sceneChanged)
    Q_PROPERTY(QVariantMap sceneCanvas READ sceneCanvas NOTIFY sceneChanged)
    Q_PROPERTY(QVariantMap scene3dCapabilities READ scene3dCapabilities NOTIFY capabilitiesChanged)
    Q_PROPERTY(QStringList furnitureDiagnostics READ furnitureDiagnostics NOTIFY furnitureDiagnosticsChanged)
    Q_PROPERTY(QVariantList gltfImportWarnings READ gltfImportWarnings NOTIFY gltfImportWarningsChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString imageTraceState READ imageTraceState NOTIFY imageTraceChanged)
    Q_PROPERTY(QString imageTraceStatus READ imageTraceStatus NOTIFY imageTraceChanged)
    Q_PROPERTY(QVariantMap imageTracePreview READ imageTracePreview NOTIFY imageTraceChanged)

public:
    explicit ProjectSession(std::unique_ptr<MakerSdkPort> port, QObject *parent = nullptr);
    ~ProjectSession() override;

    [[nodiscard]] bool sdkAvailable() const;
    [[nodiscard]] QString providerName() const;
    [[nodiscard]] QString title() const;
    bool canRename() const { return m_titleSupported; }
    QStringList supportedBorderStyles() const { return m_supportedBorderStyles; }
    [[nodiscard]] QString projectRoot() const;
    [[nodiscard]] qulonglong revision() const;
    [[nodiscard]] bool dirty() const;
    [[nodiscard]] bool canUndo() const;
    [[nodiscard]] bool canRedo() const;
    [[nodiscard]] QString statusMessage() const;
    [[nodiscard]] QString workspaceState() const;
    [[nodiscard]] QVariantList sceneObjects() const;
    [[nodiscard]] QVariantMap sceneCanvas() const;
    QVariantMap scene3dCapabilities() const { return m_scene3dCapabilities.toVariantMap(); }
    QJsonObject currentFurnitureRequest() const;
    QJsonObject furnitureDiscoverySchema() const {
        return m_scene3dCapabilities.value("parametricFurniture").toObject().value("requestDiscoverySchema").toObject();
    }
    QJsonObject furnitureRequestSchema() const {
        return m_scene3dCapabilities.value("parametricFurniture").toObject().value("requestSchema").toObject();
    }
    QStringList furnitureDiagnostics() const { return m_furnitureDiagnostics; }
    QVariantList gltfImportWarnings() const { return m_gltfImportWarnings.toVariantList(); }
    QJsonObject space3d() const { return m_scene.value("space3d").toObject(); }
    QJsonArray sceneLayers() const { return m_scene.value("layers").toArray(); }
    quint64 sceneRevision() const { return m_sceneRevision; }
    [[nodiscard]] bool busy() const;

    Q_INVOKABLE bool createProject(const QString &directory);
    Q_INVOKABLE bool openProject(const QString &directory);
    bool createNewProject(const QString &parentDirectory, const QString &name);
    Q_INVOKABLE bool applyCommand(const QString &kind, const QJsonObject &arguments = {});
    bool addObject(const QJsonObject &object, const QJsonObject &surface = {});
    bool deleteObject(const QString &id);
    Q_INVOKABLE bool generateCam(const QJsonObject &context);
    Q_INVOKABLE bool saveProject();
    Q_INVOKABLE bool renameProject(const QString &title);
    Q_INVOKABLE bool validProjectTitle(const QString &title) const;
    Q_INVOKABLE void completeCoverCapture(quint64 captureId, bool success);
    QString savedHeadToken() const { return m_savedHeadToken; }
    bool coverPending() const { return m_coverCaptureId != 0; }
    Q_INVOKABLE bool checkWorkspace();
    Q_INVOKABLE bool checkoutWorkspace();
    Q_INVOKABLE bool refreshWorkspace();
    Q_INVOKABLE bool exportArchive(const QString &destination);
    Q_INVOKABLE bool importArchive(const QString &archive, const QString &root);
    Q_INVOKABLE bool addText(const QString &content, const QString &fontPath,
                             const QString &postscriptName, const QJsonObject &surface = {});
    Q_INVOKABLE bool importImage(const QString &path, const QString &mimeType,
                                 double widthMm, double heightMm, const QJsonObject &surface = {});
    Q_INVOKABLE bool importGltf(const QString &path, const QString &mode = QStringLiteral("strict"));
    QString imageTraceState() const { return m_traceState; }
    QString imageTraceStatus() const { return m_traceStatus; }
    QVariantMap imageTracePreview() const;
    Q_INVOKABLE bool traceImage(const QString &id, int threshold = 128, int filterSpeckle = 4);
    Q_INVOKABLE void cancelImageTrace();
    Q_INVOKABLE bool commitImageTrace();
    Q_INVOKABLE bool setObjectOutput(const QString &id, bool output);
    bool generateFurniture(quint64 sourceRevision, const QJsonObject &params);
    bool generateFurnitureDesign(quint64 sourceRevision, const QJsonObject &design);
    quint64 requestMesh(const QString &hash);
    quint64 requestPoints(const QString &hash);
    quint64 requestPointPreview(const QJsonObject &context);
    void cancelPointPreview();
    quint64 sampleMeshPoints(const QJsonObject &request);
    void cancelMeshSampling();
    quint64 storeInkDrawing(quint64 revision, const QJsonObject &request, const QByteArray &source, const QByteArray &png);
    quint64 requestInkSource(const QString &id);
    bool replaceObject(const QJsonObject &object);
    bool updateText(const QJsonObject &object, const QString &content);
    quint64 previewText(quint64 sourceRevision, const QJsonObject &object, const QString &content);
    bool commitTextPreview(quint64 sourceRevision, const QString &id, const QJsonObject &text);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    bool applyHostEdits(const QString &hostRequestId, quint64 expectedRevision,
                        const QJsonArray &edits);
    bool snapshotHostProject(const QString &hostRequestId);
    bool checkHostWorkspace(const QString &hostRequestId);
    bool checkoutHostWorkspace(const QString &hostRequestId, quint64 expectedRevision);
    bool refreshHostWorkspace(const QString &hostRequestId, quint64 expectedRevision,
                              const QString &workspaceBaseToken);

signals:
    void imageTraceChanged();
    void imageTraceRequested(quint64 requestId, quint64 revision, const QJsonObject &request);
    void imageTraceCancelRequested();
    void coverCaptureRequested(quint64 captureId, const QVariantList &objects, const QString &outputPath);
    void coverRequested(quint64 captureId, const QString &root, const QJsonObject &request, const QString &pngPath);
    void coverReady(const QString &root, const QString &path, const QString &sourceHeadToken);
    void coverFailed(const QString &message);
    void coverFinished();
    void textPreviewRequested(quint64 requestId, const QJsonObject &request);
    void textPreviewFinished(quint64 requestId, bool ok, const QString &message,
                             const QJsonObject &payload);
    void sdkAvailableChanged();
    void capabilitiesChanged();
    void furnitureDiagnosticsChanged();
    void gltfImportWarningsChanged();
    void busyChanged();
    void objectAdded(const QString &id);
    void titleChanged();
    void projectRootChanged();
    void revisionChanged();
    void dirtyChanged();
    void historyChanged();
    void statusMessageChanged();
    void workspaceStateChanged();
    void sceneChanged();
    void sceneSnapshotChanged();
    void meshReady(quint64 requestId, quint64 revision, const QString &hash,
                   cavo::project::MeshAssetPtr mesh, const QString &message);
    void pointsReady(quint64 requestId, quint64 revision, const QString &hash,
                     cavo::project::PointAssetPtr points, const QString &message);
    void pointPreviewReady(quint64 requestId, cavo::project::EngravePreviewPtr preview, const QString &message);
    void pointPreviewRequested(quint64 requestId, quint64 revision, const QJsonObject &context);
    void meshSamplingRequested(quint64 requestId, quint64 revision, const QJsonObject &context);
    void meshSamplingFinished(quint64 requestId, bool ok, const QString &message, const QJsonObject &payload);
    void inkStoreRequested(quint64 requestId, quint64 revision, const QJsonObject &request, const QByteArray &source, const QByteArray &png);
    void inkStored(quint64 requestId, bool ok, const QString &message, const QJsonObject &payload);
    void inkSourceRequested(quint64 requestId, quint64 revision, const QString &id);
    void inkSourceReady(quint64 requestId, quint64 revision, const QString &id, const QByteArray &source,
                         const QJsonObject &payload, const QString &message);
    void projectChanged(qulonglong revision);
    void processingChanged();
    void projectOpened();
    void commandFailed(const QString &code, const QString &message);
    void projectCreationFailed(const QString &message);
    void camGenerationFailed(const QString &message);
    void camGenerated(const QString &planId, const QString &artifactHash,
                      bool physicalMachine, const QString &validation,
                      const QString &jobPath, const QString &jobMime,
                      qint64 jobSizeBytes, const QJsonObject &preview, const QJsonObject &plan,
                      const QString &jobSha256, const QJsonObject &jobMetadata);
    void archiveReady(const QString &path, const QString &sha256, qint64 sizeBytes,
                      int formatVersion);
    void projectSaved();
    void workspaceChecked(const QString &state, const QJsonObject &payload);
    void projectImported(const QString &root);
    void hostOperationFinished(const QString &hostRequestId, bool ok,
                               const QString &code, const QString &message,
                               const QJsonObject &payload);
    void createRequested(quint64 requestId, const QString &directory);
    void openRequested(quint64 requestId, const QString &directory);
    void createNewRequested(quint64 requestId, const QString &parentDirectory, const QString &name);
    void applyRequested(quint64 requestId, quint64 expectedRevision, const QJsonObject &request);
    void snapshotRequested(quint64 requestId);
    void checkRequested(quint64 requestId);
    void refreshRequested(quint64 requestId, quint64 expectedRevision,
                          const QString &workspaceBaseToken);
    void saveRequested(quint64 requestId, quint64 expectedRevision);
    void checkoutRequested(quint64 requestId, quint64 expectedRevision);
    void textRequested(quint64 requestId, quint64 expectedRevision, const QString &content,
                       const QString &fontPath, const QString &postscriptName, const QJsonObject &surface);
    void textUpdateRequested(quint64 requestId, quint64 expectedRevision, const QJsonObject &object,
                             const QString &content);
    void imageRequested(quint64 requestId, quint64 expectedRevision, const QString &path,
                        const QString &mimeType, double widthMm, double heightMm, const QJsonObject &surface);
    void gltfRequested(quint64 requestId, quint64 revision, const QString &path, const QString &mode);
    void furnitureRequested(quint64 requestId, quint64 revision, const QJsonObject &params);
    void meshRequested(quint64 requestId, quint64 revision, const QString &hash);
    void pointsRequested(quint64 requestId, quint64 revision, const QString &hash);
    void camRequested(quint64 requestId, quint64 revision, const QJsonObject &context);
    void camCancelRequested();
    void exportRequested(quint64 requestId, const QString &destination);
    void importRequested(quint64 requestId, const QString &archive, const QString &root);

private:
    bool generateFurnitureRequest(quint64 sourceRevision, const QJsonObject &request);
    void setStatusMessage(const QString &message);
    void requestSceneRefresh();
    void acceptMetadata(const QJsonObject &payload);
    void acceptCapabilities(const QJsonObject &payload);
    void cancelCover();
    QVariantList sceneObjectsFor(const QJsonObject &scene) const;
    quint64 beginOperation(const QString &kind, const QString &hostRequestId = {});
    void handleOperation(quint64 requestId, const QString &operation, bool ok,
                         const QString &code, const QString &message, const QJsonObject &payload);
    void finishImageTrace(quint64 requestId, bool ok, const QString &message, const QJsonObject &payload);
    void invalidateImageTrace();
    bool imageTraceCurrent() const;

    QThread m_workerThread;
    MakerSdkWorker *m_worker = nullptr;
    QHash<quint64, QString> m_pendingKinds;
    QHash<quint64, QString> m_hostRequests;
    QString m_title = QStringLiteral("未打开工程");
    QString m_projectRoot;
    QStringList m_supportedBorderStyles;
    QStringList m_furnitureDiagnostics;
    QJsonArray m_gltfImportWarnings;
    QString m_savedHeadToken, m_coverRoot, m_coverToken;
    quint64 m_coverCaptureId = 0, m_coverRevision = 0;
    QHash<quint64, QString> m_coverOutputs;
    QString m_statusMessage = QStringLiteral("等待 maker-sdk 运行库");
    QString m_workspaceState = QStringLiteral("unavailable");
    QString m_workspaceBaseToken;
    QJsonObject m_scene;
    QJsonObject m_scene3dCapabilities;
    struct AssetRequest { QString root; quint64 revision = 0; QString hash; };
    QHash<quint64, AssetRequest> m_assetRequests;
    QHash<quint64, AssetRequest> m_previewRequests;
    quint64 m_sceneRevision = 0;
    std::uint64_t m_revision = 0;
    int m_undoDepth = 0;
    int m_redoDepth = 0;
    bool m_dirty = false;
    bool m_sdkAvailable = false;
    bool m_titleSupported = false;
    QString m_providerName;
    quint64 m_nextRequestId = 0;
    quint64 m_traceRequestId = 0, m_traceRevision = 0;
    QString m_traceRoot, m_traceState = "idle", m_traceStatus, m_traceCommittedId;
    QJsonObject m_traceSource, m_tracePreview;
    int m_traceThreshold = 128, m_traceSpeckle = 4;
    bool m_traceCancelled = false;
};

} // namespace cavo::project
