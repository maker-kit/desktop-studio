pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Cavo.Studio

ListView {
    id: tabs
    required property AppController controller
    signal renameRequested()
    implicitHeight: 44
    orientation: ListView.Horizontal
    clip: true
    spacing: 3
    boundsBehavior: Flickable.StopAtBounds
    model: controller.projectTabs
    delegate: Rectangle {
        id: tab
        required property var modelData
        required property int index
        readonly property bool selected: tabs.controller.activeContextId === modelData.id
        objectName: "projectTab_" + modelData.id
        width: Math.min(210, Math.max(104, label.implicitWidth + 70 + (modelData.dirty ? 12 : 0)))
        height: 44
        activeFocusOnTab: true
        color: selected ? Theme.surfaceRaised : hover.hovered ? Theme.surfaceHover : "transparent"
        Item {
            anchors.fill: parent
            anchors.bottomMargin: 2
            StudioIcon {
                name: "file-pen-line"
                color: Theme.textMuted
                width: 14; height: 14
                anchors.left: parent.left
                anchors.leftMargin: 10
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                id: label
                objectName: "projectTabTitle"
                // Keep the title centered independently of the close button and dirty mark.
                x: (parent.width - width) / 2
                y: (parent.height - height) / 2
                width: Math.min(implicitWidth, Math.max(0, parent.width - 70 - (tab.modelData.dirty ? 12 : 0)))
                height: parent.height
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                text: tab.modelData.title
                textFormat: Text.PlainText
                color: tab.selected ? Theme.text : Theme.textMuted
                font.family: Theme.fontFamily; font.pixelSize: 11
                elide: Text.ElideRight
            }
            Rectangle {
                visible: tab.modelData.dirty
                anchors.left: label.right
                anchors.leftMargin: 7
                anchors.verticalCenter: parent.verticalCenter
                width: 4; height: 4; radius: 2
                color: Theme.textMuted
            }
            ActionButton {
                objectName: "projectTabClose_" + tab.modelData.id
                text: "关闭「" + tab.modelData.title + "」"
                iconName: "x"; iconOnly: true; iconSize: 14
                implicitWidth: 22; implicitHeight: 22
                anchors.right: parent.right
                anchors.rightMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                opacity: hover.hovered || tab.activeFocus || activeFocus || hovered || !Qt.styleHints.useHoverEffects ? 1 : 0
                onClicked: tabs.controller.requestCloseProject(tab.modelData.id)
            }
        }
        Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 2; color: tab.selected ? Theme.accent : "transparent" }
        TapHandler {
            onTapped: tabs.controller.activateProject(tab.modelData.id)
            onDoubleTapped: if (tabs.controller.activateProject(tab.modelData.id)) tabs.renameRequested()
        }
        HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
        Keys.onReturnPressed: tabs.controller.activateProject(modelData.id)
        Keys.onSpacePressed: tabs.controller.activateProject(modelData.id)
        Keys.onRightPressed: if (index + 1 < tabs.count) tabs.controller.activateProject(tabs.controller.projectTabs[index + 1].id)
        Keys.onLeftPressed: if (index > 0) tabs.controller.activateProject(tabs.controller.projectTabs[index - 1].id)
        Accessible.role: Accessible.PageTab
        Accessible.name: modelData.title
    }
    ScrollBar.horizontal: ScrollBar { policy: tabs.contentWidth > tabs.width ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff; height: 4 }
    Connections {
        target: tabs.controller
        function onProjectTabsChanged() {
            Qt.callLater(function() {
                const list = tabs.controller.projectTabs
                for (let i = 0; i < list.length; ++i)
                    if (list[i].id === tabs.controller.activeContextId) tabs.positionViewAtIndex(i, ListView.Contain)
            })
        }
    }
}
