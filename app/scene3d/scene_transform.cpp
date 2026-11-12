#include "app/scene3d/scene3d_session.h"
#include "app/project/project_session.h"

#include <array>
#include <cmath>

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
    m_moveTransform = m_authorTransforms.value(id);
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
    auto transform = m_moveTransform;
    std::array<double, 3> offset{m_moveOffset.x(), m_moveOffset.y(), 0};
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
    cancelNodeMove();
    return valid && setLocalTransform(id, revision, transform.toVariantList());
}

void Scene3dSession::cancelNodeMove()
{
    if (!movingNode()) return;
    m_moveId.clear(); m_moveTransform = {}; m_moveOffset = {};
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
