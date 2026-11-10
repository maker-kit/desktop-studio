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
    property string currentTab: "pattern"
    readonly property bool selectedShape: !!selectedObject && selectedObject.kind === "path"
        && !(selectedObject.extensions && selectedObject.extensions.cavoRole)
    readonly property string selectedPattern: selectedShape && selectedObject.extensions
        ? selectedObject.extensions.cavoPattern || "" : ""
    spacing: 0

    TabBar {
        id: tabs
        objectName: "artworkTabs"
        Layout.fillWidth: true
        implicitHeight: 32
        spacing: 4
        currentIndex: root.currentTab === "border" ? 1 : 0
        onCurrentIndexChanged: root.currentTab = currentIndex === 1 ? "border" : "pattern"
        background: Item {}
        Repeater {
            model: ["图案", "边框"]
            TabButton {
                id: tab
                required property string modelData
                required property int index
                objectName: index === 0 ? "patternTab" : "borderTab"
                implicitHeight: 32
                padding: 6
                text: modelData
                contentItem: Text {
                    text: tab.text
                    color: tab.checked ? Theme.accent : Theme.text
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                background: Rectangle {
                    radius: 7
                    color: tab.checked ? Theme.accentSoft : tab.hovered ? Theme.surfaceHover : "transparent"
                    border.color: tab.visualFocus ? Theme.focusRing : "transparent"
                }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
            }
        }
    }
    Rectangle {
        Layout.fillWidth: true
        Layout.topMargin: 7
        Layout.bottomMargin: 10
        implicitHeight: 1
        color: Theme.border
    }
    GridLayout {
        Layout.fillWidth: true
        columns: 3
        columnSpacing: 6
        rowSpacing: 6
        Repeater {
            model: root.currentTab === "pattern" ? root.controller.patterns : root.controller.borderPreviews
            Button {
                id: swatch
                required property var modelData
                objectName: (root.currentTab === "pattern" ? "pattern-" : "border-") + modelData.key
                Layout.fillWidth: true
                Layout.preferredWidth: 60
                implicitHeight: 60
                padding: 9
                hoverEnabled: true
                text: modelData.label
                checkable: true
                checked: root.currentTab === "pattern" && root.selectedPattern === modelData.key
                // Border previews stay read-only until the project supports linked CAM geometry.
                enabled: root.editable && root.currentTab === "pattern"
                onClicked: root.controller.applyPattern(modelData.key, root.selectionGeometry)
                Accessible.name: modelData.label
                Accessible.description: root.currentTab === "border" ? "边框样式暂不可用" : ""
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
        visible: root.currentTab === "border"
        objectName: "removeBorderButton"
        text: "无边框"
        compact: true
        implicitHeight: 30
        Layout.fillWidth: true
        Layout.topMargin: 8
        enabled: false
    }
    Text {
        objectName: "artworkPickerCaption"
        Layout.fillWidth: true
        Layout.topMargin: 10
        Layout.leftMargin: 2
        Layout.rightMargin: 2
        text: !root.editable ? "返回编辑后可修改"
            : root.currentTab === "pattern" ? (root.selectedShape ? "填充到选中的图形" : "选择图形，放入画布")
            : !root.selectedObject ? "先在画布上选中一个图案" : "边框样式暂不可用"
        color: Theme.textMuted
        font.family: Theme.fontFamily
        font.pixelSize: 11
        wrapMode: Text.WordWrap
    }
}
