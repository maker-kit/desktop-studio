#pragma once

#include <QJsonArray>
#include <QJsonObject>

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
