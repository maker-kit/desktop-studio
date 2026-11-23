#include "app/scene3d/scene3d_session.h"
#include "app/project/project_session.h"

#include <QCryptographicHash>
#include <QTimer>
#include <utility>

namespace cavo::scene3d {

bool Scene3dSession::canSampleMesh() const
{
    if (!m_project || hasFurniture() || !m_nodeIndex.contains(m_selectedId)) return false;
    const auto capability = m_project->scene3dCapabilities().value("meshSurfaceSampling").toMap();
    return m_nodes[m_nodeIndex.value(m_selectedId)].geometryKind == "mesh"
        && capability.value("algorithm") == "cavo-mesh-surface-lattice-v1"
        && capability.value("checkpointed").toBool() && capability.value("mutationTask").toBool()
        && capability.value("physicalMachine") == false;
}

void Scene3dSession::setTargetSpacing(qreal value)
{
    if (!canSampleMesh() || previewLocked() || m_project->busy() || !qIsFinite(value)
        || value < .2 || value > 2 || value == m_targetSpacing) return;
    m_targetSpacing = value;
    applyPointSetup(m_materialBounds, m_margin);
}

bool Scene3dSession::startMeshSampling()
{
    if (!canSampleMesh() || m_samplingRequest || m_project->busy() || m_revision != m_project->revision()) return false;
    const auto id = "surface-" + QString::fromLatin1(QCryptographicHash::hash(
        m_selectedId.toUtf8(), QCryptographicHash::Sha256).toHex().left(24));
    const auto request = m_project->sampleMeshPoints({{"id", id}, {"sourceNodeId", m_selectedId},
        {"targetSpacingMm", m_targetSpacing}, {"materialBoundsMm", m_materialBounds}, {"marginMm", m_margin}});
    if (!request) return false;
    m_samplingRequest = request;
    m_samplingRoot = m_project->projectRoot();
    m_continueSampling = true;
    m_previewState = "generating";
    setError({});
    emit previewChanged();
    return true;
}

void Scene3dSession::continueSamplePreview()
{
    if (m_sampledNode.isEmpty()) return;
    const auto id = std::exchange(m_sampledNode, {});
    const auto revision = m_sampledRevision;
    const auto root = m_samplingRoot;
    QTimer::singleShot(0, this, [this, id, revision, root] {
        if (!m_project || m_previewState != "generating" || root != m_project->projectRoot()
            || revision != m_revision || revision != m_project->revision()) return;
        m_previewState = "editing";
        selectNode(id);
        if (!pointNode() || pointSetup().isEmpty() || !generatePointPreview()) {
            m_previewState = "error";
            setError(QStringLiteral("候选点已保存，请选择生成的点模型重新预览"));
            emit previewChanged();
        }
    });
}

} // namespace cavo::scene3d
