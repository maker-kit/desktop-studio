#include "app/scene3d/scene_geometry.h"
#include <QHash>

namespace cavo::scene3d {

project::MeshAssetPtr surfaceArtworkMesh(const QRectF &bounds)
{
    auto quad = std::make_shared<project::MeshAsset>();
    quad->minimum = {float(bounds.left()),float(bounds.top()),.1f};
    quad->maximum = {float(bounds.right()),float(bounds.bottom()),.1f};
    quad->positions = {{float(bounds.left()),float(bounds.top()),.1f}, {float(bounds.right()),float(bounds.top()),.1f},
        {float(bounds.left()),float(bounds.bottom()),.1f}, {float(bounds.right()),float(bounds.bottom()),.1f}};
    // artwork.mat disables Filament's default V flip: image row 0 is canvas minY.
    quad->textureCoordinates = {{0,0},{1,0},{0,1},{1,1}};
    quad->indices = {0,2,1,1,2,3};
    return quad;
}

project::MeshAssetPtr featureEdges(const project::MeshAsset &mesh)
{
    auto result = std::make_shared<project::MeshAsset>();
    static_assert(sizeof(QVector3D) == 3 * sizeof(float));
    result->minimum = mesh.minimum; result->maximum = mesh.maximum;
    QHash<QByteArray, quint32> vertices;
    QVector<quint32> welded;
    for (auto position : mesh.positions) {
        // UV seams and signed zero must not turn a shared edge into two boundaries.
        for (int axis = 0; axis < 3; ++axis) if (position[axis] == 0) position[axis] = 0;
        const QByteArray key(reinterpret_cast<const char *>(&position), sizeof(position));
        if (!vertices.contains(key)) {
            vertices.insert(key, result->positions.size());
            result->positions.append(position);
        }
        welded.append(vertices.value(key));
    }
    struct Edge { QVector3D normal; int count = 0; bool crease = false; };
    QHash<QPair<quint32, quint32>, Edge> edges;
    for (qsizetype i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const auto a = mesh.indices[i], b = mesh.indices[i + 1], c = mesh.indices[i + 2];
        const auto normal = QVector3D::crossProduct(mesh.positions[b] - mesh.positions[a],
                                                   mesh.positions[c] - mesh.positions[a]).normalized();
        if (normal.isNull()) continue;
        for (const auto pair : {qMakePair(a, b), qMakePair(b, c), qMakePair(c, a)}) {
            const auto first = welded[pair.first], second = welded[pair.second];
            auto &edge = edges[qMakePair(qMin(first, second), qMax(first, second))];
            if (!edge.count) edge.normal = normal;
            else edge.crease |= QVector3D::dotProduct(edge.normal, normal) < .9999f;
            ++edge.count;
        }
    }
    for (auto it = edges.cbegin(); it != edges.cend(); ++it)
        if (it->count == 1 || it->crease) result->indices << it.key().first << it.key().second;
    return result;
}

project::MeshAssetPtr boundsBox(const QVector3D &minimum, const QVector3D &maximum, bool edges)
{
    auto result = std::make_shared<project::MeshAsset>();
    result->minimum = minimum; result->maximum = maximum;
    for (int corner = 0; corner < 8; ++corner)
        result->positions.append({corner & 1 ? maximum.x() : minimum.x(),
            corner & 2 ? maximum.y() : minimum.y(), corner & 4 ? maximum.z() : minimum.z()});
    result->indices = edges ? QVector<quint32>{0,1,1,3,3,2,2,0,4,5,5,7,7,6,6,4,0,4,1,5,2,6,3,7}
        : QVector<quint32>{0,2,1,1,2,3,4,5,6,5,7,6,0,1,4,1,5,4,2,6,3,3,6,7,0,4,2,2,4,6,1,3,5,3,7,5};
    return result;
}

QVector3D mainFaceNormal(const project::MeshAsset &mesh)
{
    QVector3D area;
    for (qsizetype i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const auto normal = QVector3D::crossProduct(mesh.positions[mesh.indices[i + 1]] - mesh.positions[mesh.indices[i]],
                                                   mesh.positions[mesh.indices[i + 2]] - mesh.positions[mesh.indices[i]]);
        for (int axis = 0; axis < 3; ++axis) area[axis] += qAbs(normal[axis]);
    }
    QVector3D normal;
    normal[area.x() >= area.y() && area.x() >= area.z() ? 0 : area.y() >= area.z() ? 1 : 2] = 1;
    return normal;
}
} // namespace cavo::scene3d
