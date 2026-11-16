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
    signal saved()
    objectName: "agentSettingsDialog"
    modal: true
    anchors.centerIn: parent
    width: Math.min(560, parent.width - 48)
    height: Math.min(760, parent.height - 48)
    padding: 0
    closePolicy: Popup.CloseOnEscape
    standardButtons: Dialog.NoButton
    onClosed: settings.cancelModelDiscovery()
    background: Rectangle { radius: 22; color: Theme.surface; border.color: Theme.border }
    Overlay.modal: Rectangle { color: Qt.rgba(Theme.surface.r, Theme.surface.g, Theme.surface.b, 0.36) }

    function begin() {
        baseUrl.text = settings.baseUrl
        modelId.text = settings.model
        apiKey.text = settings.apiKey
        capability.currentIndex = settings.imageSupport ? 1 : 0
        keyVisible = false
        fieldErrors = ({})
        settings.cancelModelDiscovery()
        modelSearch.text = ""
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
            Text { id: configuredLabel; anchors.centerIn: parent; text: root.settings.configured ? "已配置" : root.settings.connectionConfigured ? "待选模型" : "未配置"; color: Theme.accent; font.family: Theme.fontFamily; font.pixelSize: 12 }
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
                ModelField {
                    id: baseUrl; objectName: "agentBaseUrl"; Layout.fillWidth: true
                    placeholderText: "https://gateway.example/v1"; Accessible.name: "Base URL"
                    onTextEdited: { root.settings.invalidateModels(); modelId.text = ""; capability.currentIndex = 0 }
                }
                FieldError { objectName: "agentBaseUrlError"; text: root.fieldErrors.url || "" }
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
                        onTextEdited: { root.settings.invalidateModels(); modelId.text = ""; capability.currentIndex = 0 }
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
                RowLayout {
                    Layout.fillWidth: true
                    FieldLabel { text: "模型" }
                    Item { Layout.fillWidth: true }
                    ActionButton {
                        objectName: "agentFetchModels"
                        text: root.settings.modelsLoading ? "读取中…" : root.settings.models.length ? "刷新模型" : "读取可用模型"
                        compact: true; flat: true
                        enabled: !root.settings.modelsLoading
                        onClicked: root.settings.fetchModels(baseUrl.text, apiKey.text)
                    }
                }
                ModelField {
                    id: modelSearch; objectName: "agentModelSearch"
                    visible: root.settings.models.length > 0
                    Layout.fillWidth: true
                    placeholderText: "搜索可用模型"
                    Accessible.name: "搜索模型"
                }
                StudioComboBox {
                    id: modelChoices; objectName: "agentModelChoices"
                    visible: root.settings.models.length > 0
                    Layout.fillWidth: true
                    implicitHeight: 44
                    model: root.settings.models.filter(function(id) { return id.toLowerCase().indexOf(modelSearch.text.toLowerCase()) >= 0 })
                    displayText: currentIndex >= 0 ? currentText : "选择模型"
                    currentIndex: -1
                    onActivated: { modelId.text = currentText; capability.currentIndex = 0 }
                    popup.height: Math.min(240, popup.implicitHeight)
                    Accessible.name: "可用模型"
                }
                Hint { Layout.fillWidth: true; visible: text.length > 0; text: root.settings.modelsStatus }
                ModelField {
                    id: modelId
                    objectName: "agentModelId"
                    Layout.fillWidth: true
                    placeholderText: "也可手填模型 ID，或稍后选择"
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
                text: "可先保存 Base URL 和 Key，选择模型后再发送对话。启动时自动读取一次模型，也可手动刷新；保存不发送请求。下次发送使用新配置，已有对话保留；正在运行的回合继续使用原配置。"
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
                const success = root.settings.save(baseUrl.text, modelId.text, apiKey.text, capability.currentIndex === 1)
                root.message = root.settings.status
                if (success) { root.saved(); root.close() }
            }
        }
    }
}
