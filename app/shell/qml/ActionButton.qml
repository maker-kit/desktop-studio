import QtQuick
import QtQuick.Controls

Button {
    id: control
    property bool accent: false
    property bool compact: false
    property string iconName: ""
    property string hoverTip: ""
    property bool iconOnly: false
    property bool iconTrailing: false
    property bool selected: false
    property int iconSize: iconOnly ? 15 : 17
    property real iconRotation: 0
    font.family: Theme.fontFamily
    font.pixelSize: compact ? 12 : 13
    font.weight: Font.Normal
    implicitHeight: iconOnly ? 30 : compact ? 32 : 36
    implicitWidth: iconOnly ? 29 : contentItem.implicitWidth + 22
    padding: iconOnly ? 6 : 9
    hoverEnabled: true
    Accessible.name: text

    contentItem: Item {
        implicitWidth: contentRow.implicitWidth
        implicitHeight: contentRow.implicitHeight
        opacity: control.enabled ? 1 : 0.35
        Row {
            id: contentRow
            anchors.centerIn: parent
            layoutDirection: control.iconTrailing ? Qt.RightToLeft : Qt.LeftToRight
            spacing: control.iconName.length > 0 && control.text.length > 0 && !control.iconOnly ? 7 : 0
            StudioIcon {
                visible: control.iconName.length > 0
                name: control.iconName
                width: control.iconSize
                height: control.iconSize
                rotation: control.iconRotation
                color: control.accent ? Theme.accentForeground : control.selected ? Theme.accent : Theme.text
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                visible: !control.iconOnly
                text: control.text
                font: control.font
                color: control.accent ? Theme.accentForeground : control.selected ? Theme.accent : Theme.text
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }

    background: Rectangle {
        radius: control.iconOnly ? 6 : 9
        gradient: control.accent ? Theme.primaryFill : null
        color: control.accent
               ? (control.down ? Qt.darker(Theme.primaryButton, 1.1) : Theme.primaryButton)
               : control.selected ? Theme.accentSoft
               : (control.down || control.hovered ? Theme.surfaceRaised
                                                 : control.flat || control.iconOnly ? "transparent" : Theme.surface)
        border.color: control.visualFocus ? Theme.focusRing
                                          : control.accent || control.flat || control.iconOnly ? "transparent" : Theme.border
        border.width: control.visualFocus ? 2 : 1
        opacity: control.enabled ? 1 : 0.35
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            visible: control.accent && control.down && !!Theme.primaryFill
            color: "#18000000"
        }
    }

    HoverHandler {
        cursorShape: control.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
    }

    ToolTip {
        visible: control.hoverTip.length > 0 && control.hovered
        delay: 420
        text: control.hoverTip
        background: Rectangle {
            color: "#11151B"
            radius: 6
            border.color: "#28FFFFFF"
        }
        contentItem: Text {
            text: control.hoverTip
            color: "#FFFFFF"
            font.family: Theme.fontFamily
            font.pixelSize: 11
        }
    }
}
