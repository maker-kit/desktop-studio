import QtQuick
import QtQuick.Controls

Button {
    id: control
    property string glyph: ""
    property bool active: false
    property string shortcutText: ""
    property bool showToolTip: true
    implicitWidth: 42
    implicitHeight: 42
    hoverEnabled: true
    padding: 4

    Accessible.name: text

    contentItem: Text {
        text: control.glyph
        color: control.active ? Theme.accent : (control.enabled ? Theme.text : Theme.textMuted)
        font.family: Theme.fontFamily
        font.pixelSize: 17
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }

    background: Rectangle {
        radius: 9
        color: control.active ? Theme.accentSoft : control.hovered ? Theme.surfaceHover : "transparent"
        opacity: control.enabled ? 1 : 0.42
    }

    HoverHandler {
        cursorShape: control.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
    }

    ToolTip {
        visible: control.showToolTip && control.hovered
        delay: 420
        text: control.shortcutText ? control.text + "   " + control.shortcutText : control.text
        background: Rectangle {
            color: "#11151B"
            radius: 6
            border.color: "#28FFFFFF"
        }
        contentItem: Text {
            text: control.shortcutText ? control.text + "   " + control.shortcutText : control.text
            color: "#FFFFFF"
            font.family: Theme.fontFamily
            font.pixelSize: 11
        }
    }
}
