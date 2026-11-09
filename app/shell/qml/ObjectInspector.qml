pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Cavo.Studio

StudioScrollView {
    id: root
    objectName: "objectInspector"
    required property AppController controller
    required property var selectedObject
    required property bool editable
    required property string dimensions
    signal deleteRequested()

    readonly property var selectedTransform: selectedObject && selectedObject.transform ? selectedObject.transform : []
    readonly property real selectedRotation: selectedTransform.length === 6
        ? Math.atan2(selectedTransform[1], selectedTransform[0]) * 180 / Math.PI : 0
    readonly property real selectedScale: selectedTransform.length === 6
        ? Math.hypot(selectedTransform[0], selectedTransform[1]) : 1

    function applyTransform() {
        if (!editable || !controller.selectedObjectId)
            return
        controller.setSelectedTransform(Number(objectXField.text), Number(objectYField.text),
                                        Number(objectScaleField.text), Number(objectRotationField.text))
    }

    contentWidth: availableWidth

    ColumnLayout {
        width: root.availableWidth - 28
        x: 14
        spacing: 10
        Item { Layout.preferredHeight: 2 }
        Text {
            text: root.controller.selectedObjectId && root.selectedObject && root.selectedObject.name
                  ? root.selectedObject.name : "点选画布中的对象"
            color: Theme.text
            font.family: Theme.fontFamily
            font.pixelSize: 12
            font.weight: Font.DemiBold
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
        }

        Text {
            visible: !root.editable && root.controller.project.revision > 0
            text: "当前参数只读，请在加工面板返回编辑。"
            color: Theme.textMuted
            font.family: Theme.fontFamily
            font.pixelSize: 11
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
        }

        Text { visible: !!root.selectedObject; text: "位置与变换"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.DemiBold; Layout.topMargin: 4 }
        GridLayout {
            visible: !!root.selectedObject
            columns: 2
            Layout.fillWidth: true
            columnSpacing: 7
            rowSpacing: 7

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 5
                Text { text: "位置 X · mm"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                StudioField {
                    id: objectXField
                    objectName: "objectXField"
                    Layout.fillWidth: true
                    enabled: !!root.controller.selectedObjectId && root.editable
                    text: root.selectedTransform.length === 6 ? Number(root.selectedTransform[4]).toFixed(1) : ""
                    validator: DoubleValidator { bottom: -10000; top: 10000 }
                    onEditingFinished: root.applyTransform()
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 5
                Text { text: "位置 Y · mm"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                StudioField {
                    id: objectYField
                    Layout.fillWidth: true
                    enabled: !!root.controller.selectedObjectId && root.editable
                    text: root.selectedTransform.length === 6 ? Number(root.selectedTransform[5]).toFixed(1) : ""
                    validator: DoubleValidator { bottom: -10000; top: 10000 }
                    onEditingFinished: root.applyTransform()
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 5
                Text { text: "等比缩放"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                StudioField {
                    id: objectScaleField
                    Layout.fillWidth: true
                    enabled: !!root.controller.selectedObjectId && root.editable
                    text: root.controller.selectedObjectId ? root.selectedScale.toFixed(3) : ""
                    validator: DoubleValidator { bottom: 0.001; top: 100 }
                    onEditingFinished: root.applyTransform()
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 5
                Text { text: "旋转 · °"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                StudioField {
                    id: objectRotationField
                    Layout.fillWidth: true
                    enabled: !!root.controller.selectedObjectId && root.editable
                    text: root.controller.selectedObjectId ? root.selectedRotation.toFixed(1) : ""
                    validator: DoubleValidator { bottom: -36000; top: 36000 }
                    onEditingFinished: root.applyTransform()
                }
            }
        }

        Text { visible: !!root.selectedObject; text: root.dimensions; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10; Layout.fillWidth: true; wrapMode: Text.WordWrap }
        GridLayout {
            visible: !!root.selectedObject
            columns: 2
            Layout.fillWidth: true
            columnSpacing: 7
            rowSpacing: 7
            ActionButton { text: "缩小"; compact: true; Layout.fillWidth: true; enabled: !!root.controller.selectedObjectId && root.editable; onClicked: root.controller.scaleSelectedObject(0.9) }
            ActionButton { text: "放大"; compact: true; Layout.fillWidth: true; enabled: !!root.controller.selectedObjectId && root.editable; onClicked: root.controller.scaleSelectedObject(1.1) }
            ActionButton { text: "左转 15°"; compact: true; Layout.fillWidth: true; enabled: !!root.controller.selectedObjectId && root.editable; onClicked: root.controller.rotateSelectedObject(-15) }
            ActionButton { text: "右转 15°"; compact: true; Layout.fillWidth: true; enabled: !!root.controller.selectedObjectId && root.editable; onClicked: root.controller.rotateSelectedObject(15) }
        }
        ActionButton {
            objectName: "deleteObjectButton"
            visible: !!root.selectedObject
            text: "删除对象"
            compact: true
            Layout.fillWidth: true
            enabled: !!root.controller.selectedObjectId && root.editable
            onClicked: root.deleteRequested()
        }
        Item { Layout.preferredHeight: 12 }
    }
}
