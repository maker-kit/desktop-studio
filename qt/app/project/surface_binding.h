#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QHash>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace cavo::project {

// Canvas coordinates are X-right / Y-down. The normal is independent of the
// U/V cross product: furniture nodes can themselves have a negative determinant.
inline QJsonArray canvasSurfaceFrame(const QJsonArray &low, const QJsonArray &high, bool bottom)
{
    return QJsonArray{1,0,0,0, 0,-1,0,0, 0,0,bottom ? -1 : 1,0,
        low[0],high[1],bottom ? low[2] : high[2],1};
}

inline bool supportsSurfacePlan(const QJsonObject &capability)
{
    return capability.value("requestField") == "surfaceBindingId" && capability.value("planSchemaVersion") == 2
        && capability.value("coordinateSpace") == "surface-local" && capability.value("physicalMachine") == false;
}

inline bool supportsSurfaceJob(const QJsonObject &capability)
{
    return supportsSurfacePlan(capability) && capability.value("unit") == "mm"
        && capability.value("placement") == "surfacePlacement-v1" && capability.value("jobReader") == true
        && capability.value("jobSha256") == true && capability.value("validation") == "virtual-runtime-only"
        && capability.value("profile").toObject() == QJsonObject{{"id", "cavo-virtual-c-v1"}, {"version", "1"}};
}

// Verify SDK placement against the authoritative scene. These matrices are
// evidence only: the host never converts surface-local toolpaths to sheet/world.
inline bool surfacePlacementMatches(const QJsonObject &plan, const QJsonObject &scene)
{
    const auto finite = [](const QJsonArray &values, int count) {
        if (values.size() != count) return false;
        for (const auto &v : values) if (!v.isDouble() || !std::isfinite(v.toDouble())) return false;
        return true;
    };
    const auto space = scene.value("space3d").toObject();
    const auto binding = plan.value("surfaceBinding").toObject();
    bool bound = false;
    for (const auto &value : space.value("surfaceBindings").toArray()) bound |= value.toObject() == binding;
    if (!bound || binding.value("id").toString().isEmpty()) return false;
    QHash<QString, QJsonObject> nodes;
    for (const auto &value : space.value("nodes").toArray()) nodes.insert(value.toObject().value("id").toString(), value.toObject());
    const auto definition = binding.value("scope") == "instance"
        ? nodes.value(binding.value("nodeId").toString()).value("definitionId").toString() : binding.value("definitionId").toString();
    const auto placement = plan.value("surfacePlacement").toObject();
    const auto plane = binding.value("planeToDefinition").toArray();
    const auto axes = placement.value("axes").toObject(), origin = placement.value("origin").toObject();
    if (definition.isEmpty() || !finite(plane, 16) || placement.value("schemaVersion") != 1
        || placement.value("coordinateSpace") != "surface-local" || placement.value("unit") != "mm"
        || placement.value("targetDefinitionId") != definition || origin.value("kind") != "binding-plane"
        || origin.value("uvMm").toArray() != QJsonArray{0,0}
        || axes.value("uInDefinition").toArray() != QJsonArray{plane[0],plane[1],plane[2]}
        || axes.value("vInDefinition").toArray() != QJsonArray{plane[4],plane[5],plane[6]}
        || axes.value("outwardInDefinition").toArray() != QJsonArray{plane[8],plane[9],plane[10]}) return false;
    QSet<QString> expected, found;
    for (const auto &node : nodes)
        if (node.value("definitionId") == definition && (binding.value("scope") == "definition" || node.value("id") == binding.value("nodeId")))
            expected.insert(node.value("id").toString());
    for (const auto &value : placement.value("instances").toArray()) {
        const auto instance = value.toObject(); const auto id = instance.value("nodeId").toString();
        if (!expected.contains(id) || found.contains(id)) return false;
        found.insert(id);
        QJsonArray world{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
        QSet<QString> visited; auto ancestor = id;
        while (!ancestor.isEmpty()) {
            if (!nodes.contains(ancestor) || visited.contains(ancestor)) return false;
            visited.insert(ancestor); const auto node = nodes.value(ancestor);
            const auto local = node.value("localTransform").toArray(); if (!finite(local,16)) return false;
            QJsonArray product;
            for (int col = 0; col < 4; ++col) for (int row = 0; row < 4; ++row) {
                double sum = 0; for (int k = 0; k < 4; ++k) sum += local[k*4+row].toDouble()*world[col*4+k].toDouble();
                product.append(sum);
            }
            world = product; ancestor = node.value("parentId").toString();
        }
        const auto actual = instance.value("definitionToWorld").toArray(); if (!finite(actual,16)) return false;
        for (int i = 0; i < 16; ++i)
            if (std::abs(actual[i].toDouble()-world[i].toDouble()) > 1e-9*std::max(1.0,std::abs(world[i].toDouble()))) return false;
        const auto n = [&](int i) { return world[i].toDouble(); };
        const auto determinant = n(0)*(n(5)*n(10)-n(9)*n(6))-n(4)*(n(1)*n(10)-n(9)*n(2))+n(8)*(n(1)*n(6)-n(5)*n(2));
        if (!instance.value("mirrored").isBool() || instance.value("mirrored").toBool() != (determinant < 0)) return false;
    }
    if (expected.isEmpty() || found != expected) return false;
    if (placement.contains("sheetLayout")) {
        const auto sheet = placement.value("sheetLayout").toObject(); bool audited = false;
        QJsonObject target;
        for (const auto &value : space.value("definitions").toArray())
            if (value.toObject().value("id") == definition) target = value.toObject();
        const auto extension = target.value("extensions").toObject();
        if (sheet.value("mapping") != "audited-finger-joint-translation-v1" || sheet.value("executionCoordinates") != false
            || sheet.value("generatorId") != "finger-joint-box" || sheet.value("partId") != extension.value("partId")
            || !finite(sheet.value("surfaceToSheet").toArray(),6) || !finite(sheet.value("definitionToSheet").toArray(),6)) return false;
        for (const auto &value : scene.value("layers").toArray()) {
            const auto audit = value.toObject().value("cavoFurnitureLayout").toObject();
            if (audit.value("layoutId") != sheet.value("layoutId") || audit.value("generator").toObject().value("id") != sheet.value("generatorId")
                || audit.value("generator").toObject().value("version") != sheet.value("generatorVersion") || audit.value("sheetBoundsMm") != sheet.value("sheetBoundsMm")) continue;
            for (const auto &part : audit.value("parts").toArray())
                audited |= part.toObject().value("partId") == sheet.value("partId") && part.toObject().value("layoutObjectId") == sheet.value("layoutObjectId");
        }
        if (!audited) return false;
    }
    return true;
}

inline QJsonArray objectCreationEdits(const QJsonObject &object, const QJsonObject &surface)
{
    QJsonArray edits{QJsonObject{{"kind", "addObject"}, {"object", object}}};
    if (!surface.isEmpty()) {
        auto binding = surface.value("binding").toObject();
        auto ids = binding.value("objectIds").toArray();
        ids.append(object.value("id"));
        binding.insert("objectIds", ids);
        edits.append(QJsonObject{{"kind", "setSurfaceBinding"}, {"id", surface.value("id")}, {"binding", binding}});
    }
    return edits;
}

} // namespace cavo::project
