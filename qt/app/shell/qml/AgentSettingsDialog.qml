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
    property var candidateDrafts: []
    property var editedCandidates: []
    property bool discoveryRequested: false
    property string discoveryBaseUrl: ""
    property string discoveryApiKey: ""
    signal saved()
    objectName: "agentSettingsDialog"
    modal: true
    anchors.centerIn: parent
    width: Math.min(560, parent.width - 48)
    height: Math.min(760, parent.height - 48)
    padding: 0
    closePolicy: Popup.CloseOnEscape
    standardButtons: Dialog.NoButton
    onClosed: {
        discoveryRequested = false
        discoveryApiKey = ""
        settings.cancelModelDiscovery()
    }
    background: Rectangle { radius: 22; color: Theme.surface; border.color: Theme.border }
    Overlay.modal: Rectangle { color: Qt.rgba(Theme.surface.r, Theme.surface.g, Theme.surface.b, 0.36) }

    function begin() {
        baseUrl.text = settings.baseUrl
        modelId.text = settings.model
        selectionMode.currentIndex = settings.automatic ? 0 : 1
        apiKey.text = settings.apiKey
        const candidates = settings.modelCandidates
        candidateDrafts = JSON.parse(JSON.stringify(candidates))
        editedCandidates = []
        discoveryRequested = false
        const preferred = candidates.find(function(item) { return item.model === settings.model })
        capability.currentIndex = preferred && preferred.capabilities.indexOf("image") >= 0 ? 1 : 0
        keyVisible = false
        fieldErrors = ({})
        settings.cancelModelDiscovery()
        modelSearch.text = ""
        message = settings.status
        open()
    }

    function connectionEdited() {
        discoveryRequested = false
        discoveryApiKey = ""
        settings.invalidateModels()
        modelId.text = ""
        capability.currentIndex = 0
        candidateDrafts = []
        editedCandidates = []
    }

    function readModels() {
        discoveryBaseUrl = baseUrl.text
        discoveryApiKey = apiKey.text
        discoveryRequested = false
        settings.fetchModels(discoveryBaseUrl, discoveryApiKey)
        discoveryRequested = settings.modelsLoading
    }

    function removeCandidate(model) {
        candidateDrafts = candidateDrafts.filter(function(item) { return item.model !== model })
        editedCandidates = editedCandidates.concat([model])
        message = "候选修改尚未保存"
    }

    Connections {
        target: root.settings
        function onModelsChanged() {
            if (!root.discoveryRequested || root.settings.modelsLoading) return
            root.discoveryRequested = false
            if (baseUrl.text !== root.discoveryBaseUrl || apiKey.text !== root.discoveryApiKey) return
            const discovered = root.settings.discoveredCandidates(root.discoveryBaseUrl, root.discoveryApiKey)
            root.discoveryApiKey = ""
            const drafts = root.candidateDrafts.slice()
            discovered.forEach(function(item) {
                if (root.editedCandidates.indexOf(item.model) < 0
                    && !drafts.some(function(saved) { return saved.model === item.model }))
                    drafts.push(item)
            })
            root.candidateDrafts = drafts
        }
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
            gradient: action.accent ? Theme.primaryFill : null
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
                    onTextEdited: root.connectionEdited()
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
                        onTextEdited: root.connectionEdited()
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
                        onClicked: root.readModels()
                    }
                }
                StudioComboBox {
                    id: selectionMode
                    objectName: "agentModelSelectionMode"
                    Layout.fillWidth: true
                    implicitHeight: 44
                    model: ["Auto · 自动选择", "手动 · 固定模型"]
                    Accessible.name: "模型选择方式"
                }
                Hint { Layout.fillWidth: true; text: selectionMode.currentIndex === 0 ? "按任务能力选择候选；暂时不可用时自动切换。只有一个候选时仍使用该模型。" : "每次请求固定使用下方模型。" }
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
                    placeholderText: selectionMode.currentIndex === 0 ? "首选候选模型 ID" : "固定模型 ID"
                    Accessible.name: "模型 ID"
                    onTextEdited: {
                        capability.currentIndex = 0
                        root.message = "模型已更换，请按模型文档重新确认图像输入能力"
                    }
                }
                FieldError { text: root.fieldErrors.model || "" }
            }
            ColumnLayout {
                visible: selectionMode.currentIndex === 0
                Layout.fillWidth: true
                Layout.leftMargin: 28
                Layout.rightMargin: 28
                spacing: 8
                FieldLabel { text: "Auto 候选" }
                Repeater {
                    model: root.candidateDrafts
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 3
                            Hint { Layout.fillWidth: true; text: modelData.model + " · 优先级 " + modelData.priority; color: Theme.text; elide: Text.ElideRight }
                            Hint {
                                Layout.fillWidth: true
                                text: (modelData.source === "gateway" ? "网关声明" : modelData.source === "configuration" ? "配置声明" : "原模型兼容声明，尚非能力验证")
                                    + " · " + modelData.capabilities.join(" / ")
                                wrapMode: Text.Wrap
                            }
                        }
                        ActionButton {
                            text: "移除"; compact: true; flat: true
                            onClicked: root.removeCandidate(modelData.model)
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    ModelField {
                        id: candidatePriority
                        objectName: "agentCandidatePriority"
                        Layout.preferredWidth: 82
                        text: "100"
                        validator: IntValidator { bottom: -10000; top: 10000 }
                        Accessible.name: "候选优先级"
                    }
                    StudioComboBox {
                        id: candidateCapabilities
                        objectName: "agentCandidateCapabilities"
                        Layout.fillWidth: true
                        implicitHeight: 44
                        model: ["聊天与工程工具", "聊天、工程工具与图像", "仅聊天"]
                        Accessible.name: "候选能力声明"
                    }
                }
                ActionButton {
                    objectName: "agentApplyCandidate"
                    text: "应用上方模型为候选"; compact: true
                    enabled: modelId.text.trim().length > 0 && candidatePriority.acceptableInput
                    onClicked: {
                        const capabilities = candidateCapabilities.currentIndex === 1 ? ["chat", "tools", "image"]
                            : candidateCapabilities.currentIndex === 2 ? ["chat"] : ["chat", "tools"]
                        const drafts = root.candidateDrafts.filter(function(item) { return item.model !== modelId.text.trim() })
                        drafts.push({ model: modelId.text.trim(), priority: Number(candidatePriority.text), capabilities: capabilities, source: "configuration" })
                        root.candidateDrafts = drafts
                        root.editedCandidates = root.editedCandidates.concat([modelId.text.trim()])
                        root.message = "候选修改尚未保存"
                    }
                }
                Hint { Layout.fillWidth: true; text: "优先级越大越优先。按模型文档声明能力；目录中的模型名称不代表已验证。" }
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
                text: "Auto 保留原模型作为首选候选；可添加其他候选或改用手动。启动时读取一次模型目录，也可刷新；保存不发送模型请求。新配置下次发送生效，已有对话保留。"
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
                const success = root.settings.saveRouting(baseUrl.text, modelId.text, apiKey.text, capability.currentIndex === 1, selectionMode.currentIndex === 0, root.candidateDrafts)
                root.message = root.settings.status
                if (success) { root.saved(); root.close() }
            }
        }
    }
}
