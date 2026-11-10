import QtQuick
import QtQuick.Controls

ScrollView {
    id: control
    clip: true

    ScrollBar.vertical: ScrollBar {
        id: verticalBar
        parent: control
        x: control.mirrored ? 0 : control.width - width
        y: control.topPadding
        height: control.availableHeight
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
        parent: control
        x: control.leftPadding
        y: control.height - height
        width: control.availableWidth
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
