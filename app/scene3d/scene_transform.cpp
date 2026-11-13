#include "app/scene3d/scene3d_session.h"
#include "app/project/project_session.h"

#include <array>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace cavo::scene3d {
namespace {

using Vector = std::array<double, 3>;
using Basis = std::array<Vector, 3>;

double dot(const Vector &a, const Vector &b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
Vector cross(const Vector &a, const Vector &b)
{
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
bool normalize(Vector &vector)
{
    const auto length = std::hypot(vector[0],vector[1],vector[2]);
    if (!std::isfinite(length) || length <= 0) return false;
    for (auto &value : vector) value /= length;
    return true;
}

bool rotationBasis(const QJsonArray &matrix, Basis &basis)
{
    if (matrix.size() != 16) return false;
    basis[0] = {matrix[0].toDouble(),matrix[1].toDouble(),matrix[2].toDouble()};
    const Vector second{matrix[4].toDouble(),matrix[5].toDouble(),matrix[6].toDouble()};
    basis[2] = cross(basis[0],second);
    if (!normalize(basis[0]) || !normalize(basis[2])) return false;
    basis[1] = cross(basis[2],basis[0]);
    return normalize(basis[1]);
}

Basis eulerBasis(double x, double y, double z)
{
    const auto radians = std::numbers::pi/180;
    const auto sx=std::sin(x*radians), cx=std::cos(x*radians);
    const auto sy=std::sin(y*radians), cy=std::cos(y*radians);
    const auto sz=std::sin(z*radians), cz=std::cos(z*radians);
    return {{{cz*cy,sz*cy,-sy}, {cz*sy*sx-sz*cx,sz*sy*sx+cz*cx,cy*sx},
             {cz*sy*cx+sz*sx,sz*sy*cx-cz*sx,cy*cx}}};
}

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
    if (m_selectedId.isEmpty() || (!pointNode() && !canSampleMesh())) return false;
    const auto low = m_materialBounds.value("min").toArray(), high = m_materialBounds.value("max").toArray();
    return setModelCenter(m_selectedId,sourceRevision,0,0,(high[2].toDouble()-low[2].toDouble())/2);
}

QVariantList Scene3dSession::selectedModelCenter() const
{
    if (selectedModelSize().isEmpty()) return {};
    const auto bounds = authorWorldBounds(m_selectedId);
    if (bounds.isEmpty()) return {};
    const auto low = bounds.value("min").toArray(), high = bounds.value("max").toArray();
    Vector origin{};
    if (pointNode()) {
        const auto materialLow = m_materialBounds.value("min").toArray(), materialHigh = m_materialBounds.value("max").toArray();
        origin = {materialLow[0].toDouble()/2+materialHigh[0].toDouble()/2,
                  materialLow[1].toDouble()/2+materialHigh[1].toDouble()/2,materialLow[2].toDouble()};
    }
    QVariantList center;
    for (int axis=0;axis<3;++axis) {
        const auto world = low[axis].toDouble()/2+high[axis].toDouble()/2;
        const auto value = world-origin[axis];
        const auto tolerance = 16*std::numeric_limits<double>::epsilon()*std::max({1.,std::abs(world),std::abs(origin[axis])});
        center.append(std::abs(value) <= tolerance ? 0. : value);
    }
    return center;
}

bool Scene3dSession::setModelCenter(const QString &id, qulonglong sourceRevision, qreal x, qreal y, qreal z)
{
    if (!m_project || m_project->busy() || previewLocked() || surfaceEditing() || hasFurniture()
        || sourceRevision != m_revision || sourceRevision != m_project->revision()
        || id != m_selectedId || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return false;
    const auto center = selectedModelCenter();
    if (center.size() != 3) return false;
    const auto bounds = authorWorldBounds(id);
    const auto low = bounds.value("min").toArray(), high = bounds.value("max").toArray();
    const Vector target{x,y,z};
    Vector offset;
    for (int axis = 0; axis < 3; ++axis) {
        const auto source = center[axis].toDouble();
        offset[axis] = target[axis] - source;
        if (std::abs(offset[axis]) <= 16*std::numeric_limits<double>::epsilon()*std::max({1.,std::abs(target[axis]),std::abs(source),
                std::abs(low[axis].toDouble()),std::abs(high[axis].toDouble())}))
            offset[axis] = 0;
    }
    const auto transform = translatedNodeTransform(id,offset[0],offset[1],offset[2]);
    return !transform.isEmpty() && setLocalTransform(id,sourceRevision,transform.toVariantList());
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

QVariantList Scene3dSession::selectedModelRotation() const
{
    if (selectedModelSize().isEmpty()) return {};
    Basis basis;
    if (!rotationBasis(m_authorTransforms.value(m_selectedId),basis)) return {};
    const auto y = std::asin(std::clamp(-basis[0][2],-1.,1.));
    const auto singular = std::abs(std::cos(y)) < 1e-8;
    const auto x = singular ? std::atan2(-basis[2][1],basis[1][1]) : std::atan2(basis[1][2],basis[2][2]);
    const auto z = singular ? 0. : std::atan2(basis[0][1],basis[0][0]);
    QVariantList angles;
    for (const auto angle : {x,y,z}) {
        const auto degrees = angle*180/std::numbers::pi;
        angles.append(std::abs(degrees) < 1e-10 ? 0. : degrees);
    }
    return angles;
}

bool Scene3dSession::setModelRotation(const QString &id, qulonglong sourceRevision, qreal x, qreal y, qreal z)
{
    if (!m_project || m_project->busy() || previewLocked() || surfaceEditing() || id != m_selectedId
        || sourceRevision != m_revision || sourceRevision != m_project->revision() || selectedModelSize().isEmpty()) return false;
    for (const auto angle : {x,y,z}) if (!std::isfinite(angle) || angle < -180 || angle > 180) return false;
    const auto original = m_authorTransforms.value(id);
    Basis before;
    if (!rotationBasis(original,before)) return false;
    const auto after = eulerBasis(x,y,z);
    double difference = 0;
    for (int column=0;column<3;++column)
        for (int row=0;row<3;++row) difference = std::max(difference,std::abs(before[column][row]-after[column][row]));
    if (difference < 1e-12) return true;
    auto transform = original;
    // Keep the residual scale, shear and reflection; replace only the proper
    // rotation basis (Rz * Ry * Rx) and rotate around the geometry center.
    for (int column=0;column<3;++column) {
        const Vector source{original[column*4].toDouble(),original[column*4+1].toDouble(),original[column*4+2].toDouble()};
        const Vector residual{dot(before[0],source),dot(before[1],source),dot(before[2],source)};
        for (int row=0;row<3;++row)
            transform[column*4+row] = after[0][row]*residual[0]+after[1][row]*residual[1]+after[2][row]*residual[2];
    }
    const auto bounds = m_nodes[m_nodeIndex.value(id)].bounds;
    const auto low = bounds.value("min").toArray(), high = bounds.value("max").toArray();
    for (int row=0;row<3;++row) {
        auto position = original[12+row].toDouble();
        for (int column=0;column<3;++column)
            position += (original[column*4+row].toDouble()-transform[column*4+row].toDouble())
                *(low[column].toDouble()/2+high[column].toDouble()/2);
        transform[12+row] = position;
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
