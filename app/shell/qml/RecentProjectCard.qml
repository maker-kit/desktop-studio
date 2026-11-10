import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root
    required property var record
    signal openRequested()
    signal relocateRequested()
    signal renameRequested()
    signal removeRequested()
    implicitHeight: 174
    radius: 12
    color: Theme.surface
    border.color: Theme.border

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8
        Button {
            Layout.fillWidth: true
            Layout.fillHeight: true
            padding: 0
            hoverEnabled: true
            Accessible.name: root.record.title
            onClicked: root.record.missing ? root.relocateRequested() : root.openRequested()
            contentItem: Item {
                Image {
                    id: coverImage
                    anchors.fill: parent
                    visible: source.toString().length > 0 && status === Image.Ready
                    source: root.record.coverUrl || ""
                    fillMode: Image.PreserveAspectFit
                }
                StudioIcon { anchors.centerIn: parent; visible: coverImage.status !== Image.Ready; name: "file-pen-line"; width: 28; height: 28; color: Theme.textMuted }
            }
            background: Rectangle { radius: 7; color: parent.hovered ? Theme.surfaceHover : Theme.surfaceRaised }
            HoverHandler { cursorShape: Qt.PointingHandCursor }
        }
        RowLayout {
            Layout.fillWidth: true
            Text { Layout.fillWidth: true; text: root.record.title; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.DemiBold; color: Theme.text; elide: Text.ElideRight }
            ActionButton { visible: !root.record.missing; text: "重命名"; iconName: "file-pen-line"; iconOnly: true; hoverTip: text; onClicked: root.renameRequested() }
            ActionButton { text: "移除记录"; iconName: "x"; iconOnly: true; hoverTip: text; onClicked: root.removeRequested() }
        }
        RowLayout {
            Layout.fillWidth: true
            Text { Layout.fillWidth: true; text: root.record.missing ? "目录已失联" : "本地工程"; font.family: Theme.fontFamily; font.pixelSize: 10; color: Theme.textMuted }
            ActionButton { visible: root.record.missing; text: "重新定位"; compact: true; flat: true; font.pixelSize: 10; onClicked: root.relocateRequested() }
        }
    }
}
