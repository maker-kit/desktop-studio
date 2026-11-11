#include "app/scene3d/scene_renderer.h"
namespace cavo::scene3d {
std::unique_ptr<SceneRenderer> SceneRenderer::create(QString &error)
{
    error = QStringLiteral("当前环境不支持三维渲染");
    return {};
}
bool prepareSceneRendering() { return false; }
bool initializeSceneRendering(QQuickWindow *) { return false; }
void pumpSceneRendering() {}
void shutdownSceneRendering() {}
QSGTexture *wrapSceneFrame(const std::shared_ptr<SceneFrame> &, QQuickWindow *) { return nullptr; }
void trackSceneFrameRead(const std::shared_ptr<SceneFrame> &, QQuickWindow *) {}
} // namespace cavo::scene3d
