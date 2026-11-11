#pragma once
#include "app/scene3d/scene_renderer.h"

namespace cavo::scene3d {
QString pickMesh(const RenderScene &scene, const SceneCamera &camera, const QSize &viewport, const QPointF &position);
bool sceneBounds(const RenderScene &scene, QVector3D &minimum, QVector3D &maximum);
} // namespace cavo::scene3d
