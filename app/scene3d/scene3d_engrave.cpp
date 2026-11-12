#include "app/scene3d/scene3d_session.h"
#include "app/project/project_session.h"
#include <cmath>

namespace cavo::scene3d {

void Scene3dSession::initializePointPreview()
{
    m_playTimer.setInterval(50);
    connect(&m_playTimer, &QTimer::timeout, this, [this] {
        setPointProgress(qMin(1., m_pointProgress + .01));
        if (m_pointProgress >= 1) setPlaying(false);
    });
    connect(m_project, &project::ProjectSession::revisionChanged, this, &Scene3dSession::invalidatePointPreview);
    connect(m_project, &project::ProjectSession::projectOpened, this, [this] {
        resetPointParameters(); invalidatePointPreview();
    });
    connect(m_project, &project::ProjectSession::pointPreviewReady, this,
        [this](quint64 request, project::EngravePreviewPtr preview, const QString &message) {
            if (!m_previewRequest || request != m_previewRequest) return;
            m_previewRequest = 0;
            m_preview = std::move(preview);
            m_previewState = m_preview ? "ready" : "error";
            setError(message);
            m_pointProgress = 1;
            emit previewChanged(); emit playbackChanged(); emit geometryChanged();
        });
}

bool Scene3dSession::hasPoints() const
{
    for (const auto &node : m_nodes) if (node.geometryKind == "pointSet") return true;
    return false;
}

void Scene3dSession::resetPointParameters()
{
    const auto sizes = m_project->space3d().value("extensions").toObject().value("glassSizeMm").toArray();
    bool valid = sizes.size() == 3;
    for (const auto &value : sizes) valid = valid && value.isDouble() && qIsFinite(value.toDouble()) && value.toDouble() > 0 && value.toDouble() <= 100000;
    m_materialSize = valid ? sizes.toVariantList() : QVariantList{60., 40., 80.};
    m_margin = 1;
    m_sliceHeight = m_materialSize[2].toDouble();
    m_sliceEnabled = false;
}

void Scene3dSession::invalidatePointPreview()
{
    if (m_previewRequest && m_project) m_project->cancelPointPreview();
    m_previewRequest = 0;
    m_preview.reset();
    m_previewState = "editing";
    setPlaying(false);
    emit previewChanged(); emit geometryChanged();
}

void Scene3dSession::returnToPointEditing()
{
    invalidatePointPreview();
    setError({});
}

bool Scene3dSession::setMaterialSize(qreal x, qreal y, qreal z)
{
    if (previewLocked() || !qIsFinite(x) || !qIsFinite(y) || !qIsFinite(z)
        || x <= 0 || y <= 0 || z <= 0 || x > 100000 || y > 100000 || z > 100000) return false;
    m_materialSize = {x, y, z};
    setError({});
    m_sliceHeight = qMin(m_sliceHeight, z);
    invalidatePointPreview();
    return true;
}

void Scene3dSession::setMargin(qreal value)
{
    if (previewLocked() || !qIsFinite(value) || value < 0 || value == m_margin) return;
    m_margin = value;
    setError({});
    invalidatePointPreview();
}

bool Scene3dSession::generatePointPreview()
{
    if (!m_project || m_project->busy() || previewLocked() || m_project->revision() != m_revision) return false;
    const SceneNode *target = nullptr;
    for (const auto &node : m_nodes) {
        if (node.geometryKind != "pointSet") continue;
        if (m_selectedId.isEmpty() || m_selectedId == node.id) { target = &node; break; }
    }
    if (!target) { setError(QStringLiteral("请选择一个真实点集；网格尚未转换为内雕点")); return false; }
    const double x = m_materialSize[0].toDouble(), y = m_materialSize[1].toDouble(), z = m_materialSize[2].toDouble();
    const QJsonObject bounds{{"min", QJsonArray{-x / 2, -y / 2, 0}}, {"max", QJsonArray{x / 2, y / 2, z}}};
    const auto request = m_project->requestPointPreview({{"nodeId", target->id}, {"assetHash", target->assetHash},
        {"materialBoundsMm", bounds}, {"marginMm", m_margin}});
    if (!request) return false;
    m_previewRequest = request;
    m_previewState = "generating";
    setError({});
    emit previewChanged();
    return true;
}

void Scene3dSession::setPointProgress(qreal value)
{
    if (!m_preview || !qIsFinite(value)) return;
    value = qBound(0., value, 1.);
    if (value == m_pointProgress) return;
    m_pointProgress = value;
    emit playbackChanged();
}

void Scene3dSession::setSliceHeight(qreal value)
{
    if (!qIsFinite(value) || value == m_sliceHeight) return;
    m_sliceHeight = qBound(0., value, m_materialSize[2].toDouble());
    emit playbackChanged();
}

void Scene3dSession::setSliceEnabled(bool value)
{
    if (value == m_sliceEnabled) return;
    m_sliceEnabled = value; emit playbackChanged();
}

void Scene3dSession::setPlaying(bool value)
{
    if (value == playing() || (value && !m_preview)) return;
    if (value) {
        if (m_pointProgress >= 1) setPointProgress(0);
        m_playTimer.start();
    } else m_playTimer.stop();
    emit playbackChanged();
}

} // namespace cavo::scene3d
