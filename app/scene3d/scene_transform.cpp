#include "app/scene3d/scene3d_session.h"
#include "app/project/project_session.h"

#include <array>
#include <algorithm>
#include <cmath>
#include <limits>

namespace cavo::scene3d {
namespace {

// Transform a world displacement through the author matrices without rounding
// the persisted transform to the float precision used by the renderer.
bool inverseVector(const QJsonArray &matrix, std::array<double, 3> &vector)
{
    if (matrix.size() != 16) return false;
    const double a = matrix[0].toDouble(), b = matrix[4].toDouble(), c = matrix[8].toDouble();
    const double d = matrix[1].toDouble(), e = matrix[5].toDouble(), f = matrix[9].toDouble();
    const double g = matrix[2].toDouble(), h = matrix[6].toDouble(), i = matrix[10].toDouble();
    const double determinant = a*(e*i-f*h)-b*(d*i-f*g)+c*(d*h-e*g);
    if (!std::isfinite(determinant) || determinant == 0) return false;
    const auto source = vector;
    vector = {((e*i-f*h)*source[0]+(c*h-b*i)*source[1]+(b*f-c*e)*source[2])/determinant,
              ((f*g-d*i)*source[0]+(a*i-c*g)*source[1]+(c*d-a*f)*source[2])/determinant,
              ((d*h-e*g)*source[0]+(b*g-a*h)*source[1]+(a*e-b*d)*source[2])/determinant};
    return std::isfinite(vector[0]) && std::isfinite(vector[1]) && std::isfinite(vector[2]);
}

} // namespace

bool Scene3dSession::beginNodeMove(const QString &id)
{
    cancelNodeMove();
    if (!m_project || m_project->busy() || previewLocked() || surfaceEditing() || hasFurniture()
        || m_revision != m_project->revision() || !m_nodeIndex.contains(id)) return false;
    const auto &node = m_nodes[m_nodeIndex.value(id)];
    if (node.geometryKind != "mesh" && node.geometryKind != "pointSet") return false;
    selectNode(id);
    m_moveId = id;
    m_moveRevision = m_revision;
    m_moveOffset = {};
    return true;
}

bool Scene3dSession::previewNodeMove(const QPointF &worldOffset)
{
    if (!movingNode()) return false;
    if (!m_project || m_project->busy() || previewLocked() || m_revision != m_moveRevision
        || m_project->revision() != m_moveRevision) { cancelNodeMove(); return false; }
    if (!std::isfinite(worldOffset.x()) || !std::isfinite(worldOffset.y())
        || !std::isfinite(float(worldOffset.x())) || !std::isfinite(float(worldOffset.y()))) return false;
    m_moveOffset = worldOffset;
    emit geometryChanged();
    return true;
}

bool Scene3dSession::commitNodeMove()
{
    if (!movingNode()) return false;
    const auto id = m_moveId;
    const auto revision = m_moveRevision;
    const auto transform = translatedNodeTransform(id, m_moveOffset.x(), m_moveOffset.y(), 0);
    cancelNodeMove();
    return !transform.isEmpty() && setLocalTransform(id, revision, transform.toVariantList());
}

QJsonArray Scene3dSession::translatedNodeTransform(const QString &id, double x, double y, double z) const
{
    if (!m_nodeIndex.contains(id)) return {};
    auto transform = m_authorTransforms.value(id);
    std::array<double, 3> offset{x, y, z};
    QVector<QString> ancestors;
    auto parent = m_nodes[m_nodeIndex.value(id)].parentId;
    while (!parent.isEmpty()) {
        ancestors.append(parent);
        parent = m_nodes[m_nodeIndex.value(parent)].parentId;
    }
    bool valid = true;
    for (auto it = ancestors.crbegin(); valid && it != ancestors.crend(); ++it)
        valid = inverseVector(m_authorTransforms.value(*it), offset);
    for (int axis = 0; valid && axis < 3; ++axis)
        transform[12 + axis] = transform[12 + axis].toDouble() + offset[axis];
    return valid ? transform : QJsonArray{};
}

QJsonObject Scene3dSession::authorWorldBounds(const QString &id) const
{
    if (!m_nodeIndex.contains(id)) return {};
    const auto bounds = m_nodes[m_nodeIndex.value(id)].bounds;
    const auto low = bounds.value("min").toArray(), high = bounds.value("max").toArray();
    if (low.size() != 3 || high.size() != 3) return {};
    std::array<double, 3> minimum, maximum;
    minimum.fill(std::numeric_limits<double>::max()); maximum.fill(std::numeric_limits<double>::lowest());
    for (int corner = 0; corner < 8; ++corner) {
        std::array<double, 3> point;
        for (int axis = 0; axis < 3; ++axis) point[axis] = (corner & (1 << axis) ? high : low)[axis].toDouble();
        auto ancestor = id;
        while (!ancestor.isEmpty()) {
            const auto matrix = m_authorTransforms.value(ancestor);
            const auto source = point;
            for (int row = 0; row < 3; ++row) {
                point[row] = matrix[12+row].toDouble();
                for (int column = 0; column < 3; ++column) point[row] += matrix[column*4+row].toDouble()*source[column];
            }
            ancestor = m_nodes[m_nodeIndex.value(ancestor)].parentId;
        }
        for (int axis = 0; axis < 3; ++axis) {
            if (!std::isfinite(point[axis])) return {};
            minimum[axis] = std::min(minimum[axis], point[axis]);
            maximum[axis] = std::max(maximum[axis], point[axis]);
        }
    }
    return {{"min", QJsonArray{minimum[0],minimum[1],minimum[2]}},
            {"max", QJsonArray{maximum[0],maximum[1],maximum[2]}}};
}

bool Scene3dSession::centerSelectedInMaterial(qulonglong sourceRevision)
{
    if (!m_project || m_project->busy() || previewLocked() || surfaceEditing() || hasFurniture()
        || sourceRevision != m_revision || sourceRevision != m_project->revision()
        || m_selectedId.isEmpty() || !pointNode()) return false;
    const auto bounds = authorWorldBounds(m_selectedId);
    if (bounds.isEmpty()) return false;
    const auto low = bounds.value("min").toArray(), high = bounds.value("max").toArray();
    const auto materialLow = m_materialBounds.value("min").toArray(), materialHigh = m_materialBounds.value("max").toArray();
    std::array<double, 3> offset;
    for (int axis = 0; axis < 3; ++axis) {
        const auto target = materialLow[axis].toDouble()/2 + materialHigh[axis].toDouble()/2;
        const auto source = low[axis].toDouble()/2 + high[axis].toDouble()/2;
        offset[axis] = target - source;
        if (std::abs(offset[axis]) <= 16*std::numeric_limits<double>::epsilon()*std::max({1.,std::abs(target),std::abs(source)}))
            offset[axis] = 0;
    }
    const auto transform = translatedNodeTransform(m_selectedId, offset[0], offset[1], offset[2]);
    return !transform.isEmpty() && setLocalTransform(m_selectedId, sourceRevision, transform.toVariantList());
}

QVariantList Scene3dSession::selectedModelSize() const
{
    if (hasFurniture() || !m_nodeIndex.contains(m_selectedId)) return {};
    const auto &node = m_nodes[m_nodeIndex.value(m_selectedId)];
    if (node.geometryKind != "mesh" && node.geometryKind != "pointSet") return {};
    const auto low = node.bounds.value("min").toArray(), high = node.bounds.value("max").toArray();
    if (low.size() != 3 || high.size() != 3) return {};
    QVariantList size;
    for (int axis = 0; axis < 3; ++axis) {
        std::array<double, 3> direction{};
        direction[axis] = high[axis].toDouble()-low[axis].toDouble();
        auto ancestor = node.id;
        while (!ancestor.isEmpty()) {
            const auto matrix = m_authorTransforms.value(ancestor);
            const auto source = direction;
            for (int row = 0; row < 3; ++row) {
                direction[row] = 0;
                for (int column = 0; column < 3; ++column) direction[row] += matrix[column*4+row].toDouble()*source[column];
            }
            ancestor = m_nodes[m_nodeIndex.value(ancestor)].parentId;
        }
        const auto length = std::hypot(direction[0],direction[1],direction[2]);
        if (!std::isfinite(length)) return {};
        size.append(length);
    }
    return size;
}

bool Scene3dSession::setModelWidth(const QString &id, qulonglong sourceRevision, qreal width)
{
    if (!m_project || m_project->busy() || previewLocked() || surfaceEditing() || id != m_selectedId
        || sourceRevision != m_revision || sourceRevision != m_project->revision() || !std::isfinite(width) || width <= 0) return false;
    const auto size = selectedModelSize();
    if (size.size() != 3 || size[0].toDouble() <= 0) return false;
    const auto factor = width/size[0].toDouble();
    if (!std::isfinite(factor) || factor <= 0) return false;
    if (qFuzzyCompare(width,size[0].toDouble())) return true;
    const auto bounds = m_nodes[m_nodeIndex.value(id)].bounds;
    const auto low = bounds.value("min").toArray(), high = bounds.value("max").toArray();
    const auto original = m_authorTransforms.value(id);
    auto transform = original;
    // Scale around the geometry's center, preserving its position even when the
    // imported node's origin is elsewhere or its parent is rotated or mirrored.
    for (int row = 0; row < 3; ++row) {
        double center = 0;
        for (int column = 0; column < 3; ++column) {
            center += original[column*4+row].toDouble()*(low[column].toDouble()/2+high[column].toDouble()/2);
            transform[column*4+row] = original[column*4+row].toDouble()*factor;
        }
        transform[12+row] = original[12+row].toDouble()+(1-factor)*center;
    }
    return setLocalTransform(id,sourceRevision,transform.toVariantList());
}

void Scene3dSession::cancelNodeMove()
{
    if (!movingNode()) return;
    m_moveId.clear(); m_moveOffset = {};
    emit geometryChanged();
}

void Scene3dSession::applyMovePreview(QVector<SceneNode> &nodes) const
{
    if (!movingNode()) return;
    QMatrix4x4 offset;
    offset.translate(float(m_moveOffset.x()), float(m_moveOffset.y()), 0);
    for (auto &node : nodes) {
        auto ancestor = node.id;
        while (!ancestor.isEmpty() && ancestor != m_moveId)
            ancestor = m_nodes[m_nodeIndex.value(ancestor)].parentId;
        if (ancestor == m_moveId) node.world = offset * node.world;
    }
}

} // namespace cavo::scene3d
