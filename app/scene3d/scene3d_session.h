#pragma once
#include "app/scene3d/scene_camera.h"

#include "app/project/geometry_asset.h"
#include "app/project/engrave_preview.h"

#include <QHash>
#include <QJsonObject>
#include <QJsonArray>
#include <QImage>
#include <QRectF>
#include <QMatrix4x4>
#include <QObject>
#include <QPointer>
#include <QVariantList>
#include <QTimer>

namespace cavo::project { class ProjectSession; }

namespace cavo::scene3d {

struct SceneNode {
    QString id, name, parentId, definitionId, assetHash, geometryKind, furnitureRole;
    QMatrix4x4 local, world;
    int depth = 0;
    qint64 pointCount = 0;
    QJsonObject bounds;
    bool mirrored = false;
};

struct SurfaceArtwork {
    QString id, definitionId, nodeId, textureKey;
    QMatrix4x4 planeToDefinition;
    QRectF bounds;
    QImage texture;
};

class Scene3dSession final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList nodes READ nodes NOTIFY sceneChanged)
    Q_PROPERTY(QString selectedNodeId READ selectedNodeId WRITE selectNode NOTIFY selectionChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(qulonglong revision READ revision NOTIFY sceneChanged)
    Q_PROPERTY(QVariantList selectedTransform READ selectedTransform NOTIFY selectedTransformChanged)
    Q_PROPERTY(QVariantList selectedModelSize READ selectedModelSize NOTIFY selectedTransformChanged)
    Q_PROPERTY(QVariantList selectedModelRotation READ selectedModelRotation NOTIFY selectedTransformChanged)
    Q_PROPERTY(QVariantList selectedModelCenter READ selectedModelCenter NOTIFY selectedTransformChanged)
    Q_PROPERTY(bool hasPoints READ hasPoints NOTIFY sceneChanged)
    Q_PROPERTY(bool canSampleMesh READ canSampleMesh NOTIFY previewChanged)
    Q_PROPERTY(qreal targetSpacing READ targetSpacing WRITE setTargetSpacing NOTIFY previewChanged)
    Q_PROPERTY(bool hasFurniture READ hasFurniture NOTIFY sceneChanged)
    Q_PROPERTY(QString furnitureKind READ furnitureKind NOTIFY sceneChanged)
    Q_PROPERTY(QVariantMap furnitureParams READ furnitureParams NOTIFY sceneChanged)
    Q_PROPERTY(QString selectedPanelRole READ selectedPanelRole NOTIFY selectionChanged)
    Q_PROPERTY(QVariantList frontHoleArrays READ frontHoleArrays NOTIFY sceneChanged)
    Q_PROPERTY(QVariantMap furnitureLayoutAudit READ furnitureLayoutAudit NOTIFY sceneChanged)
    Q_PROPERTY(QString viewMode READ viewMode WRITE setViewMode NOTIFY viewChanged)
    Q_PROPERTY(qreal explosion READ explosion WRITE setExplosion NOTIFY viewChanged)
    Q_PROPERTY(int assemblyStep READ assemblyStep WRITE setAssemblyStep NOTIFY viewChanged)
    Q_PROPERTY(QStringList assemblySteps READ assemblySteps NOTIFY sceneChanged)
    Q_PROPERTY(QString selectedLayoutObjectId READ selectedLayoutObjectId NOTIFY selectionChanged)
    Q_PROPERTY(bool surfaceEditing READ surfaceEditing NOTIFY surfaceChanged)
    Q_PROPERTY(bool canEditSurface READ canEditSurface NOTIFY selectionChanged)
    Q_PROPERTY(QString surfaceName READ surfaceName NOTIFY surfaceChanged)
    Q_PROPERTY(QString surfaceLabel READ surfaceLabel NOTIFY surfaceChanged)
    Q_PROPERTY(QString surfaceTargetId READ surfaceTargetId NOTIFY surfaceChanged)
    Q_PROPERTY(QString surfaceScopeLabel READ surfaceScopeLabel NOTIFY surfaceChanged)
    Q_PROPERTY(QVariantMap surfaceBounds READ surfaceBounds NOTIFY surfaceChanged)
    Q_PROPERTY(QString surfaceOutline READ surfaceOutline NOTIFY surfaceChanged)
    Q_PROPERTY(QVariantList surfaceObjects READ surfaceObjects NOTIFY surfaceChanged)
    Q_PROPERTY(bool surfacePlanSupported READ surfacePlanSupported NOTIFY sceneChanged)
    Q_PROPERTY(QVariantList materialSize READ materialSize NOTIFY previewChanged)
    Q_PROPERTY(QVariantMap materialBounds READ materialBounds NOTIFY previewChanged)
    Q_PROPERTY(bool pointSetupPersistent READ pointSetupPersistent NOTIFY previewChanged)
    Q_PROPERTY(bool canPersistPointSetup READ canPersistPointSetup NOTIFY sceneChanged)
    Q_PROPERTY(qreal margin READ margin WRITE setMargin NOTIFY previewChanged)
    Q_PROPERTY(QString previewState READ previewState NOTIFY previewChanged)
    Q_PROPERTY(bool previewLocked READ previewLocked NOTIFY previewChanged)
    Q_PROPERTY(QVariantMap pointPlan READ pointPlan NOTIFY previewChanged)
    Q_PROPERTY(qreal pointProgress READ pointProgress WRITE setPointProgress NOTIFY playbackChanged)
    Q_PROPERTY(qreal sliceHeight READ sliceHeight WRITE setSliceHeight NOTIFY playbackChanged)
    Q_PROPERTY(bool sliceEnabled READ sliceEnabled WRITE setSliceEnabled NOTIFY playbackChanged)
    Q_PROPERTY(bool playing READ playing WRITE setPlaying NOTIFY playbackChanged)

public:
    SceneCamera viewCamera;
    bool viewCameraSaved = false, viewShowMaterial = true, viewMoveMode = false;
    explicit Scene3dSession(project::ProjectSession *project, QObject *parent = nullptr);
    QVariantList nodes() const;
    QVector<SceneNode> renderNodes() const;
    project::MeshAssetPtr mesh(const QString &hash) const { return m_meshes.value(hash); }
    project::PointAssetPtr points(const QString &hash) const { return m_points.value(hash); }
    QString selectedNodeId() const { return m_selectedId; }
    QString error() const { return m_error; }
    bool loading() const { return !m_pendingAssets.isEmpty(); }
    quint64 revision() const { return m_revision; }
    QString projectRoot() const { return m_root; }
    QVariantList selectedTransform() const;
    QVariantList selectedModelSize() const;
    QVariantList selectedModelRotation() const;
    QVariantList selectedModelCenter() const;
    bool hasPoints() const;
    bool canSampleMesh() const;
    qreal targetSpacing() const { return m_targetSpacing; }
    void setTargetSpacing(qreal value);
    bool hasFurniture() const { return !furnitureParams().isEmpty(); }
    QString furnitureKind() const;
    QVariantMap furnitureParams() const;
    QString selectedPanelRole() const;
    QVariantList frontHoleArrays() const;
    Q_INVOKABLE bool setFrontHoleArrays(const QString &nodeId, qulonglong sourceRevision, const QVariantList &arrays);
    QVariantMap furnitureLayoutAudit() const;
    QString viewMode() const { return m_viewMode; }
    void setViewMode(const QString &mode);
    qreal explosion() const { return m_explosion; }
    void setExplosion(qreal value);
    int assemblyStep() const { return m_assemblyStep; }
    QStringList assemblySteps() const;
    void setAssemblyStep(int value);
    QString selectedLayoutObjectId() const;
    Q_INVOKABLE void selectLayoutObject(const QString &id);
    Q_INVOKABLE bool setFurnitureParameter(const QString &key, qreal value, qulonglong sourceRevision);
    bool surfaceEditing() const { return !m_surfaceNodeId.isEmpty(); }
    bool canEditSurface() const;
    QJsonObject surfaceCapability(const QString &nodeId) const;
    QJsonArray editableSurfaceTargets() const;
    bool hasNode(const QString &id) const { return m_nodeIndex.contains(id); }
    QString surfaceName() const;
    QString surfaceLabel() const;
    QString surfaceTargetId() const { return m_surfaceNodeId; }
    QString surfaceScopeLabel() const;
    QVariantMap surfaceBounds() const;
    QString surfaceOutline() const;
    QVariantList surfaceObjects() const;
    bool surfacePlanSupported() const;
    QJsonObject surfaceContext() const;
    const QVector<SurfaceArtwork> &surfaceArtworks() const { return m_surfaceArtworks; }
    Q_INVOKABLE bool beginSurfaceEdit();
    Q_INVOKABLE void endSurfaceEdit();
    QVariantList materialSize() const { return m_materialSize; }
    QVariantMap materialBounds() const { return m_materialBounds.toVariantMap(); }
    bool pointSetupPersistent() const;
    bool canPersistPointSetup() const;
    qreal margin() const { return m_margin; }
    void setMargin(qreal value);
    QString previewState() const { return m_previewState; }
    bool previewLocked() const { return m_previewState == "ready" || m_previewState == "generating"; }
    QVariantMap pointPlan() const { return m_preview ? m_preview->plan.toVariantMap() : QVariantMap{}; }
    project::EngravePreviewPtr pointPreview() const { return m_preview; }
    qreal pointProgress() const { return m_pointProgress; }
    void setPointProgress(qreal value);
    qreal sliceHeight() const { return m_sliceHeight; }
    void setSliceHeight(qreal value);
    bool sliceEnabled() const { return m_sliceEnabled; }
    void setSliceEnabled(bool value);
    bool playing() const { return m_playTimer.isActive(); }
    void setPlaying(bool value);
    Q_INVOKABLE bool setMaterialSize(qreal x, qreal y, qreal z);
    Q_INVOKABLE bool generatePointPreview();
    Q_INVOKABLE void returnToPointEditing();
    Q_INVOKABLE bool exportPointPlan(const QString &destination, const QString &sourceRoot,
                                    qulonglong sourceRevision, const QString &planHash);
    Q_INVOKABLE bool setNodePosition(const QString &id, qulonglong sourceRevision, qreal x, qreal y, qreal z);
    Q_INVOKABLE bool centerSelectedInMaterial(qulonglong sourceRevision);
    Q_INVOKABLE bool setModelWidth(const QString &id, qulonglong sourceRevision, qreal width);
    Q_INVOKABLE bool setModelRotation(const QString &id, qulonglong sourceRevision, qreal x, qreal y, qreal z);
    Q_INVOKABLE bool setModelCenter(const QString &id, qulonglong sourceRevision, qreal x, qreal y, qreal z);
    bool beginNodeMove(const QString &id);
    bool previewNodeMove(const QPointF &worldOffset);
    bool commitNodeMove();
    void cancelNodeMove();
    bool movingNode() const { return !m_moveId.isEmpty(); }

    Q_INVOKABLE void selectNode(const QString &id);
    Q_INVOKABLE bool deleteNodeSubtree(const QString &id, qulonglong sourceRevision);
    Q_INVOKABLE bool setLocalTransform(const QString &id, qulonglong sourceRevision, const QVariantList &matrix);
    Q_INVOKABLE bool reparentNode(const QString &id, const QString &parentId, qulonglong sourceRevision,
                                 const QVariantList &localTransform);

signals:
    void sceneChanged();
    void geometryChanged();
    void selectionChanged();
    void loadingChanged();
    void errorChanged();
    void selectedTransformChanged();
    void previewChanged();
    void playbackChanged();
    void viewChanged();
    void surfaceChanged();

private:
    void synchronize();
    void setError(const QString &error);
    void invalidatePointPreview();
    void initializePointPreview();
    void resetPointParameters();
    const SceneNode *pointNode() const;
    QJsonObject pointSetup() const;
    void synchronizePointSetup();
    bool applyPointSetup(const QJsonObject &bounds, qreal margin);
    bool startMeshSampling();
    void continueSamplePreview();
    void synchronizeSurface();
    void rebuildSurfaceArtworks();
    void applyMovePreview(QVector<SceneNode> &nodes) const;
    QJsonArray translatedNodeTransform(const QString &id, double x, double y, double z) const;
    QJsonObject authorWorldBounds(const QString &id) const;
    QPointer<project::ProjectSession> m_project;
    QString m_root, m_selectedId, m_error;
    QString m_viewMode = "whole";
    qreal m_explosion = 0.5;
    int m_assemblyStep = 0;
    QString m_surfaceNodeId;
    QJsonObject m_surfaceContext;
    QVector<SurfaceArtwork> m_surfaceArtworks;
    quint64 m_revision = 0;
    QVector<SceneNode> m_nodes;
    QHash<QString, qsizetype> m_nodeIndex;
    QHash<QString, QJsonArray> m_authorTransforms;
    QString m_moveId;
    quint64 m_moveRevision = 0;
    QPointF m_moveOffset;
    QHash<QString, project::MeshAssetPtr> m_meshes;
    QHash<QString, project::PointAssetPtr> m_points;
    QHash<QString, quint64> m_pendingAssets;
    project::EngravePreviewPtr m_preview;
    quint64 m_previewRequest = 0;
    QString m_previewState = "editing";
    QVariantList m_materialSize{60., 40., 80.};
    QJsonObject m_materialBounds{{"min", QJsonArray{-30,-20,0}}, {"max", QJsonArray{30,20,80}}};
    bool m_generateAfterSetup = false;
    quint64 m_samplingRequest = 0, m_sampledRevision = 0;
    QString m_samplingRoot, m_sampledNode;
    bool m_continueSampling = false;
    QHash<QString, QJsonObject> m_samplingDrafts;
    qreal m_targetSpacing = 1;
    qreal m_margin = 1, m_pointProgress = 1, m_sliceHeight = 80;
    bool m_sliceEnabled = false;
    QTimer m_playTimer;
};

} // namespace cavo::scene3d
