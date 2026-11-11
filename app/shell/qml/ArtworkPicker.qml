pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Effects
import Cavo.Studio

ColumnLayout {
    id: root
    objectName: "artworkPicker"
    required property AppController controller
    required property var selectedObject
    required property var selectionGeometry
    required property bool editable
    signal removeBorderRequested()
    readonly property var selectedBorder: selectedObject && selectedObject.border ? selectedObject.border : null
    readonly property bool selectedBorderSupported: !!selectedBorder && supportsBorder(selectedBorder.style.kind)
    readonly property var borderLaser: selectedBorder && selectedBorder.laser ? selectedBorder.laser : ({})
    readonly property bool borderTarget: !!selectedObject && ["path", "text", "image"].indexOf(selectedObject.kind) >= 0
        && selectionGeometry.objectId === selectedObject.id
        && selectionGeometry.localWidth > 0 && selectionGeometry.localHeight > 0
    readonly property bool selectedShape: !!selectedObject && selectedObject.kind === "path"
        && !(selectedObject.extensions && selectedObject.extensions.cavoRole)
    readonly property string selectedPattern: selectedShape && selectedObject.extensions
        ? selectedObject.extensions.cavoPattern || "" : ""
    readonly property string editBlockReason: controller.project.revision === 0 ? "请先打开工程"
        : controller.process.state === "ready" || controller.process.state === "generating"
            ? "返回编辑后可修改" : ""
    readonly property bool allBordersSupported: {
        const entries = controller.borderPreviews
        for (let i = 0; i < entries.length; ++i)
            if (!supportsBorder(entries[i].styleKind)) return false
        return true
    }
    spacing: 22

    function supportsBorder(kind) {
        return !!kind && controller.project.supportedBorderStyles.indexOf(kind) >= 0
    }
    function borderBlockReason(kind) {
        if (!supportsBorder(kind)) return "此版本尚未实现该样式"
        if (editBlockReason) return editBlockReason
        if (!borderTarget) return "请选择有面积的二维对象"
        if (["dash", "corners"].indexOf(kind) >= 0 && borderLaser.mode === "cut")
            return "此样式仅支持描线，请先将边框加工改为描线"
        if (kind === "wave" && selectedBorder && selectedBorder.paddingMm <= 0)
            return "波浪边框需要大于 0 的外间距"
        return ""
    }
    function chooseBorder(entry) {
        if (borderBlockReason(entry.styleKind)) return
        if (selectedBorder && selectedBorder.style.kind === entry.styleKind) return
        const padding = selectedBorder ? selectedBorder.paddingMm : 3
        const shortSide = Math.min(selectionGeometry.localWidth, selectionGeometry.localHeight) + 2 * padding
        const style = Object.assign({}, entry.style || {kind: entry.styleKind})
        if (style.kind === "wave") style.amplitudeMm = Math.min(style.amplitudeMm, padding, shortSide / 4)
        if (style.kind === "scallop") style.radiusMm = Math.min(style.radiusMm, shortSide / 2)
        if (style.kind === "corners") style.lengthMm = Math.min(style.lengthMm, shortSide / 2)
        controller.setSelectedBorder({
            style: style, paddingMm: padding,
            output: selectedBorder ? selectedBorder.output : false,
            laser: selectedBorder ? selectedBorder.laser : null
        })
    }

    Repeater {
        model: [
            { key: "pattern", title: "图案", items: root.controller.patterns },
            { key: "border", title: "边框", items: root.controller.borderPreviews }
        ]
        ColumnLayout {
            id: section
            required property var modelData
            objectName: section.modelData.key + "Section"
            Layout.fillWidth: true
            spacing: 11
            Rectangle {
                visible: section.modelData.key === "border"
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                Layout.bottomMargin: 7
                color: Theme.border
            }
            Text {
                text: section.modelData.title
                color: Theme.text
                font.family: Theme.fontFamily
                font.pixelSize: 12
                font.weight: Font.Medium
            }
            GridLayout {
                Layout.fillWidth: true
                columns: 3
                columnSpacing: 6
                rowSpacing: 6
                Repeater {
                    model: section.modelData.items
                    Item {
                        id: swatchCell
                        required property var modelData
                        Layout.fillWidth: true
                        Layout.preferredWidth: 60
                        implicitHeight: 60
                        Button {
                            id: swatch
                            readonly property var modelData: swatchCell.modelData
                            anchors.fill: parent
                            objectName: (section.modelData.key === "pattern" ? "pattern-" : "border-") + modelData.key
                            padding: 9
                            hoverEnabled: true
                            wheelEnabled: false
                            text: modelData.label
                            // The SDK snapshot owns selection, including repeated clicks on the current style.
                            checked: section.modelData.key === "pattern" ? root.selectedPattern === modelData.key
                                : !!root.selectedBorder && !!modelData.styleKind && root.selectedBorder.style.kind === modelData.styleKind
                            enabled: root.editable && (section.modelData.key === "pattern"
                                || !root.borderBlockReason(modelData.styleKind))
                            onClicked: {
                                if (section.modelData.key === "pattern") root.controller.applyPattern(modelData.key, root.selectionGeometry)
                                else root.chooseBorder(modelData)
                            }
                            Accessible.name: modelData.label
                            Accessible.description: section.modelData.key === "border" ? root.borderBlockReason(modelData.styleKind) : root.editBlockReason
                            contentItem: Item {
                                opacity: swatch.enabled ? 1 : 0.4
                                Image {
                                    id: thumbnail
                                    objectName: "artworkThumbnail"
                                    anchors.centerIn: parent
                                    width: 34
                                    height: 30
                                    source: swatch.modelData.thumbnail
                                    sourceSize.width: Math.ceil(width * Screen.devicePixelRatio)
                                    sourceSize.height: Math.ceil(height * Screen.devicePixelRatio)
                                    fillMode: Image.PreserveAspectFit
                                    visible: false
                                }
                                MultiEffect {
                                    anchors.fill: thumbnail
                                    source: thumbnail
                                    colorization: 1
                                    colorizationColor: swatch.checked ? Theme.accent : Theme.text
                                }
                            }
                            background: Rectangle {
                                radius: 8
                                color: swatch.checked ? Theme.accentSoft : swatch.hovered ? Theme.surfaceHover : Theme.surfaceRaised
                                border.color: swatch.checked || swatch.visualFocus ? Theme.accent : "transparent"
                            }
                        }
                        HoverHandler {
                            id: swatchHover
                            cursorShape: swatch.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        }
                        ToolTip {
                            id: swatchToolTip
                            objectName: "tooltip-" + swatch.objectName
                            visible: swatchHover.hovered
                            delay: 420
                            text: swatch.modelData.label + (swatch.Accessible.description ? " · " + swatch.Accessible.description : "")
                            background: Rectangle { color: "#11151B"; radius: 6 }
                            contentItem: Text { text: swatchToolTip.text; color: "#FFFFFF"; font.family: Theme.fontFamily; font.pixelSize: 11 }
                        }
                    }
                }
            }
            ActionButton {
                visible: section.modelData.key === "border"
                objectName: section.modelData.key === "border" ? "removeBorderButton" : ""
                text: "无边框"
                compact: true
                implicitHeight: 30
                wheelEnabled: false
                Layout.fillWidth: true
                Layout.topMargin: 8
                enabled: root.editable && root.selectedBorderSupported
                onClicked: root.removeBorderRequested()
            }
            Text {
                objectName: section.modelData.key + "PickerCaption"
                visible: !!root.editBlockReason || (section.modelData.key === "border" && !root.borderTarget)
                Layout.fillWidth: true
                Layout.topMargin: 10
                Layout.leftMargin: 2
                Layout.rightMargin: 2
                text: root.editBlockReason ? root.editBlockReason
                    : root.controller.project.supportedBorderStyles.length === 0 ? "当前版本尚未实现边框"
                    : !root.borderTarget ? "请选择有面积的二维对象"
                    : root.allBordersSupported ? "选择边框样式" : "选择边框样式，灰色样式尚未实现"
                color: Theme.textMuted
                font.family: Theme.fontFamily
                font.pixelSize: 11
                wrapMode: Text.WordWrap
            }
        }
    }
}
