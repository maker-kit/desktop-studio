import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root
    required property var record
    property bool compact: false
    signal openRequested()
    signal relocateRequested()
    signal renameRequested()
    signal removeRequested()
    implicitHeight: compact ? 80 : 174
    radius: 12
    color: Theme.surface
    border.color: openArea.visualFocus ? Theme.focusRing : openArea.hovered ? Theme.accent : Theme.border

    // Management buttons sit above this main action and consume their own input.
    Button {
        id: openArea
        objectName: "recentProjectOpen"
        anchors.fill: parent
        Accessible.name: root.record.title
        hoverEnabled: true
        onClicked: root.record.missing ? root.relocateRequested() : root.openRequested()
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
        contentItem: Item {}
        background: null
        HoverHandler { cursorShape: Qt.PointingHandCursor }
    }

    GridLayout {
        anchors.fill: parent
        anchors.margins: root.compact ? 10 : 12
        columns: root.compact ? 2 : 1
        columnSpacing: 8
        rowSpacing: root.compact ? 0 : 8
        Item {
            id: cover
            Layout.fillWidth: !root.compact
            Layout.fillHeight: true
            Layout.preferredWidth: root.compact ? 64 : -1
            Layout.rowSpan: root.compact ? 2 : 1
            Rectangle {
                anchors.fill: parent
                radius: 7
                color: openArea.hovered ? Theme.surfaceHover : Theme.surfaceRaised
                Image {
                    id: coverImage
                    anchors.fill: parent
                    visible: source.toString().length > 0 && status === Image.Ready
                    source: root.record.coverUrl || ""
                    fillMode: Image.PreserveAspectFit
                }
                StudioIcon { anchors.centerIn: parent; visible: coverImage.status !== Image.Ready; name: "file-pen-line"; width: 28; height: 28; color: Theme.textMuted }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Text { objectName: "recentProjectTitle"; Layout.fillWidth: true; text: root.record.title; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.DemiBold; color: Theme.text; elide: Text.ElideRight }
            ActionButton { objectName: "recentProjectRename"; visible: !root.record.missing; text: "重命名"; iconName: "file-pen-line"; iconOnly: true; hoverTip: text; onClicked: root.renameRequested() }
            ActionButton { objectName: "recentProjectRemove"; text: "移除记录"; iconName: "x"; iconOnly: true; hoverTip: text; onClicked: root.removeRequested() }
        }
        RowLayout {
            Layout.fillWidth: true
            Text { Layout.fillWidth: true; text: root.record.missing ? "目录已失联" : "本地工程"; font.family: Theme.fontFamily; font.pixelSize: 10; color: Theme.textMuted }
            ActionButton { visible: root.record.missing; text: "重新定位"; compact: true; flat: true; font.pixelSize: 10; onClicked: root.relocateRequested() }
        }
    }
}
