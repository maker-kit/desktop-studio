import QtQuick
import QtQuick.Controls

ScrollView {
    id: control
    clip: true

    ScrollBar.vertical: ScrollBar {
        id: verticalBar
        policy: ScrollBar.AsNeeded
        implicitWidth: 8
        contentItem: Rectangle {
            implicitWidth: 4
            radius: 2
            color: verticalBar.pressed ? Theme.textMuted : Theme.border
            opacity: verticalBar.active ? 0.9 : 0.55
        }
        background: Item {}
    }

    ScrollBar.horizontal: ScrollBar {
        id: horizontalBar
        policy: ScrollBar.AsNeeded
        implicitHeight: 8
        contentItem: Rectangle {
            implicitHeight: 4
            radius: 2
            color: horizontalBar.pressed ? Theme.textMuted : Theme.border
            opacity: horizontalBar.active ? 0.9 : 0.55
        }
        background: Item {}
    }
}
