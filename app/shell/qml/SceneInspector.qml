pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Cavo.Studio

StudioScrollView {
    id: root
    required property AppController controller
    required property bool editable
    signal importModelRequested()
    readonly property var session: controller.scene3d
    readonly property var matrix: session.selectedTransform
    contentWidth: availableWidth
    function applyPosition(field) {
        if (!field.pendingEdit) return
        field.pendingEdit = false
        if (editable && field.acceptableInput && matrix.length === 16
                && field.editId === session.selectedNodeId && field.editRoot === controller.project.projectRoot) {
            const position = [matrix[12], matrix[13], matrix[14]]
            position[field.axis] = Number(field.text)
            session.setNodePosition(field.editId, field.editRevision, position[0], position[1], position[2])
        }
        field.text = Qt.binding(function() { return root.matrix.length === 16 ? String(root.matrix[12 + field.axis]) : "" })
    }
    component PositionField: StudioField {
        id: field
        required property int axis
        property string editId: ""
        property string editRoot: ""
        property double editRevision: 0
        property bool pendingEdit: false
        Layout.fillWidth: true
        enabled: root.editable
        text: root.matrix.length === 16 ? String(root.matrix[12 + axis]) : ""
        validator: DoubleValidator { locale: "C" }
        onActiveFocusChanged: if (activeFocus) {
            editId = root.session.selectedNodeId
            editRevision = root.session.revision
            editRoot = root.controller.project.projectRoot
            pendingEdit = false
        }
        onTextEdited: pendingEdit = true
        onEditingFinished: root.applyPosition(field)
    }
    ColumnLayout {
        width: root.availableWidth - 28
        x: 14
        spacing: 12
        Item { Layout.preferredHeight: 2 }
        FurnitureInspector { visible: root.session.hasFurniture; Layout.fillWidth: true; controller: root.controller; editable: root.editable }
        Repeater {
            model: root.session.nodes
            Button {
                id: nodeButton
                required property var modelData
                objectName: "sceneNode-" + modelData.id
                Layout.fillWidth: true
                implicitHeight: 32
                text: modelData.name || modelData.id
                readonly property bool selected: root.session.selectedNodeId === modelData.id
                leftPadding: 8 + Math.min(8, modelData.depth) * 12
                rightPadding: 8
                hoverEnabled: true
                contentItem: Text {
                    text: nodeButton.text
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    font.weight: nodeButton.modelData.depth === 0 ? Font.Medium : Font.Normal
                    color: nodeButton.selected ? Theme.accent : Theme.text
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }
                background: Rectangle { radius: 7; color: nodeButton.selected ? Theme.accentSoft : nodeButton.hovered ? Theme.surfaceRaised : "transparent"; border.color: nodeButton.visualFocus ? Theme.focusRing : "transparent" }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                Accessible.name: text
                onClicked: root.session.selectNode(modelData.id)
            }
        }
        ActionButton { objectName: "editTopSurface"; visible: root.session.canEditSurface; text: "编辑上表面"; iconName: "shapes"; compact: true; Layout.fillWidth: true; enabled: root.editable; onClicked: root.session.beginSurfaceEdit() }
        ActionButton { objectName: "importSceneModel"; text: "导入模型"; iconName: "plus"; compact: true; Layout.fillWidth: true; enabled: root.editable && !!root.controller.project.scene3dCapabilities.gltfImport; onClicked: root.importModelRequested() }
        Text { visible: root.matrix.length === 16; text: "局部位置 · mm"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.Medium }
        GridLayout {
            visible: root.matrix.length === 16
            columns: 2
            Layout.fillWidth: true
            Text { text: "X"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
            PositionField { objectName: "nodePositionX"; axis: 0 }
            Text { text: "Y"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
            PositionField { objectName: "nodePositionY"; axis: 1 }
            Text { text: "Z"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
            PositionField { objectName: "nodePositionZ"; axis: 2 }
        }
        Text { visible: root.matrix.length === 16; Layout.fillWidth: true; text: "相对父级原点，Z 向上。"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
        ActionButton { objectName: "centerGlassModel"; visible: root.session.hasPoints && root.matrix.length === 16; text: "放到玻璃中心"; iconName: "align-center-horizontal"; compact: true; Layout.fillWidth: true; enabled: root.editable && root.session.nodes.some(function(node) { return node.id === root.session.selectedNodeId && node.kind === "pointSet" }); onClicked: root.session.centerSelectedInMaterial(root.session.revision) }
        Text { visible: root.session.hasPoints; text: "透明玻璃 · 长方体"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.Medium }
        Text { visible: root.session.hasPoints; Layout.fillWidth: true; text: root.session.canPersistPointSetup ? root.session.pointSetupPersistent ? "尺寸与留距随工程保存，可撤销修改。" : "修改尺寸或生成预览后，材料设置将随工程保存。" : "当前 SDK 不支持保存材料设置，请更新 SDK。"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
        GridLayout {
            visible: root.session.hasPoints
            columns: 2
            Layout.fillWidth: true
            Repeater {
                model: ["宽 X", "深 Y", "高 Z"]
                RowLayout {
                    id: materialRow
                    required property int index
                    required property string modelData
                    Layout.columnSpan: 2
                    Layout.fillWidth: true
                    Text { text: materialRow.modelData; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; Layout.preferredWidth: 35 }
                    StudioField {
                        id: materialField
                        property string editRoot: ""
                        property double editRevision: 0
                        property bool pendingEdit: false
                        objectName: "glassSize" + materialRow.index
                        Layout.fillWidth: true
                        enabled: root.editable && !root.session.previewLocked && root.session.canPersistPointSetup
                        text: String(root.session.materialSize[materialRow.index])
                        validator: DoubleValidator { bottom: 0.01; top: 100000; locale: "C" }
                        onActiveFocusChanged: if (activeFocus) {
                            editRoot = root.controller.project.projectRoot
                            editRevision = root.session.revision
                            pendingEdit = false
                        }
                        onTextEdited: pendingEdit = true
                        onEditingFinished: {
                            if (pendingEdit && acceptableInput && enabled && editRoot === root.controller.project.projectRoot && editRevision === root.session.revision) {
                                const sizes = root.session.materialSize.slice()
                                sizes[materialRow.index] = Number(text)
                                root.session.setMaterialSize(sizes[0], sizes[1], sizes[2])
                            }
                            pendingEdit = false
                            text = Qt.binding(function() { return String(root.session.materialSize[materialRow.index]) })
                        }
                    }
                }
            }
        }
        Text { visible: root.session.previewLocked; Layout.fillWidth: true; text: "预览中，返回编辑后修改。"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
        Text { Layout.fillWidth: true; visible: !!root.session.error; text: root.session.error; color: Theme.danger; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
    }
}
