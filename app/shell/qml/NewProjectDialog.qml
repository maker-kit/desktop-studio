import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Cavo.Studio

Dialog {
    id: root
    required property AppController controller
    property string errorText: ""
    signal createRequested(string name, string parentDirectory)
    modal: true
    title: "新建工程"
    width: Math.min(480, parent.width - 48)
    anchors.centerIn: parent
    padding: 20
    closePolicy: controller.project.busy ? Popup.NoAutoClose : Popup.CloseOnEscape

    function begin() {
        errorText = ""
        projectName.text = "未命名作品"
        if (!projectParent.text)
            projectParent.text = controller.defaultProjectDirectory
        open()
        projectName.forceActiveFocus()
        projectName.selectAll()
    }

    Connections {
        target: root.controller.project
        function onProjectCreationFailed(message) { root.errorText = message }
    }

    background: Rectangle { color: Theme.surface; border.color: Theme.border; radius: 14 }
    contentItem: ColumnLayout {
        spacing: 12
        Text { text: "项目名称"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 12 }
        StudioField {
            id: projectName
            objectName: "newProjectName"
            Layout.fillWidth: true
            enabled: !root.controller.project.busy
            placeholderText: "给作品起个名字"
        }
        Text { text: "存储目录"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 12 }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            StudioField {
                id: projectParent
                objectName: "newProjectParent"
                Layout.fillWidth: true
                enabled: !root.controller.project.busy
            }
            ActionButton { text: "选择目录"; compact: true; enabled: !root.controller.project.busy; onClicked: folderPicker.open() }
        }
        Text {
            objectName: "newProjectFinalPath"
            Layout.fillWidth: true
            text: "工程路径：" + projectParent.text.replace(/\/$/, "") + "/" + projectName.text.trim()
            wrapMode: Text.WrapAnywhere
            color: Theme.textMuted
            font.family: Theme.fontFamily
            font.pixelSize: 11
        }
        Text {
            objectName: "newProjectError"
            visible: root.errorText.length > 0
            Layout.fillWidth: true
            text: root.errorText
            wrapMode: Text.WordWrap
            color: Theme.danger
            font.family: Theme.fontFamily
            font.pixelSize: 12
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 6
            Item { Layout.fillWidth: true }
            ActionButton { objectName: "cancelNewProject"; text: "取消"; enabled: !root.controller.project.busy; onClicked: root.reject() }
            ActionButton {
                objectName: "confirmNewProject"
                text: root.controller.project.busy ? "创建中…" : "创建"
                accent: true
                enabled: !root.controller.project.busy
                onClicked: {
                    root.errorText = ""
                    root.createRequested(projectName.text, projectParent.text)
                }
            }
        }
    }
    FolderDialog {
        id: folderPicker
        title: "选择工程存储目录"
        onAccepted: projectParent.text = root.controller.localPath(selectedFolder)
    }
}
