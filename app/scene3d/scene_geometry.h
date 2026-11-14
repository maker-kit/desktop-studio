#pragma once

#include "app/project/geometry_asset.h"

namespace cavo::scene3d {
project::MeshAssetPtr featureEdges(const project::MeshAsset &mesh);
project::MeshAssetPtr boundsBox(const QVector3D &minimum, const QVector3D &maximum, bool edges);
QVector3D mainFaceNormal(const project::MeshAsset &mesh);
} // namespace cavo::scene3d
