import QtQuick
import QtQuick.Controls

Button {
    id: control
    property bool accent: false
    property bool compact: false
    implicitHeight: compact ? 36 : 42
    implicitWidth: Math.max(compact ? 78 : 108, contentItem.implicitWidth + 32)
    hoverEnabled: true

    contentItem: Text {
        text: control.text
        font.family: Theme.fontFamily
        font.pixelSize: control.compact ? 13 : 14
        font.weight: Font.DemiBold
        color: control.accent ? Theme.onAccent : (control.enabled ? Theme.text : Theme.textMuted)
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }

    background: Rectangle {
        radius: 12
        color: control.accent
               ? (control.down ? Qt.darker(Theme.accent, 1.1) : Theme.accent)
               : (control.down ? Qt.darker(Theme.surfaceRaised, 1.05)
                               : control.hovered ? Qt.lighter(Theme.surfaceRaised, 1.02) : Theme.surfaceRaised)
        border.color: control.accent ? "transparent" : Theme.border
        border.width: 1
        opacity: control.enabled ? 1 : 0.55
    }
}
