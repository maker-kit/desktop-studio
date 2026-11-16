pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Cavo.Studio

ColumnLayout {
    id: root
    required property AppController controller
    required property bool editable
    readonly property var session: controller.scene3d
    readonly property bool box: session.furnitureKind === "finger-joint-box"
    spacing: 10
    Text { text: root.box ? "盒子尺寸 · mm" : "整桌尺寸 · mm"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.Medium }
    Repeater {
        model: root.box ? [{ key: "widthMm", label: "宽度 X" }, { key: "depthMm", label: "深度 Y" },
                { key: "heightMm", label: "高度 Z" }, { key: "materialThicknessMm", label: "板厚" },
                { key: "fingerWidthMm", label: "指接宽" }, { key: "fitClearanceMm", label: "间隙" }] :
               [{ key: "tableLengthMm", label: "长度 X" }, { key: "tableWidthMm", label: "深度 Y" },
                { key: "tableHeightMm", label: "高度 Z" }, { key: "materialThicknessMm", label: "板厚" }]
        RowLayout {
            id: row
            required property var modelData
            Layout.fillWidth: true
            Text { text: row.modelData.label; Layout.preferredWidth: 45; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
            StudioField {
                contextController: root.controller
                id: field
                objectName: "furniture-" + row.modelData.key
                property string editRoot: ""
                property double editRevision: 0
                property bool pendingEdit: false
                Layout.fillWidth: true
                text: String(root.session.furnitureParams[row.modelData.key] ?? "")
                enabled: root.editable && !!root.controller.project.scene3dCapabilities.parametricFurniture
                validator: DoubleValidator { bottom: row.modelData.key === "fitClearanceMm" ? 0 : 0.01; top: 100000; locale: "C" }
                onActiveFocusChanged: if (activeFocus) {
                    editRoot = root.controller.project.projectRoot
                    editRevision = root.session.revision
                    pendingEdit = false
                }
                onTextEdited: pendingEdit = true
                onEditingFinished: {
                    if (!editContextCurrent) return
                    if (pendingEdit && acceptableInput && enabled && editRoot === root.controller.project.projectRoot)
                        root.session.setFurnitureParameter(row.modelData.key, Number(text), editRevision)
                    pendingEdit = false
                    text = Qt.binding(function() { return String(root.session.furnitureParams[row.modelData.key] ?? "") })
                }
            }
        }
    }
    Text { Layout.fillWidth: true; text: "单张板材 · " + root.session.furnitureParams.sheetLengthMm + " × " + root.session.furnitureParams.sheetWidthMm + " mm"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
    Text { Layout.fillWidth: true; text: "改尺寸会重新生成板件，支持撤销与重做。"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
    Text { Layout.fillWidth: true; text: root.box ? "指接板式结构，实际材料配合与加工效果尚未验证。" : "名义榫卯结构，配合公差、刀具避让和承载尚未验证。"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
    Text { visible: root.controller.project.furnitureDiagnostics.length > 0; Layout.fillWidth: true; text: root.controller.project.furnitureDiagnostics.join("\n"); color: Theme.warning; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
}
