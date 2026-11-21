pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

ComboBox {
    id: control
    implicitHeight: 36
    leftPadding: 10
    rightPadding: 30
    font.family: Theme.fontFamily
    font.pixelSize: 12

    contentItem: Text {
        text: control.displayText
        color: control.enabled ? Theme.text : Theme.textMuted
        font: control.font
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    indicator: StudioIcon {
        x: control.width - width - 10
        anchors.verticalCenter: parent.verticalCenter
        name: "chevron-down"
        width: 14
        height: 14
        color: Theme.textMuted
    }

    background: Rectangle {
        radius: 8
        color: control.hovered ? Theme.surfaceHover : Theme.surfaceRaised
        border.color: control.visualFocus ? Theme.focusRing : Theme.border
        border.width: control.visualFocus ? 2 : 1
    }

    delegate: ItemDelegate {
        id: option
        required property var modelData
        required property int index
        width: ListView.view ? ListView.view.width : control.width - 10
        height: 36
        highlighted: control.highlightedIndex === index
        contentItem: Text {
            text: option.modelData
            color: Theme.text
            font: control.font
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        background: Rectangle {
            radius: 6
            color: option.highlighted ? Theme.surfaceHover : "transparent"
        }
    }

    popup: Popup {
        id: optionsPopup
        readonly property Item viewport: control.Window.window ? control.Window.window.contentItem : null
        readonly property real anchorY: viewport ? control.mapToItem(viewport, control.x * 0, control.y * 0).y : 0
        readonly property real below: viewport ? Math.max(0, viewport.height - anchorY - control.height - 12) : 320
        readonly property real above: Math.max(0, anchorY - 12)
        readonly property real desiredHeight: Math.min(320, optionsList.contentHeight + 10)
        readonly property bool opensAbove: below < desiredHeight && above > below
        y: opensAbove ? -height - 4 : control.height + 4
        width: viewport ? Math.min(control.width, Math.max(0, viewport.width - 16)) : control.width
        implicitHeight: Math.min(desiredHeight, opensAbove ? above : below)
        margins: 8
        padding: 5
        onOpened: optionsList.positionViewAtIndex(control.currentIndex, ListView.Contain)
        contentItem: ListView {
            id: optionsList
            objectName: "studioComboOptions"
            implicitHeight: Math.min(310, contentHeight)
            model: control.popup.visible ? control.delegateModel : null
            currentIndex: control.highlightedIndex
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            onCurrentIndexChanged: {
                if (currentIndex >= 0)
                    positionViewAtIndex(currentIndex, ListView.Contain)
            }
            ScrollBar.vertical: ScrollBar {
                objectName: "studioComboScrollBar"
                policy: ScrollBar.AsNeeded
            }
        }
        background: Rectangle {
            radius: 10
            color: Theme.surface
            border.color: Theme.border
        }
    }
}
