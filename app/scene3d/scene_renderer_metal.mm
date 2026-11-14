#import <Metal/Metal.h>
#include "app/scene3d/scene_renderer.h"
#include "app/scene3d/scene_geometry.h"
#include <backend/platforms/PlatformMetal.h>
#include <backend/platforms/PlatformMetal-ObjC.h>
#include <filament/Engine.h>
#include <filament/Camera.h>
#include <filament/IndexBuffer.h>
#include <filament/Material.h>
#include <filament/MaterialInstance.h>
#include <filament/RenderableManager.h>
#include <filament/Renderer.h>
#include <filament/RenderTarget.h>
#include <filament/Scene.h>
#include <filament/SwapChain.h>
#include <filament/Texture.h>
#include <filament/TextureSampler.h>
#include <filament/TransformManager.h>
#include <filament/VertexBuffer.h>
#include <filament/View.h>
#include <filament/Viewport.h>
#include <utils/EntityManager.h>
#include <QGuiApplication>
#include <QFile>
#include <QQuickWindow>
#include <QQuickGraphicsDevice>
#include <QSGRendererInterface>
#include <QtQuick/qsgtexture_platform.h>
#include <QSet>
#include <array>
#include <numeric>
#include <limits>
#include <cmath>

namespace cavo::scene3d {
namespace {
using namespace filament;

struct Runtime {
    backend::PlatformMetal platform;
    backend::MetalDevice device;
    backend::MetalCommandQueue queue;
    Engine *engine = nullptr;
    ~Runtime() { if (engine) Engine::destroy(&engine); }
};
std::unique_ptr<Runtime> runtime;

math::mat4f matrix(const QMatrix4x4 &m)
{
    return {math::float4{m(0,0),m(1,0),m(2,0),m(3,0)}, math::float4{m(0,1),m(1,1),m(2,1),m(3,1)},
            math::float4{m(0,2),m(1,2),m(2,2),m(3,2)}, math::float4{m(0,3),m(1,3),m(2,3),m(3,3)}};
}

std::shared_ptr<void> retained(id<MTLTexture> texture)
{
    return {const_cast<void *>(CFBridgingRetain(texture)), [](void *object) { if (object) CFRelease(object); }};
}

math::float4 color(const QColor &value)
{
    return {float(value.redF()), float(value.greenF()), float(value.blueF()), float(value.alphaF())};
}
math::float4 overBackground(const QColor &value, const QColor &background, float opacity)
{
    const auto foreground = color(value), base = color(background);
    return {foreground.r * opacity + base.r * (1 - opacity), foreground.g * opacity + base.g * (1 - opacity),
        foreground.b * opacity + base.b * (1 - opacity), 1};
}

class MetalSceneRenderer final : public SceneRenderer {
    struct Mesh {
        VertexBuffer *vertices = nullptr;
        IndexBuffer *indices = nullptr;
        Texture *texture = nullptr;
        Box bounds;
        QVector3D faceNormal = {0, 0, 1};
        RenderableManager::PrimitiveType topology = RenderableManager::PrimitiveType::TRIANGLES;
    };
    struct Instance {
        utils::Entity entity;
        MaterialInstance *material = nullptr;
        QString hash;
        bool points = false;
    };
    struct Frame final : SceneFrame {
        Texture *color = nullptr, *depth = nullptr;
        RenderTarget *target = nullptr;
    };
    Engine &engine;
    Renderer *renderer;
    View *view;
    Scene *scene;
    SwapChain *swapchain;
    utils::Entity cameraEntity;
    Camera *camera;
    Material *material, *pointMaterial, *glassMaterial, *artworkMaterial;
    QHash<QString, Mesh> meshes;
    QHash<QString, Instance> instances;
    std::array<std::shared_ptr<Frame>, 3> frames;

    void destroyInstance(const Instance &instance) {
        scene->remove(instance.entity);
        engine.destroy(instance.entity); engine.destroy(instance.material);
        utils::EntityManager::get().destroy(instance.entity);
    }
    void destroyTarget(Frame &frame) {
        if (!frame.target) return;
        engine.destroy(frame.target); engine.destroy(frame.color); engine.destroy(frame.depth);
        frame.target = nullptr; frame.color = frame.depth = nullptr;
    }
    Mesh upload(project::MeshAssetPtr asset, const QImage &image) {
        static_assert(sizeof(QVector3D) == sizeof(float) * 3);
        Mesh mesh;
        mesh.faceNormal = mainFaceNormal(*asset);
        VertexBuffer::Builder builder;
        builder.vertexCount(asset->positions.size()).bufferCount(image.isNull() ? 1 : 2)
            .attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT3, 0, sizeof(QVector3D));
        if (!image.isNull()) builder.attribute(VertexAttribute::UV0, 1, VertexBuffer::AttributeType::FLOAT2, 0, sizeof(QVector2D));
        mesh.vertices = builder.build(engine);
        mesh.indices = IndexBuffer::Builder().indexCount(asset->indices.size()).bufferType(IndexBuffer::IndexType::UINT).build(engine);
        const auto release = [](void *, size_t, void *owner) { delete static_cast<project::MeshAssetPtr *>(owner); };
        mesh.vertices->setBufferAt(engine, 0, VertexBuffer::BufferDescriptor(asset->positions.constData(),
            asset->positions.size() * sizeof(QVector3D), release, new project::MeshAssetPtr(asset)));
        if (!image.isNull()) {
            mesh.vertices->setBufferAt(engine, 1, VertexBuffer::BufferDescriptor(asset->textureCoordinates.constData(),
                asset->textureCoordinates.size()*sizeof(QVector2D), release, new project::MeshAssetPtr(asset)));
            mesh.texture = Texture::Builder().width(image.width()).height(image.height()).levels(1)
                .sampler(Texture::Sampler::SAMPLER_2D).format(Texture::InternalFormat::SRGB8_A8).build(engine);
            auto *pixels = new QImage(image.convertToFormat(QImage::Format_RGBA8888));
            mesh.texture->setImage(engine, 0, Texture::PixelBufferDescriptor(pixels->constBits(), pixels->sizeInBytes(),
                backend::PixelDataFormat::RGBA, backend::PixelDataType::UBYTE,
                [](void *,size_t,void *owner) { delete static_cast<QImage *>(owner); }, pixels));
        }
        mesh.indices->setBuffer(engine, IndexBuffer::BufferDescriptor(asset->indices.constData(),
            asset->indices.size() * sizeof(quint32), release, new project::MeshAssetPtr(asset)));
        const auto center = asset->minimum / 2 + asset->maximum / 2;
        const auto half = (asset->maximum - asset->minimum) / 2;
        mesh.bounds = {{center.x(), center.y(), center.z()},
            {qMax(half.x(), .00001f), qMax(half.y(), .00001f), qMax(half.z(), .00001f)}};
        return mesh;
    }
    Mesh upload(project::PointAssetPtr asset) {
        Mesh mesh;
        mesh.topology = RenderableManager::PrimitiveType::POINTS;
        mesh.vertices = VertexBuffer::Builder().vertexCount(asset->positions.size()).bufferCount(1)
            .attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT3, 0, sizeof(QVector3D)).build(engine);
        mesh.indices = IndexBuffer::Builder().indexCount(asset->positions.size()).bufferType(IndexBuffer::IndexType::UINT).build(engine);
        const auto release = [](void *, size_t, void *owner) { delete static_cast<project::PointAssetPtr *>(owner); };
        mesh.vertices->setBufferAt(engine, 0, VertexBuffer::BufferDescriptor(asset->positions.constData(),
            asset->positions.size() * sizeof(QVector3D), release, new project::PointAssetPtr(asset)));
        auto indices = std::make_unique<QVector<quint32>>(asset->positions.size());
        std::iota(indices->begin(), indices->end(), 0u);
        const auto data = indices->constData();
        const auto bytes = indices->size() * sizeof(quint32);
        mesh.indices->setBuffer(engine, IndexBuffer::BufferDescriptor(data, bytes,
            [](void *, size_t, void *owner) { delete static_cast<QVector<quint32> *>(owner); }, indices.release()));
        const auto center = asset->minimum / 2 + asset->maximum / 2;
        const auto half = (asset->maximum - asset->minimum) / 2;
        mesh.bounds = {{center.x(), center.y(), center.z()},
            {qMax(half.x(), .00001f), qMax(half.y(), .00001f), qMax(half.z(), .00001f)}};
        return mesh;
    }

public:
    explicit MetalSceneRenderer(Material *material, Material *pointMaterial, Material *glassMaterial, Material *artworkMaterial)
        : engine(*runtime->engine), material(material), pointMaterial(pointMaterial), glassMaterial(glassMaterial), artworkMaterial(artworkMaterial) {
        renderer = engine.createRenderer(); view = engine.createView(); scene = engine.createScene();
        cameraEntity = utils::EntityManager::get().create(); camera = engine.createCamera(cameraEntity);
        view->setScene(scene); view->setCamera(camera); view->setPostProcessingEnabled(false);
        swapchain = engine.createSwapChain(1u, 1u);
        for (auto &frame : frames) frame = std::make_shared<Frame>();
    }
    ~MetalSceneRenderer() override {
        swapchain->setFrameCompletedCallback();
        engine.destroy(view);
        for (const auto &instance : instances) destroyInstance(instance);
        for (const auto &mesh : meshes) { engine.destroy(mesh.vertices); engine.destroy(mesh.indices); if (mesh.texture) engine.destroy(mesh.texture); }
        for (const auto &frame : frames) destroyTarget(*frame);
        engine.destroy(material); engine.destroy(pointMaterial); engine.destroy(glassMaterial); engine.destroy(artworkMaterial); engine.destroyCameraComponent(cameraEntity);
        utils::EntityManager::get().destroy(cameraEntity);
        engine.destroy(scene); engine.destroy(renderer); engine.destroy(swapchain);
    }
    void synchronize(const RenderScene &snapshot) override {
        QSet<QString> ids, hashes;
        for (const auto &node : snapshot.nodes) {
            const auto asset = snapshot.meshes.value(node.assetHash);
            const auto points = snapshot.points.value(node.assetHash);
            const bool lines = node.geometryKind == "materialEdges" || node.geometryKind == "selectionEdges";
            if (!asset && !points) continue;
            const auto instanceId = node.geometryKind == "materialVolume" ? QStringLiteral("material-volume")
                : node.geometryKind == "materialEdges" ? QStringLiteral("material-edges") : QStringLiteral("node:") + node.id;
            ids.insert(instanceId); hashes.insert(node.assetHash);
            if (!meshes.contains(node.assetHash)) {
                auto geometry = asset ? upload(asset, snapshot.textures.value(node.assetHash)) : upload(points);
                if (lines) geometry.topology = RenderableManager::PrimitiveType::LINES;
                meshes.insert(node.assetHash, geometry);
            }
            auto old = instances.find(instanceId);
            if (old != instances.end() && old->hash != node.assetHash) { destroyInstance(*old); instances.erase(old); }
            if (!instances.contains(instanceId)) {
                const auto mesh = meshes.value(node.assetHash);
                Instance instance{utils::EntityManager::get().create(), (node.geometryKind == "surfaceArtwork" ? artworkMaterial : node.geometryKind == "materialVolume" ? glassMaterial : points || lines ? pointMaterial : material)->createInstance(), node.assetHash, bool(points)};
                if (mesh.texture) instance.material->setParameter("artwork", mesh.texture,
                    TextureSampler(TextureSampler::MinFilter::LINEAR, TextureSampler::MagFilter::LINEAR, TextureSampler::WrapMode::CLAMP_TO_EDGE));
                RenderableManager::Builder(1).boundingBox(mesh.bounds).material(0, instance.material)
                    .geometry(0, mesh.topology, mesh.vertices, mesh.indices)
                    .priority(node.geometryKind == "selectionEdges" ? 7 : 4)
                    .culling(false).build(engine, instance.entity);
                scene->addEntity(instance.entity); instances.insert(instanceId, instance);
            }
            const auto instance = instances.value(instanceId);
            if (node.geometryKind != "surfaceArtwork") instance.material->setParameter("color", node.geometryKind == "materialVolume" ? color(snapshot.accentColor)
                : lines ? overBackground(snapshot.accentColor, snapshot.backgroundColor, node.geometryKind == "selectionEdges" ? 1.f : .4f)
                : points ? overBackground(snapshot.pointPreview ? snapshot.accentColor : snapshot.foregroundColor,
                    snapshot.backgroundColor, snapshot.pointPreview ? .85f : .525f)
                : color(QColor(snapshot.darkMode ? "#BC9871" : "#DBBD93")));
            if (asset && !lines && node.geometryKind != "surfaceArtwork" && node.geometryKind != "materialVolume") {
                const auto normal = node.world.inverted().transposed().mapVector(meshes.value(node.assetHash).faceNormal).normalized();
                instance.material->setParameter("faceNormal", math::float3{normal.x(), normal.y(), normal.z()});
                instance.material->setParameter("sideColor", color(QColor(snapshot.darkMode ? "#997651" : "#BC956B")));
            }
            if (points || lines)
                instance.material->setParameter("sliceHeight", float(points && snapshot.pointPreview && snapshot.sliceEnabled
                    ? snapshot.sliceHeight : std::numeric_limits<float>::max()));
            if (points) {
                const auto mesh = meshes.value(node.assetHash);
                auto &renderables = engine.getRenderableManager();
                renderables.setGeometryAt(renderables.getInstance(instance.entity), 0, mesh.topology, mesh.vertices, mesh.indices,
                    0, snapshot.pointPreview ? size_t(std::floor(points->positions.size() * snapshot.progress)) : points->positions.size());
            }
            auto &transforms = engine.getTransformManager();
            const auto transform = transforms.getInstance(instance.entity);
            if (transform) transforms.setTransform(transform, matrix(node.world));
            else transforms.create(instance.entity, {}, matrix(node.world));
        }
        for (auto it = instances.begin(); it != instances.end(); ) {
            if (!ids.contains(it.key())) { destroyInstance(*it); it = instances.erase(it); } else ++it;
        }
        for (auto it = meshes.begin(); it != meshes.end(); ) {
            if (!hashes.contains(it.key())) { engine.destroy(it->vertices); engine.destroy(it->indices); if (it->texture) engine.destroy(it->texture); it = meshes.erase(it); } else ++it;
        }
    }
    bool render(const SceneCamera &position, const QSize &size, const QColor &background,
                quint64 generation, const std::shared_ptr<SceneFrame> &published, qreal pixelScale) override {
        if (size.isEmpty()) return false;
        std::shared_ptr<Frame> frame;
        for (const auto &candidate : frames)
            if (candidate->reusable(published.get())) { frame = candidate; break; }
        if (!frame) return false;
        for (const auto &instance : instances)
            if (instance.points) instance.material->setParameter("pointSize", float(2.1 * pixelScale));
        if (frame->size != size) {
            destroyTarget(*frame);
            auto *descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                width:size.width() height:size.height() mipmapped:NO];
            descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
            descriptor.storageMode = MTLStorageModePrivate;
            id<MTLTexture> texture = [runtime->device.device newTextureWithDescriptor:descriptor];
            if (!texture) return false;
            frame->texture = retained(texture);
            // Filament 1.80.0 consumes the retained native reference passed to Texture::import.
            frame->color = Texture::Builder().width(size.width()).height(size.height()).levels(1).format(Texture::InternalFormat::RGBA8)
                .usage(Texture::Usage::COLOR_ATTACHMENT | Texture::Usage::SAMPLEABLE)
                .import(reinterpret_cast<intptr_t>(CFBridgingRetain(texture))).build(engine);
            frame->depth = Texture::Builder().width(size.width()).height(size.height()).levels(1).format(Texture::InternalFormat::DEPTH24)
                .usage(Texture::Usage::DEPTH_ATTACHMENT).build(engine);
            frame->target = RenderTarget::Builder().samples(4).texture(RenderTarget::AttachmentPoint::COLOR, frame->color)
                .texture(RenderTarget::AttachmentPoint::DEPTH, frame->depth).build(engine);
            frame->size = size;
        }
        view->setRenderTarget(frame->target);
        view->setViewport({0, 0, uint32_t(size.width()), uint32_t(size.height())});
        camera->setModelMatrix(matrix(position.view().inverted()));
        const auto planes = position.clippingPlanes();
        camera->setCustomProjection(math::mat4(matrix(position.projection(size))), planes.first, planes.second);
        Renderer::ClearOptions clear;
        clear.clear = true; clear.clearColor = {float(background.redF()), float(background.greenF()), float(background.blueF()), 1};
        renderer->setClearOptions(clear);
        frame->generation = generation; frame->submitted = true; frame->ready = false;
        swapchain->setFrameCompletedCallback(nullptr, [frame](SwapChain *) { frame->ready = true; });
        if (!renderer->beginFrame(swapchain)) { frame->submitted = false; return false; }
        renderer->render(view); renderer->endFrame(); engine.flush();
        return true;
    }
    std::shared_ptr<SceneFrame> completed(quint64 minimumGeneration) override {
        std::shared_ptr<SceneFrame> newest;
        for (const auto &frame : frames)
            if (frame->submitted && frame->ready && frame->generation >= minimumGeneration
                && (!newest || frame->generation > newest->generation)) newest = frame;
        return newest;
    }
    bool inFlight() const override {
        for (const auto &frame : frames) if (frame->submitted && !frame->ready) return true;
        return false;
    }
};
}

bool prepareSceneRendering()
{
    if (QGuiApplication::platformName() != QStringLiteral("cocoa")
        || QQuickWindow::graphicsApi() == QSGRendererInterface::Software) return false;
    if (!runtime) {
        auto next = std::make_unique<Runtime>();
        if (!next->platform.initialize()) return false;
        next->platform.createDevice(next->device); next->platform.createCommandQueue(next->device, next->queue);
        next->engine = Engine::create(Engine::Backend::METAL, &next->platform);
        if (!next->engine) return false;
        runtime = std::move(next);
    }
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Metal);
    return true;
}
bool initializeSceneRendering(QQuickWindow *window)
{
    if (!runtime || !window || window->isSceneGraphInitialized()) return false;
    id<MTLCommandQueue> queue = [runtime->device.device newCommandQueue];
    window->setGraphicsDevice(QQuickGraphicsDevice::fromDeviceAndCommandQueue(
        (MTLDevice *)runtime->device.device, (MTLCommandQueue *)queue));
    QObject::connect(window, &QObject::destroyed, [queue] { (void)queue; });
    return true;
}
void shutdownSceneRendering() { runtime.reset(); }
void pumpSceneRendering() { if (runtime) runtime->engine->pumpMessageQueues(); }
std::unique_ptr<SceneRenderer> SceneRenderer::create(QString &error)
{
    if (!runtime) { error = QStringLiteral("当前环境不支持三维渲染"); return {}; }
    QFile package(QStringLiteral(":/scene3d/surface.filamat"));
    if (!package.open(QIODevice::ReadOnly)) { error = QStringLiteral("三维材质资源无法读取"); return {}; }
    const auto bytes = package.readAll();
    auto *material = filament::Material::Builder().package(bytes.constData(), bytes.size()).build(*runtime->engine);
    if (!material) { error = QStringLiteral("三维材质资源无效"); return {}; }
    QFile pointPackage(QStringLiteral(":/scene3d/points.filamat"));
    if (!pointPackage.open(QIODevice::ReadOnly)) {
        runtime->engine->destroy(material); error = QStringLiteral("点材质资源无法读取"); return {};
    }
    const auto pointBytes = pointPackage.readAll();
    auto *pointMaterial = filament::Material::Builder().package(pointBytes.constData(), pointBytes.size()).build(*runtime->engine);
    if (!pointMaterial) { runtime->engine->destroy(material); error = QStringLiteral("点材质资源无效"); return {}; }
    QFile glassPackage(QStringLiteral(":/scene3d/glass.filamat"));
    auto cleanup = [&] { runtime->engine->destroy(material); runtime->engine->destroy(pointMaterial); };
    if (!glassPackage.open(QIODevice::ReadOnly)) { cleanup(); error = QStringLiteral("玻璃材质资源无法读取"); return {}; }
    const auto glassBytes = glassPackage.readAll();
    auto *glassMaterial = filament::Material::Builder().package(glassBytes.constData(), glassBytes.size()).build(*runtime->engine);
    if (!glassMaterial) { cleanup(); error = QStringLiteral("玻璃材质资源无效"); return {}; }
    QFile artworkPackage(QStringLiteral(":/scene3d/artwork.filamat"));
    auto cleanupAll = [&] { cleanup(); runtime->engine->destroy(glassMaterial); };
    if (!artworkPackage.open(QIODevice::ReadOnly)) { cleanupAll(); error = QStringLiteral("表面内容材质资源无法读取"); return {}; }
    const auto artworkBytes = artworkPackage.readAll();
    auto *artworkMaterial = filament::Material::Builder().package(artworkBytes.constData(), artworkBytes.size()).build(*runtime->engine);
    if (!artworkMaterial) { cleanupAll(); error = QStringLiteral("表面内容材质资源无效"); return {}; }
    return std::make_unique<MetalSceneRenderer>(material, pointMaterial, glassMaterial, artworkMaterial);
}
QSGTexture *wrapSceneFrame(const std::shared_ptr<SceneFrame> &frame, QQuickWindow *window)
{
    if (!frame || !frame->texture || window->rendererInterface()->graphicsApi() != QSGRendererInterface::Metal) return nullptr;
    auto texture = (__bridge id<MTLTexture>)frame->texture.get();
    const auto device = window->rendererInterface()->getResource(window, QSGRendererInterface::DeviceResource);
    if (device != (__bridge void *)texture.device) return nullptr;
    return QNativeInterface::QSGMetalTexture::fromNative(texture, window, frame->size);
}
void trackSceneFrameRead(const std::shared_ptr<SceneFrame> &frame, QQuickWindow *window)
{
    if (!frame) return;
    auto *interface = window->rendererInterface();
    id<MTLCommandBuffer> buffer = (__bridge id<MTLCommandBuffer>)interface->getResource(window, QSGRendererInterface::CommandListResource);
    if (!buffer) return;
    const auto held = frame;
    ++held->gpuReaders;
    [buffer addCompletedHandler:^(id<MTLCommandBuffer>) { --held->gpuReaders; }];
}
} // namespace cavo::scene3d
