#include "app/scene3d/scene3d_session.h"
#include "app/project/project_session.h"

#include <QJsonArray>
#include <QSet>
#include <QtMath>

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

} // namespace

Scene3dSession::Scene3dSession(project::ProjectSession *project, QObject *parent)
    : QObject(parent), m_project(project)
{
    connect(project, &project::ProjectSession::sceneSnapshotChanged, this, &Scene3dSession::synchronize);
    connect(project, &project::ProjectSession::projectOpened, this, [this] {
        m_revision = 0;
        m_pendingMeshes.clear();
        m_meshes.clear();
        selectNode({});
        synchronize();
    });
    connect(project, &project::ProjectSession::meshReady, this,
        [this](quint64 requestId, quint64 revision, const QString &hash, project::MeshAssetPtr mesh, const QString &message) {
            if (!m_project || revision != m_revision || revision != m_project->revision()
                || m_pendingMeshes.value(hash) != requestId) return;
            m_pendingMeshes.remove(hash);
            if (mesh) m_meshes.insert(hash, std::move(mesh));
            else setError(message);
            emit geometryChanged();
            emit loadingChanged();
        });
    synchronize();
}

QVariantList Scene3dSession::nodes() const
{
    QVariantList result;
    result.reserve(m_nodes.size());
    for (const auto &node : m_nodes)
        result.append(QVariantMap{{"id", node.id}, {"name", node.name}, {"parentId", node.parentId},
            {"definitionId", node.definitionId}, {"kind", node.geometryKind}, {"mirrored", node.mirrored}});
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
    if (m_root != m_project->projectRoot()) {
        m_root = m_project->projectRoot();
        m_meshes.clear();
        selectNode({});
    }
    m_revision = m_project->sceneRevision();
    m_pendingMeshes.clear();
    m_nodes.clear();
    m_nodeIndex.clear();
    setError({});
    const auto space = m_project->space3d();
    QHash<QString, QJsonObject> definitions;
    for (const auto &value : space.value("definitions").toArray()) {
        const auto definition = value.toObject();
        definitions.insert(definition.value("id").toString(), definition);
    }
    bool valid = space.isEmpty() || (space.value("schemaVersion").toInt() == 1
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
        valid = valid && !node.id.isEmpty() && !m_nodeIndex.contains(node.id)
            && (node.definitionId.isEmpty() || definitions.contains(node.definitionId))
            && readMatrix(object.value("localTransform").toArray(), node.local);
        m_nodeIndex.insert(node.id, m_nodes.size());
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
    QSet<QString> referenced;
    for (const auto &node : m_nodes)
        if (node.geometryKind == QStringLiteral("mesh") && !node.assetHash.isEmpty()) referenced.insert(node.assetHash);
    for (auto it = m_meshes.begin(); it != m_meshes.end(); )
        if (!referenced.contains(it.key())) it = m_meshes.erase(it);
        else ++it;
    for (const auto &hash : referenced) {
        if (m_meshes.contains(hash)) continue;
        if (const auto requestId = m_project->requestMesh(hash)) m_pendingMeshes.insert(hash, requestId);
    }
    emit sceneChanged();
    emit geometryChanged();
    emit loadingChanged();
}

void Scene3dSession::selectNode(const QString &id)
{
    if (id == m_selectedId || (!id.isEmpty() && !m_nodeIndex.contains(id))) return;
    m_selectedId = id;
    emit selectionChanged();
}

bool Scene3dSession::setLocalTransform(const QString &id, qulonglong sourceRevision, const QVariantList &values)
{
    QMatrix4x4 matrix;
    const auto json = QJsonArray::fromVariantList(values);
    if (!m_project || m_project->busy() || sourceRevision != m_revision || sourceRevision != m_project->revision()
        || !m_nodeIndex.contains(id) || !readMatrix(json, matrix)) return false;
    return m_project->applyCommand(QStringLiteral("set3dNodeTransform"), {{"id", id}, {"localTransform", json}});
}

bool Scene3dSession::reparentNode(const QString &id, const QString &parentId, qulonglong sourceRevision,
                                const QVariantList &localTransform)
{
    QMatrix4x4 displayMatrix;
    const auto matrix = QJsonArray::fromVariantList(localTransform);
    if (!m_project || m_project->busy() || sourceRevision != m_revision || sourceRevision != m_project->revision()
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
