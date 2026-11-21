#include "app/scene3d/scene3d_session.h"
#include "app/project/project_session.h"

#include <QJsonArray>
#include <QSet>
#include <QtMath>
#include <algorithm>

namespace cavo::scene3d {
namespace {

bool readMatrix(const QJsonArray &values, QMatrix4x4 &matrix)
{
    if (values.size() != 16) return false;
    for (int i = 0; i < 16; ++i) {
        const auto value = values.at(i).toDouble(qQNaN());
        if (!qIsFinite(value) || !qIsFinite(static_cast<float>(value))) return false;
        matrix(i % 4, i / 4) = static_cast<float>(value);
    }
    return matrix.isAffine() && qIsFinite(matrix.determinant()) && matrix.determinant() != 0;
}

bool matches(const SceneNode &node, const project::PointAssetPtr &points)
{
    return points && node.pointCount == points->positions.size()
        && node.bounds.value("min").toArray() == QJsonArray{points->authorMinimum[0], points->authorMinimum[1], points->authorMinimum[2]}
        && node.bounds.value("max").toArray() == QJsonArray{points->authorMaximum[0], points->authorMaximum[1], points->authorMaximum[2]};
}

} // namespace

Scene3dSession::Scene3dSession(project::ProjectSession *project, QObject *parent)
    : QObject(parent), m_project(project)
{
    initializePointPreview();
    connect(project, &project::ProjectSession::revisionChanged, this, &Scene3dSession::cancelNodeMove);
    connect(project, &project::ProjectSession::busyChanged, this, [this] { if (m_project->busy()) cancelNodeMove(); });
    connect(project, &project::ProjectSession::sceneSnapshotChanged, this, &Scene3dSession::synchronize);
    connect(project, &project::ProjectSession::projectOpened, this, [this] {
        cancelNodeMove();
        endSurfaceEdit();
        m_revision = 0;
        m_pendingAssets.clear();
        m_meshes.clear();
        m_points.clear();
        m_viewMode = "whole"; m_explosion = 0.5; m_assemblyStep = 0;
        emit viewChanged();
        selectNode({});
        synchronize();
    });
    connect(project, &project::ProjectSession::meshReady, this,
        [this](quint64 requestId, quint64 revision, const QString &hash, project::MeshAssetPtr mesh, const QString &message) {
            if (!m_project || revision != m_revision || revision != m_project->revision()
                || m_pendingAssets.value(hash) != requestId) return;
            m_pendingAssets.remove(hash);
            if (mesh) m_meshes.insert(hash, std::move(mesh));
            else setError(message);
            if (surfaceEditing()) emit surfaceChanged();
            emit geometryChanged();
            emit loadingChanged();
        });
    connect(project, &project::ProjectSession::pointsReady, this,
        [this](quint64 requestId, quint64 revision, const QString &hash, project::PointAssetPtr points, const QString &message) {
            if (!m_project || revision != m_revision || revision != m_project->revision()
                || m_pendingAssets.value(hash) != requestId) return;
            m_pendingAssets.remove(hash);
            bool valid = bool(points);
            for (const auto &node : m_nodes)
                if (node.assetHash == hash && node.geometryKind == QStringLiteral("pointSet"))
                    valid = valid && matches(node, points);
            if (valid) m_points.insert(hash, std::move(points));
            else setError(message.isEmpty() ? QStringLiteral("点资产数量或边界与工程定义不一致") : message);
            emit geometryChanged();
            emit loadingChanged();
        });
    synchronize();
}

bool Scene3dSession::deleteNodeSubtree(const QString &id, qulonglong sourceRevision)
{
    if (!m_project || m_project->busy() || previewLocked() || surfaceEditing() || movingNode()
        || sourceRevision != m_revision || m_revision != m_project->revision()
        || id.isEmpty() || id != m_selectedId || !m_nodeIndex.contains(id)
        || !m_project->scene3dCapabilities().value("subtreeDeletion").toMap().value("checkpointed").toBool())
        return false;
    return m_project->applyCommand("delete3dNodeSubtree", {{"id", id}});
}

QVariantList Scene3dSession::nodes() const
{
    QVariantList result;
    result.reserve(m_nodes.size());
    QHash<QString, QVector<qsizetype>> children;
    for (qsizetype i = 0; i < m_nodes.size(); ++i) children[m_nodes[i].parentId].append(i);
    auto pending = children.value(QString{});
    std::reverse(pending.begin(), pending.end());
    while (!pending.isEmpty()) {
        const auto &node = m_nodes[pending.takeLast()];
        result.append(QVariantMap{{"id", node.id}, {"name", node.name}, {"parentId", node.parentId},
            {"definitionId", node.definitionId}, {"kind", node.geometryKind}, {"mirrored", node.mirrored},
            {"depth", node.depth}, {"pointCount", node.pointCount}});
        const auto descendants = children.value(node.id);
        for (auto it = descendants.crbegin(); it != descendants.crend(); ++it) pending.append(*it);
    }
    return result;
}

void Scene3dSession::setError(const QString &error)
{
    if (m_error == error) return;
    m_error = error;
    emit errorChanged();
}

void Scene3dSession::synchronize()
{
    if (!m_project) return;
    cancelNodeMove();
    if (m_root != m_project->projectRoot()) {
        invalidatePointPreview();
        resetPointParameters();
        emit previewChanged();
        m_root = m_project->projectRoot();
        m_meshes.clear();
        m_points.clear();
        selectNode({});
    }
    if (m_revision != m_project->sceneRevision()
        && (m_sampledNode.isEmpty() || m_sampledRevision != m_project->sceneRevision())) invalidatePointPreview();
    m_revision = m_project->sceneRevision();
    m_pendingAssets.clear();
    m_nodes.clear();
    m_nodeIndex.clear();
    m_authorTransforms.clear();
    setError({});
    const auto space = m_project->space3d();
    QHash<QString, QJsonObject> definitions;
    for (const auto &value : space.value("definitions").toArray()) {
        const auto definition = value.toObject();
        definitions.insert(definition.value("id").toString(), definition);
    }
    const auto schemaVersion = space.value("schemaVersion").toInt();
    bool valid = space.isEmpty() || ((schemaVersion == 1 || schemaVersion == 2 || schemaVersion == 3)
        && space.value("unit").toString() == QStringLiteral("mm")
        && space.value("upAxis").toString() == QStringLiteral("z")
        && space.value("handedness").toString() == QStringLiteral("right"));
    for (const auto &value : space.value("nodes").toArray()) {
        const auto object = value.toObject();
        SceneNode node;
        node.id = object.value("id").toString();
        node.name = object.value("name").toString();
        node.parentId = object.value("parentId").toString();
        node.definitionId = object.value("definitionId").toString();
        const auto definition = definitions.value(node.definitionId);
        node.assetHash = definition.value("assetHash").toString();
        node.geometryKind = definition.value("kind").toString();
        node.pointCount = definition.value("pointCount").toInteger();
        node.bounds = definition.value("boundsMm").toObject();
        const auto generator = definition.value("extensions").toObject().value("generator").toObject();
        if ((generator.value("id") == "single-sheet-table" || generator.value("id") == "finger-joint-box")
            && generator.value("version") == "1") node.furnitureRole = generator.value("role").toString();
        valid = valid && !node.id.isEmpty() && !m_nodeIndex.contains(node.id)
            && (node.definitionId.isEmpty() || definitions.contains(node.definitionId))
            && readMatrix(object.value("localTransform").toArray(), node.local);
        m_nodeIndex.insert(node.id, m_nodes.size());
        m_authorTransforms.insert(node.id, object.value("localTransform").toArray());
        m_nodes.append(node);
    }
    // Resolve deep hierarchies iteratively; SDK scenes can contain long parent chains.
    QVector<quint8> states(m_nodes.size(), 0);
    for (qsizetype start = 0; valid && start < m_nodes.size(); ++start) {
        QVector<qsizetype> chain;
        auto index = start;
        while (states[index] != 2) {
            if (states[index] == 1) { valid = false; break; }
            states[index] = 1;
            chain.append(index);
            if (m_nodes[index].parentId.isEmpty()) break;
            const auto parent = m_nodeIndex.constFind(m_nodes[index].parentId);
            if (parent == m_nodeIndex.cend()) { valid = false; break; }
            index = parent.value();
        }
        for (auto it = chain.crbegin(); valid && it != chain.crend(); ++it) {
            auto &node = m_nodes[*it];
            node.world = node.parentId.isEmpty() ? node.local : m_nodes[m_nodeIndex.value(node.parentId)].world * node.local;
            node.depth = node.parentId.isEmpty() ? 0 : m_nodes[m_nodeIndex.value(node.parentId)].depth + 1;
            for (int i = 0; i < 16; ++i) valid = valid && qIsFinite(node.world.constData()[i]);
            node.mirrored = node.world.determinant() < 0;
            states[*it] = 2;
        }
    }
    if (!valid) {
        m_nodes.clear();
        m_nodeIndex.clear();
        setError(QStringLiteral("三维场景的坐标、层级或矩阵无效"));
    }
    if (!m_selectedId.isEmpty() && !m_nodeIndex.contains(m_selectedId)) selectNode({});
    QSet<QString> referenced, referencedPoints;
    for (const auto &node : m_nodes)
        if (node.geometryKind == QStringLiteral("mesh") && !node.assetHash.isEmpty()) referenced.insert(node.assetHash);
        else if (node.geometryKind == QStringLiteral("pointSet") && !node.assetHash.isEmpty()) referencedPoints.insert(node.assetHash);
    for (auto it = m_meshes.begin(); it != m_meshes.end(); )
        if (!referenced.contains(it.key())) it = m_meshes.erase(it);
        else ++it;
    for (auto it = m_points.begin(); it != m_points.end(); )
        if (!referencedPoints.contains(it.key())) it = m_points.erase(it);
        else ++it;
    for (const auto &node : m_nodes)
        if (node.geometryKind == "pointSet" && m_points.contains(node.assetHash) && !matches(node, m_points.value(node.assetHash)))
            m_points.remove(node.assetHash);
    for (const auto &hash : referenced) {
        if (m_meshes.contains(hash)) continue;
        if (const auto requestId = m_project->requestMesh(hash)) m_pendingAssets.insert(hash, requestId);
    }
    for (const auto &hash : referencedPoints) {
        if (m_points.contains(hash)) continue;
        if (const auto requestId = m_project->requestPoints(hash)) m_pendingAssets.insert(hash, requestId);
    }
    synchronizePointSetup();
    synchronizeSurface();
    rebuildSurfaceArtworks();
    setAssemblyStep(m_assemblyStep);
    emit sceneChanged();
    emit selectedTransformChanged();
    emit geometryChanged();
    emit loadingChanged();
    continueSamplePreview();
}

void Scene3dSession::selectNode(const QString &id)
{
    if (id == m_selectedId || (!id.isEmpty() && !m_nodeIndex.contains(id))) return;
    cancelNodeMove();
    m_selectedId = id;
    emit selectionChanged();
    emit previewChanged();
    emit selectedTransformChanged();
}

QVariantList Scene3dSession::selectedTransform() const
{
    return m_authorTransforms.value(m_selectedId).toVariantList();
}

bool Scene3dSession::setNodePosition(const QString &id, qulonglong sourceRevision, qreal x, qreal y, qreal z)
{
    auto values = m_authorTransforms.value(id);
    if (values.size() != 16 || !qIsFinite(x) || !qIsFinite(y) || !qIsFinite(z)) return false;
    values[12] = x; values[13] = y; values[14] = z;
    return setLocalTransform(id, sourceRevision, values.toVariantList());
}

bool Scene3dSession::setLocalTransform(const QString &id, qulonglong sourceRevision, const QVariantList &values)
{
    QMatrix4x4 matrix;
    const auto json = QJsonArray::fromVariantList(values);
    if (!m_project || m_project->busy() || previewLocked() || sourceRevision != m_revision || sourceRevision != m_project->revision()
        || !m_nodeIndex.contains(id) || !readMatrix(json, matrix)) return false;
    if (json == m_authorTransforms.value(id)) return true;
    return m_project->applyCommand(QStringLiteral("set3dNodeTransform"), {{"id", id}, {"localTransform", json}});
}

bool Scene3dSession::reparentNode(const QString &id, const QString &parentId, qulonglong sourceRevision,
                                const QVariantList &localTransform)
{
    QMatrix4x4 displayMatrix;
    const auto matrix = QJsonArray::fromVariantList(localTransform);
    if (!m_project || m_project->busy() || previewLocked() || sourceRevision != m_revision || sourceRevision != m_project->revision()
        || !m_nodeIndex.contains(id) || (!parentId.isEmpty() && !m_nodeIndex.contains(parentId))
        || !readMatrix(matrix, displayMatrix)) return false;
    auto ancestor = parentId;
    while (!ancestor.isEmpty()) {
        if (ancestor == id) return false;
        ancestor = m_nodes[m_nodeIndex.value(ancestor)].parentId;
    }
    // Submit the caller's double precision edit, never the float rendering cache.
    return m_project->applyCommand(QStringLiteral("reparent3dNode"), {{"id", id},
        {"parentId", parentId.isEmpty() ? QJsonValue::Null : QJsonValue(parentId)}, {"localTransform", matrix}});
}

} // namespace cavo::scene3d
