#pragma once

#include "app/project/maker_sdk_port.h"

#include <QLibrary>
#include <QJsonArray>

#include <maker_sdk.h>

namespace cavo::project {

class MakerSdkAdapter final : public MakerSdkPort {
public:
    explicit MakerSdkAdapter(QString libraryPath);
    ~MakerSdkAdapter() override;

    [[nodiscard]] bool available() const override;
    [[nodiscard]] QString providerName() const override;
    [[nodiscard]] std::uint32_t abiVersion() const override;
    QJsonObject scene3dCapabilities() override;
    PortResult createProject(const QString &directory) override;
    PortResult createNamedProject(const QString &directory, const QString &title) override;
    PortResult openProject(const QString &directory) override;
    PortResult applyCommands(std::uint64_t expectedRevision, const QJsonObject &batch) override;
    PortResult snapshot() override;
    PortResult checkProject() override;
    PortResult refreshProject(std::uint64_t expectedRevision,
                              const QString &workspaceBaseToken) override;
    PortResult saveProject(std::uint64_t expectedRevision) override;
    PortResult checkoutProject(std::uint64_t expectedRevision) override;
    PortResult addText(std::uint64_t expectedRevision, const QString &content,
                       const QString &fontPath, const QString &postscriptName) override;
    PortResult addText(std::uint64_t revision, const QString &content, const QString &fontPath,
                       const QString &postscriptName, const QJsonObject &surface) override;
    PortResult updateText(std::uint64_t expectedRevision, const QJsonObject &object,
                          const QString &content) override;
    PortResult shapeText(const QJsonObject &request) override;
    PortResult setCover(const QString &root, const QJsonObject &request, const QString &pngPath) override;
    PortResult importImage(std::uint64_t expectedRevision, const QString &path,
                           const QString &mimeType, double widthMm, double heightMm) override;
    PortResult importImage(std::uint64_t revision, const QString &path, const QString &mime,
                           double width, double height, const QJsonObject &surface) override;
    PortResult startCam(std::uint64_t revision, const QJsonObject &context) override;
    PortResult startTraceImage(std::uint64_t revision, const QJsonObject &request) override;
    PortResult pollTraceImage() override;
    PortResult cancelTraceImage() override;
    PortResult storeInkDrawing(std::uint64_t revision, const QJsonObject &request,
                               const QByteArray &source, const QByteArray &png) override;
    PortResult readInkSource(std::uint64_t revision, const QString &id, QByteArray &source) override;
    PortResult importGltf(std::uint64_t revision, const QString &path,
                          const QString &mode = QStringLiteral("strict")) override;
    PortResult generateFurniture(std::uint64_t revision, const QJsonObject &params) override;
    PortResult generateFurnitureDesign(std::uint64_t revision, const QJsonObject &design) override;
    PortResult readAsset(std::uint64_t revision, const QString &hash, QByteArray &data) override;
    PortResult pollCam() override;
    PortResult cancelCam() override;
    PortResult startEngravePoints(std::uint64_t revision, const QJsonObject &context) override;
    PortResult pollEngravePoints(EngravePreviewPtr &preview) override;
    PortResult cancelEngravePoints() override;
    PortResult startSampleMeshPoints(std::uint64_t revision, const QJsonObject &request) override;
    PortResult pollSampleMeshPoints() override;
    PortResult cancelSampleMeshPoints() override;
    PortResult startExportArchive(const QString &destination) override;
    PortResult startImportArchive(const QString &archive, const QString &root) override;
    PortResult pollArchive() override;
    PortResult cancelArchive() override;

private:
    PortResult upgradeLegacySurfaceFrames(maker_project *project, PortResult scene);
    PortResult generateFurnitureRequest(std::uint64_t revision, QJsonObject request);
    struct HistoryEntry;
    using AbiVersionFn = uint32_t (*)();
    using SdkCreateFn = maker_status (*)(maker_bytes, maker_sdk **);
    using SdkReleaseFn = maker_status (*)(maker_sdk *);
    using SdkCapabilitiesFn = maker_status (*)(maker_sdk *, maker_buffer *);
    using ProjectOpenFn = maker_status (*)(maker_sdk *, maker_bytes, maker_project **, maker_buffer *);
    using ProjectReleaseFn = maker_status (*)(maker_project *);
    using ProjectJsonFn = maker_status (*)(maker_project *, maker_buffer *);
    using ProjectRequestFn = maker_status (*)(maker_project *, maker_bytes, maker_buffer *);
    using ProjectStartTaskFn = maker_status (*)(maker_project *, maker_bytes, maker_task **);
    using ProjectStartDataTaskFn = maker_status (*)(maker_project *, maker_bytes, maker_bytes,
                                                    maker_task **);
    using ProjectOpenReaderFn = maker_status (*)(maker_project *, maker_bytes, maker_reader **);
    using SdkStartTaskFn = maker_status (*)(maker_sdk *, maker_bytes, maker_task **);
    using TaskPollFn = maker_status (*)(maker_task *, maker_buffer *);
    using TaskCancelFn = maker_status (*)(maker_task *);
    using TaskTakePlanFn = maker_status (*)(maker_task *, maker_buffer *);
    using TaskTakeReaderFn = maker_status (*)(maker_task *, maker_reader **);
    using ReaderReadFn = maker_status (*)(maker_reader *, maker_mut_bytes, size_t *);
    using ReaderReleaseFn = maker_status (*)(maker_reader *);
    using TaskReleaseFn = maker_status (*)(maker_task *);
    using LastErrorFn = maker_status (*)(maker_buffer *);
    using BufferFreeFn = void (*)(maker_sdk *, maker_buffer *);

    bool load();
    bool ensureSdk();
    PortResult openProject(const QString &directory, bool create, const QString &title = {});
    PortResult projectRequest(ProjectRequestFn function, const QJsonObject &request);
    PortResult importAsset(std::uint64_t expectedRevision, const QString &path,
                           const QString &mimeType, const QString &purpose);
    PortResult importAssetBytes(std::uint64_t revision, const QByteArray &data, const QString &name,
                                const QString &mimeType, const QString &purpose);
    PortResult rollbackAssets(const QList<PortResult> &assets, PortResult failure);
    PortResult runJsonTask();
    PortResult shapeTextObject(const QJsonObject &request);
    PortResult applyRaw(std::uint64_t expectedRevision, const QJsonObject &batch);
    PortResult applyHistory(std::uint64_t expectedRevision, bool undo);
    PortResult replayHistoryEntry(std::uint64_t revision, const HistoryEntry &entry, bool undo);
    PortResult replayCheckpoint(std::uint64_t revision, const QString &id, bool undo);
    PortResult applyAssetObject(const PortResult &asset, const QJsonObject &batch);
    PortResult rollbackAsset(const PortResult &asset, PortResult failure);
    PortResult historyRecovery(PortResult failure, bool reset, bool redoCleared = false);
    bool supportsCheckpoint(const QString &kind) const;
    bool recordCheckpoint(PortResult &result, const QString &kind);
    PortResult jsonResult(maker_status status, maker_buffer &buffer);
    PortResult takePreview(QJsonObject &payload);
    PortResult freezeRouterRequest(std::uint64_t revision, const QJsonObject &context,
                                   QJsonObject &request, QJsonObject &frozen);
    PortResult validateRouterPlan(const QJsonObject &plan, const QJsonObject &poll,
                                  const QJsonObject &current);
    PortResult takeRouterPreview(QJsonObject &payload);
    PortResult readTaskReader(TaskTakeReaderFn takeReader, QByteArray &output,
                              qint64 maximumBytes);
    PortResult readReader(maker_reader *reader, QByteArray &output, qint64 maximumBytes);
    void cacheCover(QJsonObject &payload);
    PortResult takeJobArtifact(const QString &path, QJsonObject &payload);
    PortResult archivePayload(const QString &path, QJsonObject completed);
    PortResult failure(maker_status status);
    QString lastError();
    void releaseProject();
    void releaseTask();
    static maker_bytes bytes(const QByteArray &value);

    QLibrary m_library;
    QString m_loadError;
    std::uint32_t m_abiVersion = 0;
    maker_sdk *m_sdk = nullptr;
    maker_project *m_project = nullptr;
    maker_task *m_task = nullptr;
    enum class TaskKind { None, Json, Cam, TraceImage, EngravePoints, SampleMeshPoints, ExportArchive, ImportArchive };
    TaskKind m_taskKind = TaskKind::None;
    QString m_taskPath;
    QString m_importRoot;
    QString m_projectRoot;
    QJsonObject m_pointRequest;
    QJsonObject m_camRequest;
    bool m_camCancelled = false;
    QJsonObject m_capabilities;
    struct HistoryEntry {
        bool refresh = false;
        QJsonArray before;
        QJsonArray after;
        QJsonValue beforeTitle = QJsonValue::Undefined;
        QJsonValue afterTitle = QJsonValue::Undefined;
        bool metadataOnly = false;
        bool borderOnly = false;
        QJsonValue before3d = QJsonValue::Undefined;
        QJsonValue after3d = QJsonValue::Undefined;
        QString checkpointId;
        QString transactionKind;
        QStringList assetCheckpointIds;
        QJsonArray forwardEdits, reverseEdits;
    };
    QList<HistoryEntry> m_undo;
    QList<HistoryEntry> m_redo;
    QList<QString> m_checkpointRedo;
    AbiVersionFn m_getAbiVersion = nullptr;
    SdkCreateFn m_sdkCreate = nullptr;
    SdkReleaseFn m_sdkRelease = nullptr;
    SdkCapabilitiesFn m_sdkCapabilities = nullptr;
    ProjectStartDataTaskFn m_startImportGltf = nullptr;
    ProjectOpenReaderFn m_openAssetReader = nullptr;
    ProjectOpenFn m_projectOpen = nullptr;
    ProjectReleaseFn m_projectRelease = nullptr;
    ProjectJsonFn m_projectScene = nullptr;
    ProjectJsonFn m_projectCheck = nullptr;
    ProjectRequestFn m_projectRefresh = nullptr;
    ProjectRequestFn m_projectApply = nullptr;
    ProjectRequestFn m_generateFurniture = nullptr;
    ProjectRequestFn m_projectSave = nullptr;
    ProjectRequestFn m_projectCheckout = nullptr;
    ProjectStartTaskFn m_startCam = nullptr;
    ProjectStartTaskFn m_startTraceImage = nullptr;
    ProjectStartTaskFn m_startEngravePoints = nullptr;
    ProjectStartTaskFn m_startSampleMeshPoints = nullptr;
    ProjectStartTaskFn m_startShapeText = nullptr;
    ProjectStartDataTaskFn m_startImportAsset = nullptr;
    ProjectStartDataTaskFn m_startSetCover = nullptr;
    ProjectOpenReaderFn m_openCoverReader = nullptr;
    ProjectStartTaskFn m_startExportArchive = nullptr;
    SdkStartTaskFn m_startImportArchive = nullptr;
    TaskPollFn m_taskPoll = nullptr;
    TaskCancelFn m_taskCancel = nullptr;
    TaskTakePlanFn m_taskTakePlan = nullptr;
    TaskTakePlanFn m_taskTakeJsonResult = nullptr;
    TaskTakeReaderFn m_taskTakePreviewReader = nullptr;
    TaskTakeReaderFn m_taskTakeJobReader = nullptr;
    ReaderReadFn m_readerRead = nullptr;
    ReaderReleaseFn m_readerRelease = nullptr;
    TaskReleaseFn m_taskRelease = nullptr;
    LastErrorFn m_lastError = nullptr;
    BufferFreeFn m_bufferFree = nullptr;
};

} // namespace cavo::project
