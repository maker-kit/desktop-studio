#pragma once

#include <QJsonArray>
#include <QJsonObject>

namespace cavo::project {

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
