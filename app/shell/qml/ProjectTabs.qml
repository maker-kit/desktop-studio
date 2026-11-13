pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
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
        width: Math.min(210, Math.max(104, label.implicitWidth + 68))
        height: 44
        activeFocusOnTab: true
        color: selected ? Theme.surfaceRaised : hover.hovered ? Theme.surfaceHover : "transparent"
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 10; anchors.rightMargin: 6
            spacing: 7
            StudioIcon { name: "file-pen-line"; color: Theme.textMuted; Layout.preferredWidth: 14; Layout.preferredHeight: 14 }
            Text {
                id: label
                objectName: "projectTabTitle"
                Layout.fillWidth: true
                text: tab.modelData.title
                textFormat: Text.PlainText
                color: tab.selected ? Theme.text : Theme.textMuted
                font.family: Theme.fontFamily; font.pixelSize: 11
                elide: Text.ElideRight
            }
            Rectangle { visible: tab.modelData.dirty; Layout.preferredWidth: 5; Layout.preferredHeight: 5; radius: 2.5; color: Theme.textMuted }
            ActionButton {
                objectName: "projectTabClose_" + tab.modelData.id
                text: "关闭「" + tab.modelData.title + "」"
                iconName: "x"; iconOnly: true; iconSize: 14
                implicitWidth: 22; implicitHeight: 22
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
