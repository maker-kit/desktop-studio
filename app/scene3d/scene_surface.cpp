#include "app/scene3d/scene3d_session.h"
#include "app/project/project_session.h"
#include "app/project/surface_binding.h"
#include "app/canvas/artwork_render.h"

#include <QSet>
#include <QPainterPath>
#include <QUuid>
#include <cmath>

namespace cavo::scene3d {

bool Scene3dSession::canEditSurface() const
{
    return surfaceCapability(m_selectedId).value("editable").toBool();
}

QJsonObject Scene3dSession::surfaceCapability(const QString &nodeId) const
{
    QJsonObject capability{{"node_id", nodeId}, {"editable", false}};
    const auto unavailable = [&](const QString &reason) {
        capability.insert("reason", reason); return capability;
    };
    if (!m_project || !m_project->scene3dCapabilities().contains("surfaceBindings"))
        return unavailable(QStringLiteral("当前 SDK 不支持板面内容绑定"));
    if (!m_nodeIndex.contains(nodeId)) return unavailable(QStringLiteral("请选择一个真实板件"));
    const auto &node = m_nodes[m_nodeIndex.value(nodeId)];
    const bool table = furnitureKind() == "single-sheet-table" && node.furnitureRole == "top";
    const bool box = furnitureKind() == "finger-joint-box"
        && (node.furnitureRole == "front" || node.furnitureRole == "lid");
    if (node.geometryKind != "mesh" || (!table && !box))
        return unavailable(QStringLiteral("当前部件尚未提供经验证的可编辑表面；目前支持桌面、盒前板和活动盒盖"));
    const auto low = node.bounds.value("min").toArray(), high = node.bounds.value("max").toArray();
    if (low.size() != 3 || high.size() != 3) return unavailable(QStringLiteral("当前板件缺少有效毫米边界"));
    for (int axis = 0; axis < 3; ++axis)
        if (!std::isfinite(low[axis].toDouble()) || !std::isfinite(high[axis].toDouble())
            || high[axis].toDouble() <= low[axis].toDouble())
            return unavailable(QStringLiteral("当前板件的毫米边界无效"));
    capability.insert("editable", true);
    capability.insert("surface", box && node.furnitureRole == "front" ? "bottom" : "top");
    capability.insert("boundsMm", QJsonObject{{"min", QJsonArray{0,0}}, {"max", QJsonArray{
        high[0].toDouble() - low[0].toDouble(), high[1].toDouble() - low[1].toDouble()}}});
    capability.insert("cam_supported", surfacePlanSupported());
    return capability;
}

QJsonArray Scene3dSession::editableSurfaceTargets() const
{
    QJsonArray targets;
    for (const auto &node : m_nodes)
        if (surfaceCapability(node.id).value("editable").toBool())
            targets.append(QJsonObject{{"node_id", node.id}, {"name", node.name}, {"role", node.furnitureRole}});
    return targets;
}

bool Scene3dSession::surfacePlanSupported() const
{
    if (!m_project) return false;
    const auto capability = m_project->scene3dCapabilities().value("surfaceBindings").toMap().value("surfacePlan").toMap();
    return project::supportsSurfacePlan(QJsonObject::fromVariantMap(capability));
}

bool Scene3dSession::beginSurfaceEdit()
{
    if (!canEditSurface() || m_project->busy() || m_revision != m_project->revision() || previewLocked()) return false;
    m_surfaceNodeId = m_selectedId;
    m_surfaceContext = {};
    synchronizeSurface();
    return surfaceEditing();
}

void Scene3dSession::endSurfaceEdit()
{
    if (!surfaceEditing()) return;
    const auto node = m_surfaceNodeId;
    m_surfaceNodeId.clear(); m_surfaceContext = {};
    selectNode(node);
    if (m_viewMode == "layout") setViewMode("whole");
    emit surfaceChanged();
}

QJsonObject Scene3dSession::surfaceContext() const { return surfaceEditing() ? m_surfaceContext : QJsonObject{}; }

QString Scene3dSession::surfaceName() const
{
    return m_nodeIndex.contains(m_surfaceNodeId) ? m_nodes[m_nodeIndex.value(m_surfaceNodeId)].name : QString{};
}

QString Scene3dSession::surfaceLabel() const
{
    if (m_nodeIndex.contains(m_surfaceNodeId) && m_nodes[m_nodeIndex.value(m_surfaceNodeId)].furnitureRole == "lid")
        return QStringLiteral("盒盖上表面");
    return m_surfaceContext.value("binding").toObject().value("surface") == "bottom"
        ? QStringLiteral("前板外表面") : QStringLiteral("上表面");
}

QString Scene3dSession::surfaceScopeLabel() const
{
    return m_surfaceContext.value("binding").toObject().value("scope").toString() == "definition"
        ? QStringLiteral("随定义共享到全部实例") : QStringLiteral("仅此部件实例");
}

QVariantMap Scene3dSession::surfaceBounds() const
{
    return m_surfaceContext.value("binding").toObject().value("boundsMm").toObject().toVariantMap();
}

QString Scene3dSession::surfaceOutline() const
{
    if (!surfaceEditing() || !m_nodeIndex.contains(m_surfaceNodeId)) return {};
    const auto &node = m_nodes[m_nodeIndex.value(m_surfaceNodeId)];
    const auto mesh = m_meshes.value(node.assetHash);
    if (!mesh) return {};
    QMatrix4x4 frame;
    const auto values = m_surfaceContext.value("binding").toObject().value("planeToDefinition").toArray();
    if (values.size() != 16) return {};
    for (int i = 0; i < 16; ++i) frame(i%4,i/4) = values[i].toDouble();
    const auto inverse = frame.inverted();
    QPainterPath face; face.setFillRule(Qt::WindingFill);
    // Project only triangles on the chosen extrusion face. The mesh supplies
    // real finger joints and holes, without creating editable/CAM objects.
    for (int i = 0; i + 2 < mesh->indices.size(); i += 3) {
        QVector3D points[3]; bool planar = true;
        for (int j = 0; j < 3; ++j) {
            points[j] = inverse.map(mesh->positions[mesh->indices[i+j]]);
            planar &= qAbs(points[j].z()) < 1e-4;
        }
        if (!planar) continue;
        if (QVector3D::crossProduct(points[1]-points[0], points[2]-points[0]).z() < 0) std::swap(points[1], points[2]);
        face.addPolygon(QPolygonF{points[0].toPointF(), points[1].toPointF(), points[2].toPointF()}); face.closeSubpath();
    }
    QStringList paths;
    for (const auto &polygon : face.simplified().toSubpathPolygons()) {
        for (int i = 0; i < polygon.size(); ++i)
            paths.append(QStringLiteral("%1%2 %3").arg(i ? "L" : "M").arg(polygon[i].x(),0,'g',12).arg(polygon[i].y(),0,'g',12));
        paths.append("Z");
    }
    return paths.join(' ');
}

QVariantList Scene3dSession::surfaceObjects() const
{
    if (!m_project || !surfaceEditing()) return {};
    const auto ids = m_surfaceContext.value("binding").toObject().value("objectIds").toArray();
    QVariantList objects;
    for (const auto &value : m_project->sceneObjects())
        if (ids.contains(QJsonValue::fromVariant(value.toMap().value("id")))) objects.append(value);
    return objects;
}

void Scene3dSession::synchronizeSurface()
{
    if (!surfaceEditing()) return;
    if (!m_nodeIndex.contains(m_surfaceNodeId)) { endSurfaceEdit(); return; }
    const auto &node = m_nodes[m_nodeIndex.value(m_surfaceNodeId)];
    const auto capability = surfaceCapability(node.id);
    if (!capability.value("editable").toBool()) { endSurfaceEdit(); return; }
    const bool front = furnitureKind() == "finger-joint-box" && node.furnitureRole == "front";
    const QString surface = front ? "bottom" : "top";
    const auto bindings = m_project->space3d().value("surfaceBindings").toArray();
    QJsonObject existing;
    for (const auto &value : bindings) {
        const auto binding = value.toObject();
        if (binding.value("surface").toString() != surface) continue;
        const bool target = binding.value("scope").toString() == "instance"
            ? binding.value("nodeId").toString() == node.id : binding.value("definitionId").toString() == node.definitionId;
        if (!target) continue;
        if (binding.value("id") == m_surfaceContext.value("id")) { existing = binding; break; }
        if (m_surfaceContext.isEmpty() && existing.isEmpty()) existing = binding;
    }
    if (!existing.isEmpty()) {
        const auto id = existing.take("id");
        m_surfaceContext = {{"id", id}, {"binding", existing}};
    } else {
        const auto low = node.bounds.value("min").toArray(), high = node.bounds.value("max").toArray();
        if (low.size() != 3 || high.size() != 3) { endSurfaceEdit(); return; }
        const double width = high[0].toDouble()-low[0].toDouble();
        const double height = high[1].toDouble()-low[1].toDouble();
        // The box front exterior is the extrusion bottom; flip X/Z to preserve outward text orientation.
        const QJsonArray frame = front ? QJsonArray{-1,0,0,0,0,1,0,0,0,0,-1,0,high[0],low[1],low[2],1}
            : QJsonArray{1,0,0,0,0,1,0,0,0,0,1,0,low[0],low[1],high[2],1};
        int instances = 0;
        for (const auto &candidate : m_nodes) if (candidate.definitionId == node.definitionId) ++instances;
        const bool shared = furnitureKind() == "single-sheet-table" && instances == 1;
        QJsonObject binding{{"surface", surface}, {"planeToDefinition", frame},
            {"boundsMm", QJsonObject{{"min", QJsonArray{0,0}},
                {"max", QJsonArray{width,height}}}},
            {"objectIds", QJsonArray{}}, {"scope", shared ? "definition" : "instance"},
            {"applyToAllInstances", shared}};
        binding.insert(shared ? "definitionId" : "nodeId", shared ? node.definitionId : node.id);
        const auto id = m_surfaceContext.value("id").toString(QUuid::createUuid().toString(QUuid::WithoutBraces));
        m_surfaceContext = {{"id", id}, {"binding", binding}};
    }
    emit surfaceChanged();
}

void Scene3dSession::rebuildSurfaceArtworks()
{
    m_surfaceArtworks.clear();
    if (!m_project) return;
    const auto objects = m_project->sceneObjects();
    for (const auto &value : m_project->space3d().value("surfaceBindings").toArray()) {
        const auto binding = value.toObject();
        const auto ids = binding.value("objectIds").toArray();
        QVariantList artwork;
        for (const auto &object : objects)
            if (ids.contains(QJsonValue::fromVariant(object.toMap().value("id")))) artwork.append(object);
        const auto bounds = binding.value("boundsMm").toObject();
        const auto low = bounds.value("min").toArray(), high = bounds.value("max").toArray();
        const auto frame = binding.value("planeToDefinition").toArray();
        if (low.size() != 2 || high.size() != 2 || frame.size() != 16 || artwork.isEmpty()) continue;
        SurfaceArtwork surface;
        surface.id = binding.value("id").toString();
        surface.nodeId = binding.value("nodeId").toString();
        surface.definitionId = binding.value("definitionId").toString();
        surface.textureKey = QStringLiteral("surface:%1:%2:%3").arg(m_root).arg(m_revision).arg(surface.id);
        surface.bounds = QRectF(QPointF(low[0].toDouble(),low[1].toDouble()),QPointF(high[0].toDouble(),high[1].toDouble()));
        for (int i = 0; i < 16; ++i) surface.planeToDefinition(i%4,i/4) = frame[i].toDouble();
        surface.texture = canvas::artworkTexture(artwork, surface.bounds);
        if (!surface.texture.isNull()) m_surfaceArtworks.append(std::move(surface));
    }
}

} // namespace cavo::scene3d
