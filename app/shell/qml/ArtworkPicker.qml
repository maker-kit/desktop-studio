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
                        checkable: true
                        checked: section.modelData.key === "pattern" && root.selectedPattern === modelData.key
                        // Border previews stay read-only until the project supports linked CAM geometry.
                        enabled: root.editable && section.modelData.key === "pattern"
                        onClicked: root.controller.applyPattern(modelData.key, root.selectionGeometry)
                        Accessible.name: modelData.label
                        Accessible.description: section.modelData.key === "border" ? "边框样式暂不可用" : ""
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
                            visible: swatch.hovered
                            delay: 420
                            text: swatch.modelData.label
                            background: Rectangle { color: "#11151B"; radius: 6 }
                            contentItem: Text { text: swatch.modelData.label; color: "#FFFFFF"; font.family: Theme.fontFamily; font.pixelSize: 11 }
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
                enabled: false
            }
            Text {
                objectName: section.modelData.key + "PickerCaption"
                visible: !root.editable || section.modelData.key === "border"
                Layout.fillWidth: true
                Layout.topMargin: 10
                Layout.leftMargin: 2
                Layout.rightMargin: 2
                text: !root.editable ? "返回编辑后可修改"
                    : "边框样式暂不可用"
                color: Theme.textMuted
                font.family: Theme.fontFamily
                font.pixelSize: 11
                wrapMode: Text.WordWrap
            }
        }
    }
}
