#pragma once

#include "app/scene3d/scene3d_session.h"
#include "app/scene3d/scene_camera.h"
#include <QColor>
#include <QSize>
#include <atomic>
#include <memory>

class QQuickWindow;
class QSGTexture;

namespace cavo::scene3d {

struct SceneFrame {
    std::shared_ptr<void> texture;
    QSize size;
    quint64 generation = 0;
    bool submitted = false;
    std::atomic<int> sceneGraphUsers{0}, gpuReaders{0};
    std::atomic<bool> ready{false};
    bool reusable(const SceneFrame *published) const {
        return this != published && (!submitted || ready.load()) && sceneGraphUsers == 0 && gpuReaders == 0;
    }
};

struct RenderScene {
    QVector<SceneNode> nodes;
    QHash<QString, project::MeshAssetPtr> meshes;
    QHash<QString, project::PointAssetPtr> points;
    QHash<QString, QImage> textures;
    QString selectedId;
    QColor accentColor = QColor("#087E8B"), foregroundColor = QColor("#202733");
    QColor backgroundColor = QColor("#F1F3F6");
    bool darkMode = false;
    bool pointPreview = false;
    qreal progress = 1;
    qreal sliceHeight = 0;
    bool sliceEnabled = false;
};

class SceneRenderer {
public:
    virtual ~SceneRenderer() = default;
    virtual void synchronize(const RenderScene &scene) = 0;
    virtual bool render(const SceneCamera &camera, const QSize &size, const QColor &background,
                        quint64 generation, const std::shared_ptr<SceneFrame> &published,
                        qreal pixelScale = 1) = 0;
    // Return the newest completed request within the current context boundary.
    virtual std::shared_ptr<SceneFrame> completed(quint64 minimumGeneration) = 0;
    virtual bool inFlight() const = 0;
    static std::unique_ptr<SceneRenderer> create(QString &error);
};

bool prepareSceneRendering();
bool initializeSceneRendering(QQuickWindow *window);
void pumpSceneRendering();
void shutdownSceneRendering();
QSGTexture *wrapSceneFrame(const std::shared_ptr<SceneFrame> &frame, QQuickWindow *window);
void trackSceneFrameRead(const std::shared_ptr<SceneFrame> &frame, QQuickWindow *window);

} // namespace cavo::scene3d
