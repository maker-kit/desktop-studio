#include "app/scene3d/scene3d_session.h"
#include "app/project/project_session.h"

#include <QtMath>
#include <algorithm>
#include <limits>

namespace cavo::scene3d {

QVariantMap Scene3dSession::furnitureLayoutAudit() const
{
    if (!m_project || m_project->sceneRevision() != m_project->revision()) return {};
    const auto capability = m_project->scene3dCapabilities().value("parametricFurniture").toMap()
        .value("layoutAudit").toMap();
    if (capability.value("extension") != "cavoFurnitureLayout" || capability.value("schemaVersion").toInt() != 1
        || !capability.value("transformAware").toBool() || !capability.value("recomputedByApply").toBool()) return {};
    for (const auto &value : m_project->sceneLayers()) {
        const auto layer = value.toObject();
        if (layer.value("id") != "furniture-layout") continue;
        const auto audit = layer.value("cavoFurnitureLayout").toObject();
        if (audit.value("schemaVersion").toInt() == 1) return audit.toVariantMap();
    }
    return {};
}

QVariantMap Scene3dSession::furnitureParams() const
{
    if (!m_project) return {};
    for (const auto &value : m_project->space3d().value("definitions").toArray()) {
        const auto generator = value.toObject().value("extensions").toObject().value("generator").toObject();
        if (generator.value("id").toString() == "single-sheet-table" && generator.value("version").toString() == "1")
            return generator.value("params").toObject().toVariantMap();
    }
    return {};
}

bool Scene3dSession::setFurnitureParameter(const QString &key, qreal value, qulonglong sourceRevision)
{
    auto params = furnitureParams();
    if (!m_project || m_project->busy() || sourceRevision != m_revision || !params.contains(key)
        || !qIsFinite(value) || value <= 0) return false;
    if (params.value(key).toDouble() == value) return true;
    params.insert(key, value);
    return m_project->generateFurniture(sourceRevision, QJsonObject::fromVariantMap(params));
}

void Scene3dSession::setViewMode(const QString &mode)
{
    if (m_viewMode == mode || !hasFurniture()
        || (mode != "whole" && mode != "explode" && mode != "layout" && mode != "assembly")) return;
    m_viewMode = mode;
    emit viewChanged();
}

void Scene3dSession::setExplosion(qreal value)
{
    if (!qIsFinite(value)) return;
    value = std::clamp(value, qreal(0), qreal(1));
    if (m_explosion == value) return;
    m_explosion = value; emit viewChanged();
}

void Scene3dSession::setAssemblyStep(int value)
{
    value = std::clamp(value, 0, 2);
    if (m_assemblyStep == value) return;
    m_assemblyStep = value; emit viewChanged();
}

QVector<SceneNode> Scene3dSession::renderNodes() const
{
    auto result = m_nodes;
    applyMovePreview(result);
    if (!hasFurniture() || m_viewMode == "whole" || m_viewMode == "layout") return result;
    if (m_viewMode == "assembly") {
        result.removeIf([this](const SceneNode &node) {
            return (m_assemblyStep < 2 && node.furnitureRole == "top")
                || (m_assemblyStep < 1 && node.furnitureRole.startsWith("rail-"));
        });
        return result;
    }
    QVector3D minimum(std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max());
    auto maximum = -minimum;
    QHash<QString, QVector3D> centers;
    for (const auto &node : m_nodes) {
        if (node.furnitureRole.isEmpty()) continue;
        const auto low = node.bounds.value("min").toArray(), high = node.bounds.value("max").toArray();
        if (low.size() != 3 || high.size() != 3) continue;
        QVector3D center;
        for (int corner = 0; corner < 8; ++corner) {
            const auto point = node.world.map(QVector3D((corner & 1 ? high : low)[0].toDouble(),
                (corner & 2 ? high : low)[1].toDouble(), (corner & 4 ? high : low)[2].toDouble()));
            center += point / 8;
            for (int axis = 0; axis < 3; ++axis) {
                minimum[axis] = std::min(minimum[axis], point[axis]);
                maximum[axis] = std::max(maximum[axis], point[axis]);
            }
        }
        centers.insert(node.id, center);
    }
    if (centers.isEmpty()) return result;
    const auto center = (minimum + maximum) / 2;
    const auto distance = (maximum - minimum).length() * 0.25f * float(m_explosion);
    for (auto &node : result) {
        if (!centers.contains(node.id)) continue;
        auto direction = centers.value(node.id) - center;
        if (direction.lengthSquared() < 1e-6f) direction = {0,0,1};
        QMatrix4x4 offset; offset.translate(direction.normalized() * distance);
        node.world = offset * node.world;
    }
    return result;
}

QString Scene3dSession::selectedLayoutObjectId() const
{
    if (!m_project || !m_nodeIndex.contains(m_selectedId)) return {};
    for (const auto &value : m_project->sceneObjects()) {
        const auto object = value.toMap();
        const auto metadata = object.value("extensions").toMap();
        if (metadata.value("derivedFrom").toString() == "furniture-part" && metadata.value("partId").toString() == m_selectedId)
            return object.value("id").toString();
    }
    return {};
}

void Scene3dSession::selectLayoutObject(const QString &id)
{
    if (!m_project || id.isEmpty()) { selectNode({}); return; }
    for (const auto &value : m_project->sceneObjects()) {
        const auto object = value.toMap();
        if (object.value("id").toString() != id) continue;
        const auto metadata = object.value("extensions").toMap();
        if (metadata.value("derivedFrom").toString() == "furniture-part") selectNode(metadata.value("partId").toString());
        return;
    }
}

} // namespace cavo::scene3d
