import QtQuick
import QtQuick.Controls

Button {
    id: control
    property string iconName: ""
    property bool active: false
    property string shortcutText: ""
    property bool showToolTip: true
    implicitWidth: 47
    implicitHeight: 49
    hoverEnabled: true
    padding: 10

    Accessible.name: text

    contentItem: Item {
        StudioIcon {
            anchors.centerIn: parent
            name: control.iconName
            color: control.active ? Theme.accent : (control.enabled ? Theme.text : Theme.textMuted)
            width: 19
            height: 19
            opacity: control.enabled ? 1 : 0.35
        }
    }

    background: Rectangle {
        radius: 9
        color: control.active ? Theme.accentSoft : control.hovered ? Theme.surfaceHover : "transparent"
        border.color: control.visualFocus ? Theme.focusRing : "transparent"
        border.width: control.visualFocus ? 2 : 0
        opacity: control.enabled ? 1 : 0.42
    }

    HoverHandler {
        cursorShape: control.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
    }

    ToolTip {
        visible: control.showToolTip && (control.hovered || control.visualFocus)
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
