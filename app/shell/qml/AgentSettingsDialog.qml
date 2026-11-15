import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Cavo.Studio

Dialog {
    id: root
    required property QtObject settings
    property bool keyVisible: false
    property string message: ""
    property var fieldErrors: ({})
    objectName: "agentSettingsDialog"
    modal: true
    anchors.centerIn: parent
    width: Math.min(560, parent.width - 48)
    height: Math.min(760, parent.height - 48)
    padding: 0
    closePolicy: Popup.CloseOnEscape
    standardButtons: Dialog.NoButton
    background: Rectangle { radius: 22; color: Theme.surface; border.color: Theme.border }
    Overlay.modal: Rectangle { color: Qt.rgba(Theme.surface.r, Theme.surface.g, Theme.surface.b, 0.36) }

    function begin() {
        baseUrl.text = settings.baseUrl
        modelId.text = settings.model
        apiKey.text = settings.apiKey
        capability.currentIndex = settings.imageSupport ? 1 : 0
        keyVisible = false
        fieldErrors = ({})
        message = settings.status
        open()
    }

    component ModelField: StudioField {
        implicitHeight: 44
        font.pixelSize: 14
        leftPadding: 14
        rightPadding: 14
        selectByMouse: true
        inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
        background: Rectangle { radius: 12; color: Theme.surfaceRaised; border.color: parent.activeFocus ? Theme.accent : "transparent" }
    }
    component FieldLabel: Text {
        color: Theme.text
        font.family: Theme.fontFamily
        font.pixelSize: 13
        font.weight: Font.Medium
    }
    component DialogAction: ActionButton {
        id: action
        implicitHeight: 48
        implicitWidth: 72
        background: Rectangle {
            radius: 12
            color: action.accent ? Theme.primaryButton : action.hovered ? Theme.surfaceHover : Theme.surfaceRaised
            border.color: action.visualFocus ? Theme.focusRing : "transparent"
        }
    }
    component Hint: Text {
        color: Theme.textMuted
        font.family: Theme.fontFamily
        font.pixelSize: 12
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        lineHeight: 1.5
    }
    component FieldError: Hint {
        Layout.fillWidth: true
        visible: text.length > 0
        color: Theme.danger
    }

    header: RowLayout {
        spacing: 14
        height: 94
        Column {
            Layout.leftMargin: 28
            spacing: 4
            Text { text: "AI 模型"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 22; font.weight: Font.DemiBold }
            Hint { text: "OpenAI 兼容网关" }
        }
        Item { Layout.fillWidth: true }
        Rectangle {
            implicitWidth: configuredLabel.implicitWidth + 20
            implicitHeight: 32
            radius: 10
            color: Theme.accentSoft
            Text { id: configuredLabel; anchors.centerIn: parent; text: root.settings.configured ? "已配置" : "未配置"; color: Theme.accent; font.family: Theme.fontFamily; font.pixelSize: 12 }
        }
        DialogAction { text: "返回设置"; iconName: "x"; iconOnly: true; implicitWidth: 44; implicitHeight: 44; iconSize: 22; Layout.rightMargin: 28; onClicked: root.close() }
    }
    contentItem: StudioScrollView {
        id: body
        contentWidth: availableWidth
        ColumnLayout {
            width: body.availableWidth
            spacing: 20
            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 28
                Layout.rightMargin: 28
                spacing: 8
                FieldLabel { text: "Base URL" }
                ModelField { id: baseUrl; objectName: "agentBaseUrl"; Layout.fillWidth: true; placeholderText: "https://gateway.example/v1"; Accessible.name: "Base URL" }
                FieldError { objectName: "agentBaseUrlError"; text: root.fieldErrors.url || "" }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 28
                Layout.rightMargin: 28
                spacing: 8
                FieldLabel { text: "模型 ID" }
                ModelField {
                    id: modelId
                    objectName: "agentModelId"
                    Layout.fillWidth: true
                    placeholderText: "输入网关提供的模型 ID"
                    Accessible.name: "模型 ID"
                    onTextEdited: {
                        capability.currentIndex = 0
                        root.message = "模型已更换，请按模型文档重新确认图像输入能力"
                    }
                }
                FieldError { text: root.fieldErrors.model || "" }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 28
                Layout.rightMargin: 28
                spacing: 8
                FieldLabel { text: "API Key" }
                Item {
                    Layout.fillWidth: true
                    implicitHeight: 44
                    ModelField {
                        id: apiKey
                        objectName: "agentApiKey"
                        anchors.fill: parent
                        rightPadding: 60
                        echoMode: root.keyVisible ? TextInput.Normal : TextInput.Password
                        placeholderText: "输入 API Key"
                        Accessible.name: "API Key"
                        inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                    }
                    ActionButton {
                        objectName: "agentKeyVisibility"
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.rightMargin: 6
                        text: root.keyVisible ? "隐藏 API Key" : "显示 API Key"
                        iconName: "eye"; iconOnly: true; flat: true; selected: root.keyVisible
                        implicitWidth: 44; implicitHeight: 44; iconSize: 22
                        onClicked: root.keyVisible = !root.keyVisible
                    }
                }
                FieldError { text: root.fieldErrors.key || "" }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 28
                Layout.rightMargin: 28
                spacing: 8
                FieldLabel { text: "图像输入" }
                StudioComboBox {
                    id: capability
                    objectName: "agentImageCapability"
                    Layout.fillWidth: true
                    implicitHeight: 44
                    model: ["仅文字", "文字与图像"]
                    font.pixelSize: 14
                    Accessible.name: "图像输入"
                    background: Rectangle { radius: 12; color: Theme.surfaceRaised; border.color: capability.activeFocus ? Theme.accent : "transparent" }
                }
                Hint { Layout.fillWidth: true; text: "按当前模型的文档设置，更换模型后重新确认。" }
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.leftMargin: 28
                Layout.rightMargin: 28
                implicitHeight: location.implicitHeight + 32
                radius: 14
                color: Theme.surfaceRaised
                ColumnLayout {
                    id: location
                    anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 16
                    spacing: 8
                    Hint { text: "本机配置位置" }
                    Hint { objectName: "agentConfigurationPath"; Layout.fillWidth: true; text: root.settings.filePath; wrapMode: Text.WrapAnywhere; color: Theme.text }
                    Hint { Layout.fillWidth: true; text: "API Key 以明文保存在本机私有配置文件中，不随作品导出。" }
                }
            }
            Hint {
                Layout.fillWidth: true
                Layout.leftMargin: 28
                Layout.rightMargin: 28
                Layout.bottomMargin: 24
                text: "保存不发送模型请求。下次发送使用新配置，已有对话保留；正在运行的回合继续使用原配置。"
            }
        }
    }
    footer: RowLayout {
        spacing: 10
        Hint { objectName: "agentSettingsStatus"; Layout.fillWidth: true; Layout.leftMargin: 28; Layout.topMargin: 18; Layout.bottomMargin: 20; text: root.message }
        DialogAction { text: "取消"; onClicked: root.close() }
        DialogAction {
            objectName: "agentSettingsSave"
            text: "保存"; implicitHeight: 48; accent: true
            Layout.rightMargin: 28
            onClicked: {
                root.fieldErrors = root.settings.validate(baseUrl.text, modelId.text, apiKey.text)
                if (Object.keys(root.fieldErrors).length > 0) {
                    root.message = "请检查标出的字段，输入尚未保存"
                    return
                }
                root.settings.save(baseUrl.text, modelId.text, apiKey.text, capability.currentIndex === 1)
                root.message = root.settings.status
            }
        }
    }
}
