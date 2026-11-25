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
    property string selectedModel: "Auto"
    property bool manualEntry: false
    property string catalogBaseUrl: ""
    property string catalogApiKey: ""
    readonly property var availableModels: baseUrl.text === catalogBaseUrl && apiKey.text === catalogApiKey ? settings.models : []
    readonly property var modelOptions: {
        const ids = availableModels.filter(function(id) { return id.toLowerCase().indexOf(modelSearch.text.toLowerCase()) >= 0 })
        if (selectedModel !== "Auto" && ids.indexOf(selectedModel) < 0) ids.unshift(selectedModel)
        return ["Auto"].concat(ids)
    }
    signal saved()
    objectName: "agentSettingsDialog"
    modal: true
    anchors.centerIn: parent
    width: Math.min(560, parent.width - 48)
    height: Math.min(640, parent.height - 48)
    padding: 0
    closePolicy: Popup.CloseOnEscape
    standardButtons: Dialog.NoButton
    onClosed: { discoveryTimer.stop(); catalogApiKey = ""; settings.cancelModelDiscovery() }
    background: Rectangle { radius: 22; color: Theme.surface; border.color: Theme.border }
    Overlay.modal: Rectangle { color: Qt.rgba(Theme.surface.r, Theme.surface.g, Theme.surface.b, 0.36) }

    function begin() {
        discoveryTimer.stop()
        settings.cancelModelDiscovery()
        baseUrl.text = settings.baseUrl
        apiKey.text = settings.apiKey
        selectedModel = settings.automatic || !settings.model.length ? "Auto" : settings.model
        catalogBaseUrl = baseUrl.text
        catalogApiKey = apiKey.text
        manualEntry = false
        modelId.text = selectedModel === "Auto" ? "" : selectedModel
        keyVisible = false
        fieldErrors = ({})
        modelSearch.text = ""
        message = ""
        open()
        discoveryTimer.restart()
    }

    function connectionEdited() {
        settings.cancelModelDiscovery()
        catalogBaseUrl = ""
        catalogApiKey = ""
        selectedModel = "Auto"
        manualEntry = false
        modelId.text = ""
        discoveryTimer.restart()
    }

    function readModels() {
        discoveryTimer.stop()
        if (!visible || Object.keys(settings.validate(baseUrl.text, "", apiKey.text)).length) return
        catalogBaseUrl = baseUrl.text
        catalogApiKey = apiKey.text
        settings.fetchModels(catalogBaseUrl, catalogApiKey)
    }

    Timer { id: discoveryTimer; objectName: "agentDiscoveryTimer"; interval: 650; onTriggered: root.readModels() }

    component ModelField: StudioField {
        implicitHeight: 44
        font.pixelSize: 14
        leftPadding: 14; rightPadding: 14
        selectByMouse: true
        inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
        background: Rectangle { radius: 12; color: Theme.surfaceRaised; border.color: parent.activeFocus ? Theme.accent : "transparent" }
    }
    component FieldLabel: Text {
        color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 13; font.weight: Font.Medium
    }
    component DialogAction: ActionButton {
        id: action
        implicitHeight: 48; implicitWidth: 72
        background: Rectangle {
            radius: 12
            gradient: action.accent ? Theme.primaryFill : null
            color: action.accent ? Theme.primaryButton : action.hovered ? Theme.surfaceHover : Theme.surfaceRaised
            border.color: action.visualFocus ? Theme.focusRing : "transparent"
        }
    }
    component Hint: Text {
        color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 12
        wrapMode: Text.Wrap; textFormat: Text.PlainText; lineHeight: 1.5
    }
    component FieldError: Hint { Layout.fillWidth: true; visible: text.length > 0; color: Theme.danger }

    header: RowLayout {
        spacing: 14; height: 94
        Column {
            Layout.leftMargin: 28; spacing: 4
            Text { text: "AI 模型"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 22; font.weight: Font.DemiBold }
            Hint { text: "OpenAI 兼容网关" }
        }
        Item { Layout.fillWidth: true }
        Rectangle {
            implicitWidth: configuredLabel.implicitWidth + 20; implicitHeight: 32; radius: 10; color: Theme.accentSoft
            Text { id: configuredLabel; anchors.centerIn: parent; text: root.settings.configured ? "已配置" : root.settings.connectionConfigured ? "待选模型" : "未配置"; color: Theme.accent; font.family: Theme.fontFamily; font.pixelSize: 12 }
        }
        DialogAction { text: "返回设置"; iconName: "x"; iconOnly: true; implicitWidth: 44; implicitHeight: 44; iconSize: 22; Layout.rightMargin: 28; onClicked: root.close() }
    }
    contentItem: StudioScrollView {
        id: body
        contentWidth: availableWidth
        ColumnLayout {
            width: body.availableWidth; spacing: 20
            ColumnLayout {
                Layout.fillWidth: true; Layout.leftMargin: 28; Layout.rightMargin: 28; spacing: 8
                FieldLabel { text: "Base URL" }
                ModelField {
                    id: baseUrl; objectName: "agentBaseUrl"; Layout.fillWidth: true
                    placeholderText: "https://gateway.example/v1"; Accessible.name: "Base URL"
                    onTextEdited: root.connectionEdited()
                }
                FieldError { objectName: "agentBaseUrlError"; text: root.fieldErrors.url || "" }
            }
            ColumnLayout {
                Layout.fillWidth: true; Layout.leftMargin: 28; Layout.rightMargin: 28; spacing: 8
                FieldLabel { text: "API Key" }
                Item {
                    Layout.fillWidth: true; implicitHeight: 44
                    ModelField {
                        id: apiKey; objectName: "agentApiKey"; anchors.fill: parent; rightPadding: 60
                        echoMode: root.keyVisible ? TextInput.Normal : TextInput.Password
                        placeholderText: "输入 API Key"; Accessible.name: "API Key"
                        inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                        onTextEdited: root.connectionEdited()
                    }
                    ActionButton {
                        objectName: "agentKeyVisibility"
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; anchors.rightMargin: 6
                        text: root.keyVisible ? "隐藏 API Key" : "显示 API Key"
                        iconName: "eye"; iconOnly: true; flat: true; selected: root.keyVisible
                        implicitWidth: 44; implicitHeight: 44; iconSize: 22
                        onClicked: root.keyVisible = !root.keyVisible
                    }
                }
                FieldError { text: root.fieldErrors.key || "" }
            }
            ColumnLayout {
                Layout.fillWidth: true; Layout.leftMargin: 28; Layout.rightMargin: 28; spacing: 8
                RowLayout {
                    Layout.fillWidth: true
                    FieldLabel { text: "模型" }
                    Item { Layout.fillWidth: true }
                    ActionButton {
                        objectName: "agentFetchModels"
                        text: root.settings.modelsLoading ? "读取中…" : "刷新模型"
                        compact: true; flat: true; enabled: !root.settings.modelsLoading
                        onClicked: root.readModels()
                    }
                }
                ModelField {
                    id: modelSearch; objectName: "agentModelSearch"
                    visible: root.availableModels.length > 8; Layout.fillWidth: true
                    placeholderText: "搜索可用模型"; Accessible.name: "搜索模型"
                }
                StudioComboBox {
                    id: modelChoices; objectName: "agentModelChoices"
                    Layout.fillWidth: true; implicitHeight: 44
                    model: root.modelOptions
                    currentIndex: root.modelOptions.indexOf(root.selectedModel)
                    displayText: root.selectedModel === "Auto" ? "Auto · 自动选择" : root.selectedModel
                    onActivated: { root.selectedModel = currentText; root.manualEntry = false }
                    Accessible.name: "模型"
                }
                Hint { Layout.fillWidth: true; text: "填写连接后自动读取模型。Auto 使用目录已声明的聊天与工具能力；也可选择具体模型。" }
                Hint { Layout.fillWidth: true; visible: text.length > 0; text: root.settings.modelsStatus }
                ActionButton {
                    objectName: "agentManualModel"; text: "手动填写模型 ID"; compact: true; flat: true
                    onClicked: {
                        root.manualEntry = !root.manualEntry
                        if (root.manualEntry) {
                            modelId.text = root.selectedModel === "Auto" ? "" : root.selectedModel
                            modelId.forceActiveFocus()
                        }
                    }
                }
                ModelField {
                    id: modelId; objectName: "agentModelId"; visible: root.manualEntry; Layout.fillWidth: true
                    placeholderText: "目录不可用时填写模型 ID"; Accessible.name: "备用模型 ID"
                    onTextEdited: root.selectedModel = text.trim() || "Auto"
                }
                Hint { visible: root.manualEntry; Layout.fillWidth: true; text: "未声明的能力保持未知，手动选择不会自动验证能力。" }
                FieldError { text: root.fieldErrors.model || "" }
            }
            Hint {
                Layout.fillWidth: true; Layout.leftMargin: 28; Layout.rightMargin: 28; Layout.bottomMargin: 24
                text: "保存后下次发送生效，已有对话保留。API Key 仅保存在本机私有配置中，不随作品导出。"
            }
        }
    }
    footer: RowLayout {
        spacing: 10
        Hint { objectName: "agentSettingsStatus"; Layout.fillWidth: true; Layout.leftMargin: 28; Layout.topMargin: 18; Layout.bottomMargin: 20; text: root.message }
        DialogAction { text: "取消"; onClicked: root.close() }
        DialogAction {
            objectName: "agentSettingsSave"; text: "保存"; implicitHeight: 48; accent: true; Layout.rightMargin: 28
            onClicked: {
                const automatic = root.selectedModel === "Auto"
                const sameConnection = baseUrl.text.trim() === root.settings.baseUrl && apiKey.text === root.settings.apiKey
                const model = automatic ? (sameConnection ? root.settings.model : "") : root.selectedModel
                root.fieldErrors = root.settings.validate(baseUrl.text, model, apiKey.text)
                if (Object.keys(root.fieldErrors).length > 0) { root.message = "请检查标出的字段，输入尚未保存"; return }
                const imageSupport = sameConnection && model === root.settings.model && root.settings.imageSupport
                const success = root.settings.saveSelection(baseUrl.text, model, apiKey.text, imageSupport, automatic)
                root.message = root.settings.status
                if (success) { root.saved(); root.close() }
            }
        }
    }
}
