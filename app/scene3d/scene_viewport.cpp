#include "app/scene3d/scene_viewport.h"
#include "app/scene3d/scene_picking.h"
#include <QMouseEvent>
#include <QWheelEvent>
#include <QQuickWindow>
#include <QSGSimpleTextureNode>
#include <algorithm>

namespace cavo::scene3d {
namespace {
class FrameNode final : public QSGSimpleTextureNode {
public:
    explicit FrameNode(std::shared_ptr<SceneFrame> frame) : frame(std::move(frame)) { ++this->frame->sceneGraphUsers; }
    ~FrameNode() override { --frame->sceneGraphUsers; }
    std::shared_ptr<SceneFrame> frame;
};
}

SceneViewport::SceneViewport(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    setAcceptedMouseButtons(Qt::LeftButton);
    m_poll.setInterval(16);
    connect(&m_poll, &QTimer::timeout, this, &SceneViewport::advance);
    connect(this, &QQuickItem::visibleChanged, this, &SceneViewport::requestFrame);
    connect(this, &QQuickItem::windowChanged, this, [this](QQuickWindow *window) {
        disconnect(m_recordConnection);
        m_frame.reset(); m_renderer.reset(); m_rendererAttempted = false;
        m_rendererError.clear();
        if (window) {
            const auto state = m_readState;
            m_recordConnection = connect(window, &QQuickWindow::afterRenderPassRecording, window, [window, state] {
                if (state->frame && state->frame->sceneGraphUsers > 0) trackSceneFrameRead(state->frame, window);
            }, Qt::DirectConnection);
            connect(window, &QQuickWindow::visibleChanged, this, &SceneViewport::requestFrame, Qt::UniqueConnection);
        }
        requestFrame();
    });
}

SceneViewport::~SceneViewport() { disconnect(m_recordConnection); }

void SceneViewport::setSession(Scene3dSession *session)
{
    if (m_session == session) return;
    if (m_session) disconnect(m_session, nullptr, this, nullptr);
    m_session = session;
    if (session) {
        connect(session, &Scene3dSession::geometryChanged, this, &SceneViewport::synchronize);
        connect(session, &Scene3dSession::selectionChanged, this, &SceneViewport::synchronize);
        connect(session, &QObject::destroyed, this, &SceneViewport::synchronize);
    }
    m_fitPending = true;
    synchronize(); emit sessionChanged();
}

void SceneViewport::synchronize()
{
    const auto root = m_session ? m_session->projectRoot() : QString{};
    const auto revision = m_session ? m_session->revision() : 0;
    if (m_sourceRoot != root || m_sourceRevision != revision) { m_frame.reset(); update(); }
    if (m_sourceRoot != root) m_fitPending = true;
    m_sourceRoot = root; m_sourceRevision = revision;
    const bool emptyBefore = m_scene.meshes.isEmpty();
    m_scene = {};
    if (m_session) {
        m_scene.nodes = m_session->renderNodes();
        m_scene.selectedId = m_session->selectedNodeId();
        for (const auto &node : m_scene.nodes)
            if (const auto mesh = m_session->mesh(node.assetHash)) m_scene.meshes.insert(node.assetHash, mesh);
    }
    if ((m_fitPending || emptyBefore) && !m_scene.meshes.isEmpty()) { fit(); m_fitPending = false; }
    if (m_renderer) m_renderer->synchronize(m_scene);
    refreshStatus();
    requestFrame();
}

void SceneViewport::setStatus(const QString &status) { if (m_status != status) { m_status = status; emit statusChanged(); } }
void SceneViewport::refreshStatus()
{
    if (m_scene.meshes.isEmpty()) {
        const bool points = std::any_of(m_scene.nodes.cbegin(), m_scene.nodes.cend(), [](const auto &node) {
            return node.geometryKind == QStringLiteral("pointSet");
        });
        setStatus(points ? QStringLiteral("点集预览尚未就绪") : QStringLiteral("尚未放入模型"));
    } else {
        setStatus(m_rendererError);
    }
}
void SceneViewport::setBackgroundColor(const QColor &color) { if (m_background != color) { m_background = color; emit backgroundColorChanged(); requestFrame(); } }
void SceneViewport::requestFrame() { ++m_generation; m_requested = true; m_poll.start(); }
void SceneViewport::fit() { QVector3D low, high; if (sceneBounds(m_scene, low, high)) m_camera.fit(low, high, size().toSize()); requestFrame(); }
void SceneViewport::setView(const QString &name) { if (name == "top") m_camera.top(); else if (name == "front") m_camera.front(); else m_camera.isometric(); requestFrame(); }
void SceneViewport::zoom(qreal steps) { m_camera.zoom(steps); requestFrame(); }
QString SceneViewport::pick(const QPointF &position) const { return pickMesh(m_scene, m_camera, size().toSize(), position); }
void SceneViewport::geometryChange(const QRectF &next, const QRectF &previous) { QQuickItem::geometryChange(next, previous); requestFrame(); }

void SceneViewport::advance()
{
    const bool active = window() && window()->isVisible() && isVisible() && width() > 0 && height() > 0;
    if (!m_rendererAttempted && active && !m_scene.meshes.isEmpty()) {
        m_rendererAttempted = true;
        QString error;
        m_renderer = SceneRenderer::create(error);
        m_rendererError = error;
        refreshStatus();
        if (m_renderer) m_renderer->synchronize(m_scene);
    }
    if (!m_renderer) { m_poll.stop(); return; }
    pumpSceneRendering();
    if (auto frame = m_renderer->completed(m_generation); frame && frame != m_frame) { m_frame = std::move(frame); update(); }
    if (active && m_requested) {
        auto pixels = (size() * window()->effectiveDevicePixelRatio()).toSize().expandedTo({1, 1});
        if (pixels.width() > 4096 || pixels.height() > 4096)
            pixels = pixels.scaled(4096, 4096, Qt::KeepAspectRatio).expandedTo({1, 1});
        if (m_renderer->render(m_camera, pixels, m_background, m_generation, m_frame)) m_requested = false;
    }
    if ((!active || !m_requested) && !m_renderer->inFlight()) m_poll.stop();
}

QSGNode *SceneViewport::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *)
{
    delete oldNode;
    m_readState->frame = m_frame;
    if (!m_frame) return nullptr;
    auto *texture = wrapSceneFrame(m_frame, window());
    if (!texture) return nullptr;
    auto *node = new FrameNode(m_frame);
    node->setTexture(texture); node->setOwnsTexture(true); node->setFiltering(QSGTexture::Linear);
    node->setRect(boundingRect());
    return node;
}

void SceneViewport::mousePressEvent(QMouseEvent *event) { m_press = m_last = event->position(); event->accept(); }
void SceneViewport::mouseMoveEvent(QMouseEvent *event) { const auto d = event->position() - m_last; m_last = event->position(); m_camera.orbit(-d.x() * .4f, d.y() * .4f); requestFrame(); event->accept(); }
void SceneViewport::mouseReleaseEvent(QMouseEvent *event) { if ((event->position() - m_press).manhattanLength() < 4 && m_session) m_session->selectNode(pick(event->position())); event->accept(); }
void SceneViewport::wheelEvent(QWheelEvent *event) { zoom(event->pixelDelta().isNull() ? event->angleDelta().y() / 120. : event->pixelDelta().y() / 40.); event->accept(); }

} // namespace cavo::scene3d
