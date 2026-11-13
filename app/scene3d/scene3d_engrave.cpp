#include "app/scene3d/scene3d_session.h"
#include "app/project/project_session.h"
#include <QTimer>
#include <QUuid>
#include <QJsonDocument>
#include <QSaveFile>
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
        m_generateAfterSetup = false;
        m_continueSampling = false;
        m_samplingRequest = 0;
        m_sampledNode.clear();
        m_samplingDrafts.clear();
        resetPointParameters(); invalidatePointPreview();
    });
    connect(this, &Scene3dSession::selectionChanged, this, &Scene3dSession::synchronizePointSetup);
    connect(m_project, &project::ProjectSession::commandFailed, this, [this](const QString &, const QString &message) {
        if (m_generateAfterSetup) { m_generateAfterSetup = false; setError(message); }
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
    connect(m_project, &project::ProjectSession::meshSamplingFinished, this,
        [this](quint64 request, bool ok, const QString &message, const QJsonObject &payload) {
            if (request != m_samplingRequest) return;
            m_samplingRequest = 0;
            if (!m_continueSampling || m_samplingRoot != m_project->projectRoot()) return;
            m_continueSampling = false;
            if (!ok) {
                m_previewState = "error";
                setError(message);
                emit previewChanged();
                return;
            }
            m_sampledNode = payload.value("nodeId").toString();
            m_sampledRevision = payload.value("revision").toInteger();
            m_previewState = "generating";
            emit previewChanged();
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
    const auto x = m_materialSize[0].toDouble(), y = m_materialSize[1].toDouble(), z = m_materialSize[2].toDouble();
    m_materialBounds = {{"min", QJsonArray{-x/2,-y/2,0}}, {"max", QJsonArray{x/2,y/2,z}}};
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
    m_continueSampling = false;
    m_sampledNode.clear();
    if (m_samplingRequest && m_project) m_project->cancelMeshSampling();
    m_generateAfterSetup = false;
    invalidatePointPreview();
    synchronizePointSetup();
    setError({});
}

bool Scene3dSession::exportPointPlan(const QString &destination, const QString &sourceRoot,
                                   qulonglong sourceRevision, const QString &planHash)
{
    if (!m_project || m_project->busy() || m_previewState != "ready" || !m_preview || destination.isEmpty()
        || sourceRoot != m_root || sourceRoot != m_project->projectRoot()
        || sourceRevision != m_revision || sourceRevision != m_project->revision()
        || m_preview->plan.value("sourceRevision").toInteger(-1) != qint64(sourceRevision)
        || planHash.isEmpty() || m_preview->plan.value("planHash").toString() != planHash
        || m_preview->plan.value("physicalMachine") != QJsonValue(false)
        || m_preview->plan.value("validation").toString() != "virtual-runtime-only") {
        setError(QStringLiteral("预览计划已变化，请重新打开导出对话框"));
        return false;
    }
    const auto data = QJsonDocument(m_preview->plan).toJson(QJsonDocument::Indented);
    QSaveFile file(destination);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        setError(QStringLiteral("无法导出预览计划：") + file.errorString());
        return false;
    }
    setError({});
    return true;
}

bool Scene3dSession::setMaterialSize(qreal x, qreal y, qreal z)
{
    if (previewLocked() || !qIsFinite(x) || !qIsFinite(y) || !qIsFinite(z)
        || x <= 0 || y <= 0 || z <= 0 || x > 100000 || y > 100000 || z > 100000) return false;
    const auto low = m_materialBounds.value("min").toArray(), high = m_materialBounds.value("max").toArray();
    const auto centerX = (low[0].toDouble() + high[0].toDouble())/2;
    const auto centerY = (low[1].toDouble() + high[1].toDouble())/2;
    const QJsonObject bounds{{"min", QJsonArray{centerX-x/2,centerY-y/2,low[2]}},
        {"max", QJsonArray{centerX+x/2,centerY+y/2,low[2].toDouble()+z}}};
    return applyPointSetup(bounds, m_margin);
}

void Scene3dSession::setMargin(qreal value)
{
    if (previewLocked() || !qIsFinite(value) || value < 0 || value == m_margin) return;
    applyPointSetup(m_materialBounds, value);
}

const SceneNode *Scene3dSession::pointNode() const
{
    for (const auto &node : m_nodes)
        if (node.geometryKind == "pointSet" && (m_selectedId.isEmpty() || m_selectedId == node.id)) return &node;
    return nullptr;
}

QJsonObject Scene3dSession::pointSetup() const
{
    const auto *node = pointNode();
    if (!node || !m_project) return {};
    for (const auto &value : m_project->space3d().value("pointEngravingSetups").toArray())
        if (value.toObject().value("nodeId").toString() == node->id) return value.toObject();
    return {};
}

bool Scene3dSession::canPersistPointSetup() const
{
    return m_project && !m_project->scene3dCapabilities().value("pointEngravingSetups").toMap().isEmpty();
}

bool Scene3dSession::pointSetupPersistent() const { return !pointSetup().isEmpty(); }

bool Scene3dSession::applyPointSetup(const QJsonObject &bounds, qreal margin)
{
    if (canSampleMesh() && m_project && !m_project->busy() && !previewLocked()
        && m_revision == m_project->revision()) {
        m_samplingDrafts.insert(m_selectedId, {{"materialBoundsMm", bounds}, {"marginMm", margin},
            {"targetSpacingMm", m_targetSpacing}});
        synchronizePointSetup();
        return true;
    }
    const auto *node = pointNode();
    if (!node || !m_project || m_project->busy() || previewLocked() || m_revision != m_project->revision()
        || !canPersistPointSetup()) return false;
    const auto setup = pointSetup();
    const auto id = setup.isEmpty() ? QUuid::createUuid().toString(QUuid::WithoutBraces) : setup.value("id").toString();
    return m_project->applyCommand("setPointEngravingSetup", {{"id", id},
        {"setup", QJsonObject{{"nodeId", node->id}, {"materialBoundsMm", bounds}, {"marginMm", margin}}}});
}

void Scene3dSession::synchronizePointSetup()
{
    if (previewLocked()) return;
    const auto setup = pointSetup();
    if (setup.isEmpty()) {
        resetPointParameters();
        if (canSampleMesh()) {
            const auto draft = m_samplingDrafts.value(m_selectedId);
            if (!draft.isEmpty()) {
                m_materialBounds = draft.value("materialBoundsMm").toObject();
                m_margin = draft.value("marginMm").toDouble(1);
            }
            m_targetSpacing = draft.value("targetSpacingMm").toDouble(1);
        }
    } else {
        m_materialBounds = setup.value("materialBoundsMm").toObject();
        m_margin = setup.value("marginMm").toDouble();
    }
    const auto low = m_materialBounds.value("min").toArray(), high = m_materialBounds.value("max").toArray();
    m_materialSize = {high[0].toDouble()-low[0].toDouble(), high[1].toDouble()-low[1].toDouble(), high[2].toDouble()-low[2].toDouble()};
    m_sliceHeight = qBound(low[2].toDouble(), m_sliceHeight, high[2].toDouble());
    emit previewChanged(); emit geometryChanged(); emit playbackChanged();
    if (m_generateAfterSetup) QTimer::singleShot(0, this, [this] {
        if (!m_generateAfterSetup) return;
        m_generateAfterSetup = false;
        generatePointPreview();
    });
}

bool Scene3dSession::generatePointPreview()
{
    if (!m_project || m_project->busy() || previewLocked() || m_project->revision() != m_revision) return false;
    const auto *target = pointNode();
    if (!target && canSampleMesh()) return startMeshSampling();
    if (!target) { setError(QStringLiteral("请选择一个真实点集；网格尚未转换为内雕点")); return false; }
    const auto setup = pointSetup();
    if (setup.isEmpty() && canPersistPointSetup()) {
        m_generateAfterSetup = applyPointSetup(m_materialBounds, m_margin);
        return m_generateAfterSetup;
    }
    QJsonObject context{{"nodeId", target->id}, {"assetHash", target->assetHash},
        {"materialBoundsMm", m_materialBounds}, {"marginMm", m_margin}};
    if (!setup.isEmpty()) context.insert("setupId", setup.value("id"));
    const auto request = m_project->requestPointPreview(context);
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
    m_sliceHeight = qBound(m_materialBounds.value("min").toArray()[2].toDouble(), value, m_materialBounds.value("max").toArray()[2].toDouble());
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
