#include "app/scene3d/scene_viewport.h"
#include "app/scene3d/scene_picking.h"
#include "app/scene3d/scene_geometry.h"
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
    m_poll.setTimerType(Qt::PreciseTimer);
    connect(&m_poll, &QTimer::timeout, this, &SceneViewport::advance);
    connect(this, &QQuickItem::visibleChanged, this, &SceneViewport::requestFrame);
    connect(this, &QQuickItem::visibleChanged, this, [this] { if (!isVisible()) cancelGesture(); });
    connect(this, &QQuickItem::activeFocusChanged, this, [this] { if (!hasActiveFocus()) cancelGesture(); });
    connect(this, &QQuickItem::windowChanged, this, [this](QQuickWindow *window) {
        disconnect(m_recordConnection);
        m_frame.reset(); m_renderer.reset(); m_rendererAttempted = false;
        m_rendererError.clear();
        invalidateFrames();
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

SceneViewport::~SceneViewport()
{
    disconnect(m_recordConnection);
    if (m_session) disconnect(m_session, nullptr, this, nullptr);
    cancelGesture();
}

void SceneViewport::setSession(Scene3dSession *session)
{
    if (m_session == session) return;
    cancelGesture();
    if (m_session && !m_session->projectRoot().isEmpty()) {
        m_session->viewCamera = m_camera;
        m_session->viewCameraSaved = true;
        m_session->viewShowMaterial = m_showMaterial;
        m_session->viewMoveMode = m_moveMode;
    }
    m_poll.stop();
    m_frame.reset(); m_renderer.reset(); m_rendererAttempted = false;
    m_rendererError.clear();
    invalidateFrames();
    setMoveMode(false);
    if (m_session) disconnect(m_session, nullptr, this, nullptr);
    m_session = session;
    if (session) {
        connect(session, &Scene3dSession::geometryChanged, this, &SceneViewport::synchronize);
        connect(session, &Scene3dSession::selectionChanged, this, &SceneViewport::synchronize);
        connect(session, &Scene3dSession::previewChanged, this, &SceneViewport::synchronize);
        connect(session, &Scene3dSession::playbackChanged, this, &SceneViewport::synchronize);
        connect(session, &Scene3dSession::viewChanged, this, &SceneViewport::synchronize);
        connect(session, &QObject::destroyed, this, &SceneViewport::synchronize);
    }
    m_fitPending = !session || !session->viewCameraSaved;
    m_camera = session ? session->viewCamera : SceneCamera{};
    setShowMaterial(session ? session->viewShowMaterial : true);
    synchronize();
    if (session && session->viewCameraSaved) {
        m_camera = session->viewCamera;
        m_fitPending = false;
        setShowMaterial(session->viewShowMaterial);
        setMoveMode(session->viewMoveMode);
        requestFrame();
    }
    emit sessionChanged();
}

void SceneViewport::synchronize()
{
    const auto root = m_session ? m_session->projectRoot() : QString{};
    const auto revision = m_session ? m_session->revision() : 0;
    const bool changedProject = m_sourceRoot != root;
    if (m_sourceRoot != root || m_sourceRevision != revision) invalidateFrames();
    if (m_sourceRoot != root) m_fitPending = !m_session || !m_session->viewCameraSaved;
    m_sourceRoot = root; m_sourceRevision = revision;
    if (changedProject || (m_session && m_session->previewLocked())) setMoveMode(false);
    const bool emptyBefore = m_scene.meshes.isEmpty() && m_scene.points.isEmpty();
    m_scene = {};
    m_scene.accentColor = m_accent; m_scene.foregroundColor = m_foreground;
    m_scene.backgroundColor = m_background; m_scene.darkMode = m_darkMode;
    if (m_session) {
        m_scene.nodes = m_session->renderNodes();
        m_scene.selectedId = m_session->selectedNodeId();
        for (const auto &node : m_scene.nodes)
            if (const auto mesh = m_session->mesh(node.assetHash)) m_scene.meshes.insert(node.assetHash, mesh);
            else if (const auto points = m_session->points(node.assetHash)) m_scene.points.insert(node.assetHash, points);
        const auto parts = m_scene.nodes;
        for (const auto &surface : m_session->surfaceArtworks()) {
            auto quad = std::make_shared<project::MeshAsset>();
            const auto &bounds = surface.bounds;
            quad->minimum = {float(bounds.left()),float(bounds.top()),.1f};
            quad->maximum = {float(bounds.right()),float(bounds.bottom()),.1f};
            quad->positions = {{float(bounds.left()),float(bounds.top()),.1f}, {float(bounds.right()),float(bounds.top()),.1f},
                {float(bounds.left()),float(bounds.bottom()),.1f}, {float(bounds.right()),float(bounds.bottom()),.1f}};
            quad->textureCoordinates = {{0,0},{1,0},{0,1},{1,1}};
            quad->indices = {0,2,1,1,2,3};
            m_scene.meshes.insert(surface.textureKey, quad);
            m_scene.textures.insert(surface.textureKey, surface.texture);
            for (const auto &part : parts) {
                if (!surface.nodeId.isEmpty() ? surface.nodeId != part.id : surface.definitionId != part.definitionId) continue;
                SceneNode artwork; artwork.id = "@surface:" + surface.id + ':' + part.id;
                artwork.assetHash = surface.textureKey; artwork.geometryKind = "surfaceArtwork";
                artwork.world = part.world * surface.planeToDefinition;
                m_scene.nodes.append(artwork);
            }
        }
        if (const auto preview = m_session->pointPreview()) {
            m_scene.pointPreview = true;
            m_scene.progress = m_session->pointProgress();
            m_scene.sliceHeight = m_session->sliceHeight();
            m_scene.sliceEnabled = m_session->sliceEnabled();
            m_scene.points.clear();
            for (auto &node : m_scene.nodes) {
                if (node.id != preview->plan.value("sourceNodeId").toString()) continue;
                node.assetHash = preview->plan.value("planHash").toString();
                node.world.setToIdentity();
                m_scene.points.insert(node.assetHash, preview->points);
            }
        }
        if ((m_session->hasPoints() || m_session->canSampleMesh()) && m_showMaterial) {
            const auto bounds = m_session->materialBounds();
            const auto low = bounds.value("min").toList(), high = bounds.value("max").toList();
            const auto box = boundsBox({low[0].toFloat(), low[1].toFloat(), low[2].toFloat()},
                                      {high[0].toFloat(), high[1].toFloat(), high[2].toFloat()}, false);
            QString key = QStringLiteral("material");
            for (const auto &axis : low + high) key += ':' + QString::number(axis.toDouble(), 'g', 17);
            SceneNode material; material.id = "@material-volume"; material.assetHash = key; material.geometryKind = "materialVolume";
            m_scene.nodes.append(material); m_scene.meshes.insert(key, box);
            const auto edges = boundsBox(box->minimum, box->maximum, true);
            material.id = "@material-edges"; material.assetHash = key + ":edges"; material.geometryKind = "materialEdges";
            m_scene.nodes.append(material); m_scene.meshes.insert(material.assetHash, edges);
        }
        const auto nodes = m_scene.nodes;
        for (const auto &node : nodes) {
            if (node.id != m_scene.selectedId || m_scene.pointPreview) continue;
            const auto mesh = m_scene.meshes.value(node.assetHash);
            const auto points = m_scene.points.value(node.assetHash);
            if (!mesh && !points) continue;
            const auto key = node.geometryKind + ':' + node.assetHash;
            if (key != m_selectionKey) {
                m_selectionMesh = mesh ? featureEdges(*mesh) : boundsBox(points->minimum, points->maximum, true);
                m_selectionKey = key;
            }
            if (m_selectionMesh->indices.isEmpty()) continue;
            SceneNode outline = node;
            outline.id = "@selection:" + node.id; outline.assetHash = "selection:" + key;
            outline.geometryKind = "selectionEdges";
            m_scene.nodes.append(outline); m_scene.meshes.insert(outline.assetHash, m_selectionMesh);
        }
    }
    if ((m_fitPending || (emptyBefore && (!m_session || !m_session->viewCameraSaved)))
        && (!m_scene.meshes.isEmpty() || !m_scene.points.isEmpty())) { fit(); m_fitPending = false; }
    if (m_renderer) m_renderer->synchronize(m_scene);
    refreshStatus();
    requestFrame();
}

void SceneViewport::setStatus(const QString &status) { if (m_status != status) { m_status = status; emit statusChanged(); } }
void SceneViewport::refreshStatus()
{
    if (m_scene.meshes.isEmpty() && m_scene.points.isEmpty()) {
        const bool points = std::any_of(m_scene.nodes.cbegin(), m_scene.nodes.cend(), [](const auto &node) {
            return node.geometryKind == QStringLiteral("pointSet");
        });
        setStatus(points ? QStringLiteral("正在读取点集…") : QStringLiteral("尚未放入模型"));
    } else {
        setStatus(m_rendererError);
    }
}
void SceneViewport::setBackgroundColor(const QColor &color) { if (m_background != color) { m_background = color; emit backgroundColorChanged(); synchronize(); } }
void SceneViewport::setAccentColor(const QColor &value) { if (m_accent != value) { m_accent = value; synchronize(); emit paletteChanged(); } }
void SceneViewport::setForegroundColor(const QColor &value) { if (m_foreground != value) { m_foreground = value; synchronize(); emit paletteChanged(); } }
void SceneViewport::setDarkMode(bool value) { if (m_darkMode != value) { m_darkMode = value; synchronize(); emit paletteChanged(); } }
void SceneViewport::setShowMaterial(bool value) { if (m_showMaterial != value) { m_showMaterial = value; synchronize(); emit showMaterialChanged(); } }
void SceneViewport::setMoveMode(bool value)
{
    value = value && m_editable;
    if (m_moveMode == value) return;
    m_moveMode = value; cancelGesture();
    setCursor(value ? Qt::SizeAllCursor : Qt::OpenHandCursor);
    emit moveModeChanged();
}
void SceneViewport::setEditable(bool value)
{
    if (m_editable == value) return;
    m_editable = value;
    if (!value) cancelGesture();
    emit editableChanged();
}
void SceneViewport::requestFrame()
{
    ++m_generation;
    m_requested = true;
    // Restarting an active timer lets high-frequency input postpone rendering indefinitely.
    if (!m_poll.isActive()) {
        m_poll.start();
        QMetaObject::invokeMethod(this, &SceneViewport::advance, Qt::QueuedConnection);
    }
}
void SceneViewport::invalidateFrames()
{
    // Camera requests can share completed frames; another content/target context cannot.
    m_minGeneration = ++m_generation;
    m_frame.reset();
    update();
}
void SceneViewport::fit()
{
    QVector3D low, high;
    if (sceneBounds(m_scene, low, high)) {
        m_camera.isometric(m_session && m_session->hasFurniture());
        m_camera.fit(low, high, size().toSize());
    }
    requestFrame();
}
void SceneViewport::setView(const QString &name) { if (name == "top") m_camera.top(); else if (name == "front") m_camera.front(); else m_camera.isometric(m_session && m_session->hasFurniture()); requestFrame(); }
void SceneViewport::zoom(qreal steps) { m_camera.zoom(steps); requestFrame(); }
QString SceneViewport::pick(const QPointF &position) const { return pickMesh(m_scene, m_camera, size().toSize(), position); }
void SceneViewport::geometryChange(const QRectF &next, const QRectF &previous)
{
    QQuickItem::geometryChange(next, previous);
    if (next.size() != previous.size()) invalidateFrames();
    requestFrame();
}
void SceneViewport::itemChange(ItemChange change, const ItemChangeData &data)
{
    QQuickItem::itemChange(change, data);
    if (change == ItemDevicePixelRatioHasChanged) { invalidateFrames(); requestFrame(); }
}

void SceneViewport::advance()
{
    const bool active = window() && window()->isVisible() && isVisible() && width() > 0 && height() > 0;
    if (!m_rendererAttempted && active && (!m_scene.meshes.isEmpty() || !m_scene.points.isEmpty())) {
        m_rendererAttempted = true;
        QString error;
        m_renderer = SceneRenderer::create(error);
        m_rendererError = error;
        refreshStatus();
        if (m_renderer) m_renderer->synchronize(m_scene);
    }
    if (!m_renderer) { m_poll.stop(); return; }
    auto pixels = (size() * (window() ? window()->effectiveDevicePixelRatio() : 1)).toSize().expandedTo({1, 1});
    if (pixels.width() > 4096 || pixels.height() > 4096)
        pixels = pixels.scaled(4096, 4096, Qt::KeepAspectRatio).expandedTo({1, 1});
    if (pixels != m_pixelSize) {
        m_pixelSize = pixels;
        invalidateFrames();
        m_requested = true;
    }
    pumpSceneRendering();
    if (auto frame = m_renderer->completed(m_minGeneration);
        frame && frame->size == pixels && (!m_frame || frame->generation > m_frame->generation)) {
        m_frame = std::move(frame);
        update();
    }
    if (active && m_requested) {
        const auto pixelScale = qMin(pixels.width() / width(), pixels.height() / height());
        if (m_renderer->render(m_camera, pixels, m_background, m_generation, m_frame, pixelScale)) m_requested = false;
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

void SceneViewport::cancelGesture()
{
    m_pressed = m_moveGesture = m_dragged = false;
    if (m_session) m_session->cancelNodeMove();
}

void SceneViewport::mousePressEvent(QMouseEvent *event)
{
    cancelGesture();
    forceActiveFocus(Qt::MouseFocusReason);
    m_press = m_last = event->position();
    m_pressed = true;
    m_moveGesture = m_moveMode;
    if (m_moveGesture && m_session && m_editable) {
        auto id = pick(m_press);
        if (id.isEmpty()) id = m_session->selectedNodeId();
        m_session->beginNodeMove(id);
    }
    event->accept();
}

void SceneViewport::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_pressed) { event->accept(); return; }
    if (!m_dragged && (event->position() - m_press).manhattanLength() < 4) { event->accept(); return; }
    m_dragged = true;
    if (m_moveGesture) {
        if (m_session && m_editable) m_session->previewNodeMove(m_camera.planarDrag(event->position() - m_press, size().toSize()));
    } else {
        const auto delta = event->position() - m_last;
        m_camera.orbit(-delta.x() * .4f, delta.y() * .4f);
        requestFrame();
    }
    m_last = event->position();
    event->accept();
}

void SceneViewport::mouseReleaseEvent(QMouseEvent *event)
{
    const bool moving = m_pressed && m_moveGesture;
    const bool clicked = m_pressed && !m_dragged;
    m_pressed = m_moveGesture = false;
    if (moving && m_session) {
        if (m_dragged && m_editable && m_session->previewNodeMove(m_camera.planarDrag(event->position() - m_press, size().toSize())))
            m_session->commitNodeMove();
        else m_session->cancelNodeMove();
    } else if (clicked && m_session) m_session->selectNode(pick(event->position()));
    event->accept();
}

void SceneViewport::wheelEvent(QWheelEvent *event)
{
    cancelGesture();
    zoom(event->pixelDelta().isNull() ? event->angleDelta().y() / 120. : event->pixelDelta().y() / 40.);
    event->accept();
}

void SceneViewport::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape && m_pressed) { cancelGesture(); event->accept(); }
    else QQuickItem::keyPressEvent(event);
}

void SceneViewport::mouseUngrabEvent() { cancelGesture(); QQuickItem::mouseUngrabEvent(); }

} // namespace cavo::scene3d
