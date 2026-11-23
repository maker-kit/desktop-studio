#include "app/scene3d/scene3d_session.h"
#include "app/project/project_session.h"

#include <QtMath>
#include <algorithm>
#include <limits>

namespace cavo::scene3d {
namespace {
QJsonObject furnitureGenerator(const project::ProjectSession *project)
{
    if (!project) return {};
    for (const auto &value : project->space3d().value("definitions").toArray()) {
        const auto generator = value.toObject().value("extensions").toObject().value("generator").toObject();
        const auto id = generator.value("id").toString();
        if ((id == "single-sheet-table" || id == "finger-joint-box") && generator.value("version") == "1")
            return generator;
    }
    return {};
}
}

QString Scene3dSession::furnitureKind() const
{
    return furnitureGenerator(m_project).value("id").toString();
}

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
    return furnitureGenerator(m_project).value("params").toObject().toVariantMap();
}

bool Scene3dSession::setFurnitureParameter(const QString &key, qreal value, qulonglong sourceRevision)
{
    auto params = furnitureParams();
    const bool allowZero = key == "fitClearanceMm" || key == "layoutGapMm";
    if (!m_project || m_project->busy() || previewLocked() || surfaceEditing()
        || sourceRevision != m_revision || m_revision != m_project->revision()
        || !QJsonValue::fromVariant(params.value(key)).isDouble()
        || !qIsFinite(value) || (allowZero ? value < 0 : value <= 0)) return false;
    if (params.value(key).toDouble() == value) return true;
    params.insert(key, value);
    if (furnitureKind() == "finger-joint-box") {
        params.insert("kind", "fingerJointBox");
        return m_project->generateFurnitureDesign(sourceRevision, QJsonObject::fromVariantMap(params));
    }
    return m_project->generateFurniture(sourceRevision, QJsonObject::fromVariantMap(params));
}

QString Scene3dSession::selectedPanelRole() const
{
    return m_nodeIndex.contains(m_selectedId) ? m_nodes[m_nodeIndex.value(m_selectedId)].furnitureRole : QString{};
}

QVariantList Scene3dSession::frontHoleArrays() const
{
    QVariantList result;
    if (furnitureKind() != "finger-joint-box") return result;
    for (const auto &value : furnitureParams().value("holeArrays").toList())
        if (value.toMap().value("partRole") == "front") result.append(value);
    return result;
}

bool Scene3dSession::setFrontHoleArrays(const QString &nodeId, qulonglong sourceRevision, const QVariantList &arrays)
{
    if (!m_project || m_project->busy() || previewLocked() || surfaceEditing()
        || sourceRevision != m_revision || m_revision != m_project->revision()
        || furnitureKind() != "finger-joint-box" || nodeId != m_selectedId || selectedPanelRole() != "front") return false;
    QJsonArray holes;
    const auto params = QJsonObject::fromVariantMap(furnitureParams());
    for (const auto &value : params.value("holeArrays").toArray())
        if (value.toObject().value("partRole") != "front") holes.append(value);
    for (const auto &value : arrays) {
        const auto array = QJsonObject::fromVariantMap(value.toMap());
        if (array.value("partRole") != "front" || array.value("id").toString().isEmpty()) return false;
        holes.append(array);
    }
    auto design = params;
    design.insert("kind", "fingerJointBox"); design.insert("holeArrays", holes);
    return m_project->generateFurnitureDesign(sourceRevision, design);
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
    value = std::clamp(value, 0, std::max(0, int(assemblySteps().size()) - 1));
    if (m_assemblyStep == value) return;
    m_assemblyStep = value; emit viewChanged();
}

QStringList Scene3dSession::assemblySteps() const
{
    if (furnitureKind() != "finger-joint-box")
        return {QStringLiteral("立起侧腿板"), QStringLiteral("横梁榫片插入腿板"), QStringLiteral("桌板套入顶部榫头")};
    QStringList steps{QStringLiteral("放置底板"), QStringLiteral("装入左右侧板"), QStringLiteral("装入前后板")};
    if (!furnitureParams().value("dividers").toList().isEmpty())
        steps.append(QStringLiteral("装入分隔板"));
    if (furnitureParams().value("lid").toMap().value("kind").toString() != "none")
        steps.append(QStringLiteral("装入盒盖"));
    return steps;
}

QVector<SceneNode> Scene3dSession::renderNodes() const
{
    auto result = m_nodes;
    applyMovePreview(result);
    if (!hasFurniture() || m_viewMode == "whole" || m_viewMode == "layout") return result;
    if (m_viewMode == "assembly") {
        result.removeIf([this](const SceneNode &node) {
            if (furnitureKind() == "finger-joint-box") {
                const auto &role = node.furnitureRole;
                return (m_assemblyStep < 1 && (role == "left" || role == "right"))
                    || (m_assemblyStep < 2 && (role == "front" || role == "back"))
                    || (m_assemblyStep < 3 && role.startsWith("divider-"))
                    || (m_assemblyStep < 3 + int(!furnitureParams().value("dividers").toList().isEmpty()) && role == "lid");
            }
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
