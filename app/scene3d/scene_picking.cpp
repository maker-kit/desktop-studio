#include "app/scene3d/scene_picking.h"
#include <QVector4D>
#include <limits>
#include <cmath>

namespace cavo::scene3d {

bool sceneBounds(const RenderScene &scene, QVector3D &minimum, QVector3D &maximum)
{
    bool found = false;
    for (const auto &node : scene.nodes) {
        const auto mesh = scene.meshes.value(node.assetHash);
        if (!mesh) continue;
        for (int i = 0; i < 8; ++i) {
            const auto p = node.world.map(QVector3D(i & 1 ? mesh->maximum.x() : mesh->minimum.x(),
                i & 2 ? mesh->maximum.y() : mesh->minimum.y(), i & 4 ? mesh->maximum.z() : mesh->minimum.z()));
            if (!found) { minimum = maximum = p; found = true; }
            else for (int axis = 0; axis < 3; ++axis) {
                minimum[axis] = qMin(minimum[axis], p[axis]); maximum[axis] = qMax(maximum[axis], p[axis]);
            }
        }
    }
    return found;
}

QString pickMesh(const RenderScene &scene, const SceneCamera &camera, const QSize &viewport, const QPointF &position)
{
    if (viewport.isEmpty() || !QRectF(QPointF(), viewport).contains(position)) return {};
    bool valid = false;
    const auto inverse = (camera.projection(viewport) * camera.view()).inverted(&valid);
    if (!valid) return {};
    const auto x = float(2 * position.x() / viewport.width() - 1);
    const auto y = float(1 - 2 * position.y() / viewport.height());
    const auto start = (inverse * QVector4D(x, y, -1, 1)).toVector3DAffine();
    const auto end = (inverse * QVector4D(x, y, 1, 1)).toVector3DAffine();
    const auto direction = (end - start).normalized();
    float nearest = std::numeric_limits<float>::max();
    QString selected;
    for (const auto &node : scene.nodes) {
        const auto mesh = scene.meshes.value(node.assetHash);
        if (!mesh) continue;
        const auto local = node.world.inverted(&valid);
        if (!valid) continue;
        const auto origin = local.map(start), ray = local.mapVector(direction);
        for (qsizetype i = 0; i + 2 < mesh->indices.size(); i += 3) {
            const auto a = mesh->positions[mesh->indices[i]];
            const auto edge1 = mesh->positions[mesh->indices[i + 1]] - a;
            const auto edge2 = mesh->positions[mesh->indices[i + 2]] - a;
            const auto h = QVector3D::crossProduct(ray, edge2);
            const auto determinant = QVector3D::dotProduct(edge1, h);
            if (std::abs(determinant) < 1e-7f * edge1.length() * h.length()) continue;
            if (determinant == 0) continue;
            const auto offset = origin - a;
            const auto u = QVector3D::dotProduct(offset, h) / determinant;
            if (u < 0 || u > 1) continue;
            const auto q = QVector3D::crossProduct(offset, edge1);
            const auto v = QVector3D::dotProduct(ray, q) / determinant;
            if (v < 0 || u + v > 1) continue;
            const auto distance = QVector3D::dotProduct(edge2, q) / determinant;
            if (distance >= 0 && distance < nearest) { nearest = distance; selected = node.id; }
        }
    }
    return selected;
}

} // namespace cavo::scene3d
