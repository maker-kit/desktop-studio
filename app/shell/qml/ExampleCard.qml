import QtQuick
import QtQuick.Controls

Button {
    id: control
    required property var work
    implicitWidth: 248
    implicitHeight: width / 1.7 + 68
    padding: 0
    hoverEnabled: true
    Accessible.name: work.title || "范例"
    contentItem: Item {
        Image {
            width: parent.width
            height: parent.height - 68
            source: control.work.coverSource || ""
            sourceSize.width: Math.ceil(width * Screen.devicePixelRatio)
            sourceSize.height: Math.ceil(height * Screen.devicePixelRatio)
            fillMode: Image.PreserveAspectCrop
        }
        Column {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 14
            spacing: 5
            Text { width: parent.width; text: control.work.title || "未命名作品"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.DemiBold; elide: Text.ElideRight }
            Text { width: parent.width; text: control.work.subtitle || control.work.description || ""; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10; elide: Text.ElideRight }
        }
    }
    background: Rectangle { radius: 12; color: control.hovered ? Theme.surfaceHover : Theme.surface; border.color: control.visualFocus ? Theme.focusRing : Theme.border }
    HoverHandler { cursorShape: Qt.PointingHandCursor }
}
