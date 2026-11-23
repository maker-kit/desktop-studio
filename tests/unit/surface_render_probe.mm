// Numerical readback of our production Filament renderer. No QQuickWindow,
// screen capture or image files: assertions consume offscreen GPU pixels only.
#import <Metal/Metal.h>
#include "app/scene3d/scene_renderer.h"
#include <QElapsedTimer>
#include <QTest>

QImage renderSurfacePixels(const cavo::scene3d::RenderScene &scene,
                          const cavo::scene3d::SceneCamera &camera, const QSize &size, QString &error)
{
    using namespace cavo::scene3d;
    if (!prepareSceneRendering()) { error = "Metal unavailable"; return {}; }
    auto renderer = SceneRenderer::create(error);
    if (!renderer) return {};
    renderer->synchronize(scene);
    if (!renderer->render(camera, size, Qt::white, 1, {})) { error = "Render submission failed"; return {}; }
    std::shared_ptr<SceneFrame> frame;
    QElapsedTimer timer; timer.start();
    while (!(frame = renderer->completed(1)) && timer.elapsed() < 5000) {
        pumpSceneRendering(); QTest::qWait(5);
    }
    if (!frame) { error = "Render completion timed out"; return {}; }
    id<MTLTexture> texture = (__bridge id<MTLTexture>)frame->texture.get();
    const auto stride = (size.width() * 4 + 255) & ~255;
    id<MTLBuffer> buffer = [texture.device newBufferWithLength:stride * size.height() options:MTLResourceStorageModeShared];
    id<MTLCommandQueue> queue = [texture.device newCommandQueue];
    id<MTLCommandBuffer> command = [queue commandBuffer];
    id<MTLBlitCommandEncoder> encoder = [command blitCommandEncoder];
    [encoder copyFromTexture:texture sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
        sourceSize:MTLSizeMake(size.width(),size.height(),1) toBuffer:buffer destinationOffset:0
        destinationBytesPerRow:stride destinationBytesPerImage:stride * size.height()];
    [encoder endEncoding]; [command commit]; [command waitUntilCompleted];
    if (command.status == MTLCommandBufferStatusError) { error = "GPU readback failed"; return {}; }
    return QImage(static_cast<const uchar *>(buffer.contents),size.width(),size.height(),stride,QImage::Format_RGBA8888).copy();
}
