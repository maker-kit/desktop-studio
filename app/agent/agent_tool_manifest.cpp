#include "app/agent/agent_tool_manifest.h"
#include <QJsonArray>

namespace cavo::agent {
QJsonObject studioToolManifest()
{
    // The host strictly validates field values and scope before SDK dispatch.
    // Keep discoverable field types without duplicating those runtime rules.
    const QJsonObject textStyle{{"type", "object"},
        {"properties", QJsonObject{{"sizeMm", QJsonObject{{"type", "number"}}},
            {"letterSpacingMm", QJsonObject{{"type", "number"}}},
            {"lineHeight", QJsonObject{{"type", "number"}}},
            {"alignment", QJsonObject{{"type", "string"}, {"description", "start|center|end"}}}}}};
    QJsonArray tools{
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__studio__status")},
                    {QStringLiteral("description"), QStringLiteral("Studio.")},
                    {QStringLiteral("input_schema"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}}},
                    {QStringLiteral("effect"), QStringLiteral("read_only")},
                    {QStringLiteral("timeout_ms"), 5000}},
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__device__status")},
                    {QStringLiteral("description"), QStringLiteral("Device/job.")},
                    {QStringLiteral("input_schema"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}}},
                    {QStringLiteral("effect"), QStringLiteral("read_only")},
                    {QStringLiteral("timeout_ms"), 5000}},
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__community__status")},
                    {QStringLiteral("description"), QStringLiteral("Community.")},
                    {QStringLiteral("input_schema"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}}},
                    {QStringLiteral("effect"), QStringLiteral("read_only")},
                    {QStringLiteral("timeout_ms"), 5000}},
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__project__scene")},
                    {QStringLiteral("description"), QStringLiteral("Scene; detail:geometry; ink_object_id:strokes.")},
                    {QStringLiteral("input_schema"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                        {"properties", QJsonObject{{"detail", QJsonObject{{"type", "boolean"}}},
                            {"ink_object_id", QJsonObject{{"type", "string"}, {"minLength", 1}}}}}}},
                    {QStringLiteral("effect"), QStringLiteral("read_only")},
                    {QStringLiteral("timeout_ms"), 10000}},
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__project__apply")},
                    {QStringLiteral("description"), QStringLiteral("2D/surface: text=new; object_id+text/text_style/transform=update. SDK shapes, no outlineD. transform:[a,b,c,d,x,y]mm; edits:kind+id/ids. ink:{id?,expectedSourceAssetHash?,boundsMm:[x,y,w,h],dpi?,strokes:[{points:[[x,y,pressure0..1]],widthMm,rgba16:[r,g,b,a]0..65535,eraser}]}. Glass:set3dNodeTransform/setPointEngravingSetup.")},
                    {QStringLiteral("input_schema"), QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("object")},
                        {QStringLiteral("required"), QJsonArray{QStringLiteral("expected_revision")}},
                        {QStringLiteral("properties"), QJsonObject{
                            {"ink", QJsonObject{{"type", "object"}}},
                            {"text", QJsonObject{{"type", "string"}, {"minLength", 1}}},
                            {"object_id", QJsonObject{{"type", "string"}, {"minLength", 1}}},
                            {"text_style", textStyle},
                            {"transform", QJsonObject{{"type", "array"}, {"minItems", 6}, {"maxItems", 6}, {"items", QJsonObject{{"type", "number"}}}}},
                            {QStringLiteral("expected_revision"), QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")}}},
                            {QStringLiteral("edits"), QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                                                                  {QStringLiteral("minItems"), 1},
                                                                  {QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}}}}}}}}},
                    {QStringLiteral("effect"), QStringLiteral("side_effect")},
                    {QStringLiteral("timeout_ms"), 15000}},
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__project__check")},
                    {QStringLiteral("description"), QStringLiteral("Read workspace.")},
                    {QStringLiteral("input_schema"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}}},
                    {QStringLiteral("effect"), QStringLiteral("read_only")},
                    {QStringLiteral("timeout_ms"), 10000}},
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__project__checkout")},
                    {QStringLiteral("description"), QStringLiteral("Checkout.")},
                    {QStringLiteral("input_schema"), QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("object")},
                        {QStringLiteral("required"), QJsonArray{QStringLiteral("expected_revision")}},
                        {QStringLiteral("properties"), QJsonObject{
                            {QStringLiteral("expected_revision"), QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")}}}}}}},
                    {QStringLiteral("effect"), QStringLiteral("side_effect")},
                    {QStringLiteral("timeout_ms"), 15000}},
        QJsonObject{{QStringLiteral("name"), QStringLiteral("mako__project__refresh")},
                    {QStringLiteral("description"), QStringLiteral("Commit; undoable.")},
                    {QStringLiteral("input_schema"), QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("object")},
                        {QStringLiteral("required"), QJsonArray{QStringLiteral("expected_revision"), QStringLiteral("workspace_base_token")}},
                        {QStringLiteral("properties"), QJsonObject{
                            {QStringLiteral("expected_revision"), QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")}}},
                            {QStringLiteral("workspace_base_token"), QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                                                                                  {QStringLiteral("minLength"), 1}}}}}}},
                    {QStringLiteral("effect"), QStringLiteral("side_effect")},
                    {QStringLiteral("timeout_ms"), 15000}}};

    const QJsonObject revision{{"type", "integer"}};
    const auto choice = [](QJsonArray values) { return QJsonObject{{"type", "string"}, {"enum", values}}; };
    const auto add = [&](const QString &name, const QString &description, QJsonObject properties,
                         QJsonArray required, bool readOnly = false) {
        if (!readOnly) { properties.insert("expected_revision", revision); required.append("expected_revision"); }
        tools.append(QJsonObject{{"name", name}, {"description", description},
            {"input_schema", QJsonObject{{"type", "object"}, {"properties", properties}, {"required", required}}},
            {"effect", readOnly ? "read_only" : "side_effect"}, {"timeout_ms", readOnly ? 5000 : 60000}});
    };
    add("mako__furniture__generate",
        "params:table patch(mm) XOR design:{kind:fingerJointBox,id,widthMm,depthMm,heightMm,materialThicknessMm,"
        "fingerWidthMm,fitClearanceMm,lid:{kind:none} OR {kind:removable,clearanceMm:0.2},holeArrays:[],sheetLengthMm,sheetWidthMm,layoutGapMm,"
        "virtualLaserCut?:{materialId,powerPercent,feedMmMin,repeat,airAssist}}. "
        "proposal:new+Apply; edit:same id; unselect dimensions; selected_part:front holes.",
        {{"scope", choice({"whole_project", "selected_part"})}, {"node_id", QJsonObject{{"type", "string"}}}, {"action", choice({"proposal", "edit"})}, {"params", QJsonObject{{"type", "object"}}},
         {"design", QJsonObject{{"type", "object"}}}}, {"scope"});
    add("mako__project__history", "History.",
        {{"action", choice({"undo", "redo", "save"})}}, {"action"});
    add("mako__scene__view", "View; surface before text.",
        {{"mode", choice({"whole", "explode", "layout", "assembly", "surface"})}, {"node_id", QJsonObject{{"type", "string"}}},
         {"explosion", QJsonObject{{"type", "number"}, {"minimum", 0}, {"maximum", 1}}},
         {"assembly_step", QJsonObject{{"type", "integer"}, {"minimum", 0}}}}, {"mode"});
    add("mako__cam__status", "CAM status.", {}, {}, true);
    add("mako__cam__generate", "Router/glass:preview; glass:node_id+SDK setup. nameplate:offline2D; surface:active; box:virtualLaserCut.",
        {{"kind", choice({"table_router", "box_virtual", "nameplate", "selected_surface", "glass_points"})},
         {"node_id", QJsonObject{{"type", "string"}, {"minLength", 1}}},
         {"scope", choice({"whole_project", "selected_surface"})},
         {"tool_diameter_mm", QJsonObject{{"type", "number"}, {"minimum", 1}, {"maximum", 8}}},
         {"step_down_mm", QJsonObject{{"type", "number"}, {"minimum", 1}, {"maximum", 5}}}}, {"kind", "scope"});
    add("mako__cam__edit", "CAM edit.",
        {{"action", choice({"cancel", "return_to_edit"})}}, {"action"});
    return {{"schema_version",1},{"provider","mako-tools"},{"tools",tools}};
}
}
