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
    readonly property bool solidSupported: controller.project.supportedBorderStyles.indexOf("solid") >= 0
    readonly property var selectedBorder: selectedObject && selectedObject.border ? selectedObject.border : null
    readonly property var borderLaser: selectedBorder && selectedBorder.laser ? selectedBorder.laser : ({})
    readonly property bool borderTarget: !!selectedObject && ["path", "text", "image"].indexOf(selectedObject.kind) >= 0
        && selectionGeometry.objectId === selectedObject.id
        && selectionGeometry.localWidth > 0 && selectionGeometry.localHeight > 0
    readonly property bool selectedShape: !!selectedObject && selectedObject.kind === "path"
        && !(selectedObject.extensions && selectedObject.extensions.cavoRole)
    readonly property string selectedPattern: selectedShape && selectedObject.extensions
        ? selectedObject.extensions.cavoPattern || "" : ""
    spacing: 18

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
            spacing: 10
            function updateBorder(output, mode) {
                if (!root.editable || !root.selectedBorder || !root.borderTarget) return
                if (!borderPadding.acceptableInput || (output && (!borderPower.acceptableInput
                    || !borderFeed.acceptableInput || !borderRepeat.acceptableInput))) return
                root.controller.setSelectedBorder({
                    style: {kind: "solid"}, paddingMm: Number(borderPadding.text), output: output,
                    laser: output ? {mode: mode || root.borderLaser.mode || "engraveLine",
                        powerPercent: Number(borderPower.text), feedMmMin: Number(borderFeed.text),
                        repeat: Number(borderRepeat.text), airAssist: root.borderLaser.airAssist || false} : null
                })
            }
            Text {
                text: section.modelData.title
                color: Theme.text
                font.family: Theme.fontFamily
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }
            GridLayout {
                Layout.fillWidth: true
                columns: 3
                columnSpacing: 6
                rowSpacing: 6
                Repeater {
                    model: section.modelData.items
                    Button {
                        id: swatch
                        required property var modelData
                        objectName: (section.modelData.key === "pattern" ? "pattern-" : "border-") + modelData.key
                        Layout.fillWidth: true
                        Layout.preferredWidth: 60
                        implicitHeight: 60
                        padding: 9
                        hoverEnabled: true
                        wheelEnabled: false
                        text: modelData.label
                        // The SDK snapshot owns selection, including repeated clicks on the current style.
                        checked: section.modelData.key === "pattern" ? root.selectedPattern === modelData.key
                            : !!root.selectedBorder && !!modelData.styleKind && root.selectedBorder.style.kind === modelData.styleKind
                        enabled: root.editable && (section.modelData.key === "pattern"
                            || (root.solidSupported && root.borderTarget && modelData.styleKind === "solid"))
                        onClicked: {
                            if (section.modelData.key === "pattern") root.controller.applyPattern(modelData.key, root.selectionGeometry)
                            else if (!root.selectedBorder) root.controller.setSelectedBorder({
                                style: {kind: modelData.styleKind}, paddingMm: 3, output: false, laser: null
                            })
                        }
                        Accessible.name: modelData.label
                        Accessible.description: section.modelData.key === "border" && modelData.styleKind !== "solid" ? "此样式尚未支持" : ""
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
                        HoverHandler { cursorShape: swatch.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor }
                        ToolTip {
                            id: swatchToolTip
                            visible: swatch.hovered
                            delay: 420
                            text: swatch.modelData.label + (section.modelData.key === "border" && swatch.modelData.styleKind !== "solid" ? " · 尚未支持" : "")
                            background: Rectangle { color: "#11151B"; radius: 6 }
                            contentItem: Text { text: swatchToolTip.text; color: "#FFFFFF"; font.family: Theme.fontFamily; font.pixelSize: 11 }
                        }
                    }
                }
            }
            ColumnLayout {
                visible: section.modelData.key === "border" && !!root.selectedBorder
                Layout.fillWidth: true
                enabled: root.editable && root.solidSupported && root.borderTarget
                spacing: 8
                RowLayout {
                    Layout.fillWidth: true
                    Text { text: "外间距 mm"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                    StudioField {
                        id: borderPadding
                        objectName: section.modelData.key === "border" ? "borderPadding" : ""
                        Layout.fillWidth: true
                        text: root.selectedBorder ? String(root.selectedBorder.paddingMm) : "3"
                        validator: DoubleValidator { bottom: 0; notation: DoubleValidator.StandardNotation }
                        onEditingFinished: section.updateBorder(!!root.selectedBorder && root.selectedBorder.output)
                    }
                }
                ActionButton {
                    objectName: section.modelData.key === "border" ? "borderOutputToggle" : ""
                    text: root.selectedBorder && root.selectedBorder.output ? "边框加工已启用" : "启用边框加工"
                    selected: !!root.selectedBorder && root.selectedBorder.output
                    compact: true
                    Layout.fillWidth: true
                    onClicked: section.updateBorder(!root.selectedBorder.output)
                }
                RowLayout {
                    visible: !!root.selectedBorder && root.selectedBorder.output
                    Layout.fillWidth: true
                    ActionButton { objectName: section.modelData.key === "border" ? "borderEngraveLine" : ""; text: "描线"; compact: true; Layout.fillWidth: true; selected: root.borderLaser.mode === "engraveLine"; onClicked: section.updateBorder(true, "engraveLine") }
                    ActionButton { objectName: section.modelData.key === "border" ? "borderCut" : ""; text: "切割"; compact: true; Layout.fillWidth: true; selected: root.borderLaser.mode === "cut"; onClicked: section.updateBorder(true, "cut") }
                }
                GridLayout {
                    visible: !!root.selectedBorder && root.selectedBorder.output
                    Layout.fillWidth: true
                    columns: 2
                    Text { text: "功率 %"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                    StudioField { id: borderPower; objectName: section.modelData.key === "border" ? "borderPower" : ""; Layout.fillWidth: true; text: String(root.borderLaser.powerPercent !== undefined ? root.borderLaser.powerPercent : 20); validator: DoubleValidator { bottom: 0; top: 100 }
                        onEditingFinished: section.updateBorder(true) }
                    Text { text: "速度 mm/min"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                    StudioField { id: borderFeed; objectName: section.modelData.key === "border" ? "borderFeed" : ""; Layout.fillWidth: true; text: String(root.borderLaser.feedMmMin !== undefined ? root.borderLaser.feedMmMin : 800); validator: DoubleValidator { bottom: 1; top: 100000 }
                        onEditingFinished: section.updateBorder(true) }
                    Text { text: "次数"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                    StudioField { id: borderRepeat; objectName: section.modelData.key === "border" ? "borderRepeat" : ""; Layout.fillWidth: true; text: String(root.borderLaser.repeat !== undefined ? root.borderLaser.repeat : 1); validator: IntValidator { bottom: 1; top: 100 }
                        onEditingFinished: section.updateBorder(true) }
                }
                Text { Layout.fillWidth: true; text: root.selectedBorder && root.selectedBorder.output ? "边框使用独立加工参数" : "仅显示，不参与加工"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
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
                enabled: root.editable && root.solidSupported && !!root.selectedBorder
                onClicked: root.removeBorderRequested()
            }
            Text {
                objectName: section.modelData.key + "PickerCaption"
                visible: !root.editable || section.modelData.key === "border"
                Layout.fillWidth: true
                Layout.topMargin: 10
                Layout.leftMargin: 2
                Layout.rightMargin: 2
                text: !root.editable ? "返回编辑后可修改"
                    : !root.solidSupported ? "此版本暂不支持实线边框"
                    : !root.borderTarget ? "请选择有面积的二维对象"
                    : "实线边框可用，其余样式尚未支持"
                color: Theme.textMuted
                font.family: Theme.fontFamily
                font.pixelSize: 11
                wrapMode: Text.WordWrap
            }
        }
    }
}
