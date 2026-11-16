#include "app/agent/agent_tool_manifest.h"
#include <QJsonArray>

namespace cavo::agent {
QJsonObject studioToolManifest()
{
    QJsonArray tools{
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__studio__status")},
                    {QStringLiteral("description"), QStringLiteral("Read project, selection and workflow.")},
                    {QStringLiteral("input_schema"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}}},
                    {QStringLiteral("effect"), QStringLiteral("read_only")},
                    {QStringLiteral("timeout_ms"), 5000}},
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__device__status")},
                    {QStringLiteral("description"), QStringLiteral("Read device connection and job state.")},
                    {QStringLiteral("input_schema"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}}},
                    {QStringLiteral("effect"), QStringLiteral("read_only")},
                    {QStringLiteral("timeout_ms"), 5000}},
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__community__status")},
                    {QStringLiteral("description"), QStringLiteral("Read community availability.")},
                    {QStringLiteral("input_schema"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}}},
                    {QStringLiteral("effect"), QStringLiteral("read_only")},
                    {QStringLiteral("timeout_ms"), 5000}},
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__project__scene")},
                    {QStringLiteral("description"), QStringLiteral("Read SDK scene and revision.")},
                    {QStringLiteral("input_schema"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}}},
                    {QStringLiteral("effect"), QStringLiteral("read_only")},
                    {QStringLiteral("timeout_ms"), 10000}},
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__project__apply")},
                    {QStringLiteral("description"), QStringLiteral("Apply SDK edits atomically at expected_revision.")},
                    {QStringLiteral("input_schema"), QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("object")},
                        {QStringLiteral("required"), QJsonArray{QStringLiteral("expected_revision"), QStringLiteral("edits")}},
                        {QStringLiteral("properties"), QJsonObject{
                            {QStringLiteral("expected_revision"), QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")},
                                                                              {QStringLiteral("minimum"), 1}}},
                            {QStringLiteral("edits"), QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                                                                  {QStringLiteral("minItems"), 1},
                                                                  {QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}}}}}}}}},
                    {QStringLiteral("effect"), QStringLiteral("side_effect")},
                    {QStringLiteral("timeout_ms"), 15000}},
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__project__check")},
                    {QStringLiteral("description"), QStringLiteral("Check SDK workspace changes.")},
                    {QStringLiteral("input_schema"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}}},
                    {QStringLiteral("effect"), QStringLiteral("read_only")},
                    {QStringLiteral("timeout_ms"), 10000}},
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__project__checkout")},
                    {QStringLiteral("description"), QStringLiteral("Checkout SDK workspace at expected_revision.")},
                    {QStringLiteral("input_schema"), QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("object")},
                        {QStringLiteral("required"), QJsonArray{QStringLiteral("expected_revision")}},
                        {QStringLiteral("properties"), QJsonObject{
                            {QStringLiteral("expected_revision"), QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")},
                                                                              {QStringLiteral("minimum"), 1}}}}}}},
                    {QStringLiteral("effect"), QStringLiteral("side_effect")},
                    {QStringLiteral("timeout_ms"), 15000}},
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__project__refresh")},
                    {QStringLiteral("description"), QStringLiteral("Refresh SDK workspace as one undo checkpoint.")},
                    {QStringLiteral("input_schema"), QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("object")},
                        {QStringLiteral("required"), QJsonArray{QStringLiteral("expected_revision"), QStringLiteral("workspace_base_token")}},
                        {QStringLiteral("properties"), QJsonObject{
                            {QStringLiteral("expected_revision"), QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")},
                                                                              {QStringLiteral("minimum"), 1}}},
                            {QStringLiteral("workspace_base_token"), QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                                                                                  {QStringLiteral("minLength"), 1}}}}}}},
                    {QStringLiteral("effect"), QStringLiteral("side_effect")},
                    {QStringLiteral("timeout_ms"), 15000}}};

    const QJsonObject revision{{"type", "integer"}, {"minimum", 1}};
    const auto choice = [](QJsonArray values) { return QJsonObject{{"type", "string"}, {"enum", values}}; };
    const auto add = [&](const QString &name, const QString &description, QJsonObject properties,
                         QJsonArray required, bool readOnly = false) {
        if (!readOnly) { properties.insert("expected_revision", revision); required.append("expected_revision"); }
        tools.append(QJsonObject{{"name", name}, {"description", description},
            {"input_schema", QJsonObject{{"type", "object"}, {"properties", properties}, {"required", required}}},
            {"effect", readOnly ? "read_only" : "side_effect"}, {"timeout_ms", readOnly ? 5000 : 60000}});
    };
    add("mako__furniture__generate",
        "Exactly one: table params patch in mm; or design:{kind:fingerJointBox,id,widthMm,depthMm,heightMm,materialThicknessMm,"
        "fingerWidthMm,fitClearanceMm,lid:{kind:none|removable},holeArrays:[],sheetLengthMm,sheetWidthMm,layoutGapMm}. "
        "Optional virtualLaserCut:{materialId,powerPercent,feedMmMin,repeat,airAssist}.",
        {{"scope", choice({"whole_project"})}, {"params", QJsonObject{{"type", "object"}}},
         {"design", QJsonObject{{"type", "object"}}}}, {"scope"});
    add("mako__project__history", "Undo, redo or save; wait for SDK completion.",
        {{"action", choice({"undo", "redo", "save"})}}, {"action"});
    add("mako__scene__view", "Switch furniture view; no geometry change.",
        {{"mode", choice({"whole", "explode", "layout", "assembly"})},
         {"explosion", QJsonObject{{"type", "number"}, {"minimum", 0}, {"maximum", 1}}},
         {"assembly_step", QJsonObject{{"type", "integer"}, {"minimum", 0}, {"maximum", 3}}}}, {"mode"});
    add("mako__cam__status", "Read CAM state and virtual validation.", {}, {}, true);
    add("mako__cam__generate", "Wait for actual CAM. Table router is preview-only. Nameplate needs confirmed layout; "
        "surface needs active surface; box needs explicit virtualLaserCut. No device start.",
        {{"kind", choice({"table_router", "box_virtual", "nameplate", "selected_surface"})},
         {"scope", choice({"whole_project", "selected_surface"})},
         {"tool_diameter_mm", QJsonObject{{"type", "number"}, {"minimum", 1}, {"maximum", 8}}},
         {"step_down_mm", QJsonObject{{"type", "number"}, {"minimum", 1}, {"maximum", 5}}}}, {"kind", "scope"});
    add("mako__cam__edit", "Cancel CAM or return to editing.",
        {{"action", choice({"cancel", "return_to_edit"})}}, {"action"});
    return {{"schema_version",1},{"provider","mako-tools"},{"tools",tools}};
}
}
