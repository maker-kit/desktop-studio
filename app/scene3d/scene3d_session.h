#pragma once

#include "app/project/geometry_asset.h"

#include <QHash>
#include <QJsonObject>
#include <QJsonArray>
#include <QMatrix4x4>
#include <QObject>
#include <QPointer>
#include <QVariantList>

namespace cavo::project { class ProjectSession; }

namespace cavo::scene3d {

struct SceneNode {
    QString id, name, parentId, definitionId, assetHash, geometryKind;
    QMatrix4x4 local, world;
    int depth = 0;
    bool mirrored = false;
};

class Scene3dSession final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList nodes READ nodes NOTIFY sceneChanged)
    Q_PROPERTY(QString selectedNodeId READ selectedNodeId WRITE selectNode NOTIFY selectionChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(qulonglong revision READ revision NOTIFY sceneChanged)
    Q_PROPERTY(QVariantList selectedTransform READ selectedTransform NOTIFY selectedTransformChanged)

public:
    explicit Scene3dSession(project::ProjectSession *project, QObject *parent = nullptr);
    QVariantList nodes() const;
    const QVector<SceneNode> &renderNodes() const { return m_nodes; }
    project::MeshAssetPtr mesh(const QString &hash) const { return m_meshes.value(hash); }
    QString selectedNodeId() const { return m_selectedId; }
    QString error() const { return m_error; }
    bool loading() const { return !m_pendingMeshes.isEmpty(); }
    quint64 revision() const { return m_revision; }
    QString projectRoot() const { return m_root; }
    QVariantList selectedTransform() const;
    Q_INVOKABLE bool setNodePosition(const QString &id, qulonglong sourceRevision, qreal x, qreal y, qreal z);

    Q_INVOKABLE void selectNode(const QString &id);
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

private:
    void synchronize();
    void setError(const QString &error);
    QPointer<project::ProjectSession> m_project;
    QString m_root, m_selectedId, m_error;
    quint64 m_revision = 0;
    QVector<SceneNode> m_nodes;
    QHash<QString, qsizetype> m_nodeIndex;
    QHash<QString, QJsonArray> m_authorTransforms;
    QHash<QString, project::MeshAssetPtr> m_meshes;
    QHash<QString, quint64> m_pendingMeshes;
};

} // namespace cavo::scene3d
