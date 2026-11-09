pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

ComboBox {
    id: control
    implicitHeight: 36
    leftPadding: 10
    rightPadding: 30
    font.family: Theme.fontFamily
    font.pixelSize: 11

    contentItem: Text {
        text: control.displayText
        color: control.enabled ? Theme.text : Theme.textMuted
        font: control.font
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    indicator: Text {
        x: control.width - width - 10
        anchors.verticalCenter: parent.verticalCenter
        text: "⌄"
        color: Theme.textMuted
        font.family: Theme.fontFamily
        font.pixelSize: 14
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
        width: control.width - 2
        height: 36
        highlighted: control.highlightedIndex === index
        contentItem: Text {
            text: option.modelData
            color: Theme.text
            font: control.font
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 6
            color: option.highlighted ? Theme.surfaceHover : "transparent"
        }
    }

    popup: Popup {
        y: control.height + 4
        width: control.width
        implicitHeight: contentItem.implicitHeight + 10
        padding: 5
        contentItem: ListView {
            implicitHeight: contentHeight
            model: control.popup.visible ? control.delegateModel : null
            currentIndex: control.highlightedIndex
            clip: true
        }
        background: Rectangle {
            radius: 10
            color: Theme.surface
            border.color: Theme.border
        }
    }
}
