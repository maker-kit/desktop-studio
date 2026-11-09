import QtQuick
import QtQuick.Controls

Button {
    id: control
    property bool accent: false
    property bool compact: false
    property string hoverTip: ""
    implicitHeight: compact ? 32 : 36
    implicitWidth: Math.max(compact ? 66 : 94, contentItem.implicitWidth + 22)
    hoverEnabled: true

    contentItem: Text {
        text: control.text
        font.family: Theme.fontFamily
        font.pixelSize: control.compact ? 12 : 13
        font.weight: control.accent ? Font.DemiBold : Font.Medium
        color: control.accent ? Theme.onAccent : (control.enabled ? Theme.text : Theme.textMuted)
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }

    background: Rectangle {
        radius: 9
        color: control.accent
               ? (control.down ? Qt.darker(Theme.accent, 1.1) : Theme.accent)
               : (control.down ? Qt.darker(Theme.surfaceRaised, 1.05)
                               : control.hovered ? Theme.surfaceHover : Theme.surfaceRaised)
        border.color: control.visualFocus ? Theme.focusRing
                                          : control.accent ? "transparent" : Theme.border
        border.width: control.visualFocus ? 2 : 1
        opacity: control.enabled ? 1 : 0.45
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
