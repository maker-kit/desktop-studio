#pragma once

#include "app/project/maker_sdk_port.h"
#include "app/project/geometry_asset.h"

#include <QObject>
#include <QTimer>

#include <memory>

namespace cavo::project {

class MakerSdkWorker final : public QObject {
    Q_OBJECT

public:
    explicit MakerSdkWorker(std::unique_ptr<MakerSdkPort> port, QObject *parent = nullptr);

public slots:
    void openProject(quint64 requestId, const QString &directory);
    void createProject(quint64 requestId, const QString &directory);
    void createNewProject(quint64 requestId, const QString &parentDirectory, const QString &name);
    void applyCommands(quint64 requestId, quint64 expectedRevision, const QJsonObject &request);
    void snapshot(quint64 requestId);
    void checkProject(quint64 requestId);
    void refreshProject(quint64 requestId, quint64 expectedRevision,
                        const QString &workspaceBaseToken);
    void saveProject(quint64 requestId, quint64 expectedRevision);
    void setCover(quint64 requestId, const QString &root, const QJsonObject &request, const QString &pngPath);
    void checkoutProject(quint64 requestId, quint64 expectedRevision);
    void addText(quint64 requestId, quint64 expectedRevision, const QString &content,
                 const QString &fontPath, const QString &postscriptName, const QJsonObject &surface);
    void updateText(quint64 requestId, quint64 expectedRevision, const QJsonObject &object,
                    const QString &content);
    void shapeText(quint64 requestId, const QJsonObject &request);
    void importImage(quint64 requestId, quint64 expectedRevision, const QString &path,
                     const QString &mimeType, double widthMm, double heightMm, const QJsonObject &surface);
    void importGltf(quint64 requestId, quint64 revision, const QString &path, const QString &mode);
    void generateFurniture(quint64 requestId, quint64 revision, const QJsonObject &params);
    void storeInkDrawing(quint64 requestId, quint64 revision, const QJsonObject &request,
                          const QByteArray &source, const QByteArray &png);
    void readInkSource(quint64 requestId, quint64 revision, const QString &id);
    void readMesh(quint64 requestId, quint64 revision, const QString &hash);
    void readPoints(quint64 requestId, quint64 revision, const QString &hash);
    void generateCam(quint64 requestId, quint64 revision, const QJsonObject &context);
    void cancelCam();
    void traceImage(quint64 requestId, quint64 revision, const QJsonObject &request);
    void cancelTraceImage();
    void generatePoints(quint64 requestId, quint64 revision, const QJsonObject &context);
    void cancelPoints();
    void sampleMeshPoints(quint64 requestId, quint64 revision, const QJsonObject &request);
    void cancelSampling();
    void exportArchive(quint64 requestId, const QString &destination);
    void importArchive(quint64 requestId, const QString &archive, const QString &root);
    void cancelArchive();
    void shutdown();

signals:
    void operationFinished(quint64 requestId, const QString &operation, bool ok,
                           const QString &code, const QString &message, const QJsonObject &payload);
    void camProgress(quint64 requestId, bool indeterminate, qreal value);
    void pointPreviewReady(quint64 requestId, cavo::project::EngravePreviewPtr preview, const QString &message);
    void meshReady(quint64 requestId, quint64 revision, const QString &hash,
                   cavo::project::MeshAssetPtr mesh, const QString &message);
    void pointsReady(quint64 requestId, quint64 revision, const QString &hash,
                     cavo::project::PointAssetPtr points, const QString &message);
    void inkSourceReady(quint64 requestId, quint64 revision, const QString &id, const QByteArray &source,
                         const QJsonObject &payload, const QString &message);

private slots:
    void pollCam();
    void pollTraceImage();
    void pollPoints();
    void pollSampling();
    void pollArchive();

private:
    void finish(quint64 requestId, const QString &operation, const PortResult &result);

    std::unique_ptr<MakerSdkPort> m_port;
    QTimer *m_camTimer = nullptr;
    QTimer *m_traceTimer = nullptr;
    quint64 m_traceRequestId = 0;
    bool m_traceCancelled = false;
    QTimer *m_pointsTimer = nullptr;
    quint64 m_pointsRequestId = 0;
    bool m_pointsCancelled = false;
    QTimer *m_samplingTimer = nullptr;
    quint64 m_samplingRequestId = 0;
    QTimer *m_archiveTimer = nullptr;
    quint64 m_camRequestId = 0;
    quint64 m_archiveRequestId = 0;
};

} // namespace cavo::project
