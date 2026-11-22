pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Cavo.Studio

Rectangle {
    id: root
    required property AppController controller
    property bool editable: false
    property bool restoringContext: false
    property string selectionName: ""
    readonly property real scrollPosition: agentScroll.contentItem.contentY
    property alias prompt: agentPrompt
    signal closeRequested()
    signal submitRequested(var input)
    signal attachImageRequested()
    signal settingsRequested()
    function restoreScroll(position) { agentScroll.contentItem.contentY = position }
    function executionSummary(outcome) {
        if (!outcome) return ""
        const summary = outcome.summary || ""
        return outcome.terminal !== "completed" && outcome.execution_summary
            ? summary + "；" + outcome.execution_summary : summary
    }
    function proposalsForTurn(turnId) {
        return root.controller.furnitureProposals.filter(function(proposal) { return proposal.turnId === turnId })
    }
    function proposalsForMessage(index) {
        const messages = root.controller.agent.messages
        const message = messages[index]
        if (!message || message.role !== "assistant") return []
        for (let next = index + 1; next < messages.length; ++next)
            if (messages[next].role === "assistant" && messages[next].turnId === message.turnId) return []
        return proposalsForTurn(message.turnId)
    }
    function containsItem(item) {
        for (let candidate = item; candidate; candidate = candidate.parent)
            if (candidate === root) return true
        return false
    }
    objectName: "assistantPanelView"
    anchors.fill: parent
    color: Theme.surface
    border.color: Theme.border
    clip: true

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            objectName: "assistantPanelHeader"
            Layout.fillWidth: true
            Layout.preferredHeight: 43
            Layout.minimumHeight: Layout.preferredHeight
            Layout.maximumHeight: Layout.preferredHeight
            Layout.leftMargin: 14
            Layout.rightMargin: 8
            Text { text: "AI 助手"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 13; font.weight: Font.DemiBold }
            Item { Layout.fillWidth: true }
            Button {
                id: closeAssistantButton
                objectName: "closeAssistantPanel"
                Accessible.name: "关闭 AI 助手"
                implicitWidth: 32
                implicitHeight: 32
                onClicked: root.closeRequested()
                background: Rectangle { radius: 7; color: closeAssistantButton.hovered ? Theme.surfaceHover : "transparent" }
                contentItem: Item { StudioIcon { anchors.centerIn: parent; name: "x"; color: Theme.textMuted; width: 16; height: 16 } }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
            }
        }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border }

        StudioScrollView {
            id: agentScroll
            objectName: "aiPanel"
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            Column {
                width: root.width - 32
                x: 16
                spacing: 8
                topPadding: 12
                bottomPadding: 12

                Text {
                    width: parent.width
                    text: root.controller.agent.statusLabel
                    visible: root.controller.agent.state !== "running"
                    textFormat: Text.PlainText
                    color: root.controller.agent.state === "error" ? Theme.danger : Theme.textMuted
                    font.family: Theme.fontFamily
                    font.pixelSize: 10
                    wrapMode: Text.WordWrap
                }

                ChatMessage {
                    objectName: "pendingHomeMessage"
                    width: parent.width
                    visible: root.controller.startupPrompt.length > 0 && root.controller.agent.messages.length === 0
                    message: ({id: "pending-home", role: "user", text: root.controller.startupPrompt})
                }
                Repeater {
                    model: root.controller.agent.messages
                    delegate: ChatMessage {
                        required property var modelData
                        required property int index
                        readonly property bool currentTurn: modelData.turnId === root.controller.agent.turnId && modelData.role === "assistant"
                        width: parent.width
                        message: modelData
                        toolSteps: currentTurn && index === root.controller.agent.messages.length - 1 ? root.controller.agent.toolSteps : modelData.toolSteps || []
                        turnRunning: currentTurn && index === root.controller.agent.messages.length - 1 && root.controller.agent.state === "running"
                        activityLabel: root.controller.agent.activityLabel
                        actualModel: currentTurn ? root.controller.agent.actualModel : modelData.model || ""
                        modelNotice: currentTurn ? root.controller.agent.modelNotice : ""
                        terminalLabel: currentTurn && index === root.controller.agent.messages.length - 1
                            ? root.executionSummary(root.controller.agent.outcome)
                            : root.executionSummary(modelData.outcome)
                        retryVisible: currentTurn && index === root.controller.agent.messages.length - 1 && root.controller.agent.state === "error" && root.controller.agent.lastPrompt.length > 0
                        retryEnabled: !root.controller.workflowBusy && !root.controller.project.busy && !root.controller.projectOpening
                        newConversationVisible: retryVisible && ["context_budget_exceeded", "context_length_exceeded"].includes(root.controller.agent.outcome.code)
                        onNewConversationRequested: root.controller.agent.startNewConversation()
                        onRetryRequested: { root.controller.agent.draft = root.controller.agent.lastPrompt; root.submitRequested(agentPrompt) }
                        onReplyRequested: function(id, text) { root.controller.agent.quoteMessage(id, text) }
                        attachments: Repeater {
                            model: root.proposalsForMessage(index)
                            delegate: FurnitureProposalCard {
                                required property var modelData
                                width: parent ? parent.width : 0
                                controller: root.controller
                                proposal: modelData
                            }
                        }
                    }
                }
                ChatMessage {
                    width: parent.width
                    visible: !root.controller.startupPrompt.length && root.controller.agent.messages.length === 0 && root.controller.agent.toolSteps.length === 0 && root.controller.agent.state !== "running"
                    message: ({id: "welcome", role: "assistant", text: "你好，我是 Cavo。告诉我想做什么，或先选择一个部件继续编辑。"})
                    onReplyRequested: function(id, text) { root.controller.agent.quoteMessage(id, text) }
                }
                ChatMessage {
                    width: parent.width
                    visible: (root.controller.agent.messages.length === 0 || root.controller.agent.messages[root.controller.agent.messages.length - 1].role !== "assistant"
                        || root.controller.agent.messages[root.controller.agent.messages.length - 1].turnId !== root.controller.agent.turnId)
                        && (root.controller.agent.state === "running" || root.controller.agent.toolSteps.length > 0 || (root.controller.agent.state === "error" && root.controller.agent.lastPrompt.length > 0))
                    message: ({id: "task-" + root.controller.agent.turnId, role: "assistant", text: ""})
                    toolSteps: root.controller.agent.toolSteps
                    turnRunning: root.controller.agent.state === "running"
                    activityLabel: root.controller.agent.activityLabel
                    actualModel: root.controller.agent.actualModel
                    modelNotice: root.controller.agent.modelNotice
                    terminalLabel: root.executionSummary(root.controller.agent.outcome)
                    retryVisible: root.controller.agent.state === "error" && root.controller.agent.lastPrompt.length > 0
                    retryEnabled: !root.controller.workflowBusy && !root.controller.project.busy && !root.controller.projectOpening
                    newConversationVisible: retryVisible && ["context_budget_exceeded", "context_length_exceeded"].includes(root.controller.agent.outcome.code)
                    onNewConversationRequested: root.controller.agent.startNewConversation()
                    onRetryRequested: { root.controller.agent.draft = root.controller.agent.lastPrompt; root.submitRequested(agentPrompt) }
                    onReplyRequested: function(id, text) { root.controller.agent.quoteMessage(id, text) }
                    attachments: Repeater {
                        model: root.proposalsForTurn(root.controller.agent.turnId)
                        delegate: FurnitureProposalCard {
                            required property var modelData
                            width: parent ? parent.width : 0
                            controller: root.controller
                            proposal: modelData
                        }
                    }
                }
            }
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.margins: 16
            spacing: 8
            Rectangle {
                objectName: "agentScope"
                Layout.fillWidth: true
                implicitHeight: 34
                radius: 6; color: Theme.accentSoft
                RowLayout {
                    anchors.fill: parent; anchors.leftMargin: 9; anchors.rightMargin: 7
                    Text { Layout.fillWidth: true; text: "修改范围 · " + root.selectionName; elide: Text.ElideRight; color: Theme.accent; font.family: Theme.fontFamily; font.pixelSize: 11; font.weight: Font.Medium }
                    ActionButton { visible: root.controller.scene3d.selectedNodeId.length > 0 || root.controller.selectedObjectId.length > 0; text: "清除选择"; iconName: "x"; iconOnly: true; flat: true; implicitWidth: 24; implicitHeight: 24; onClicked: { root.controller.scene3d.selectNode(""); root.controller.selectSceneObject("") } }
                }
            }
            Text { text: "发送时固定选区 · r" + root.controller.project.revision; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
            Item {
                Layout.fillWidth: true
                implicitHeight: agentPresets.implicitHeight
                Flow {
                    id: agentPresets; width: parent.width; spacing: 4
                    Repeater {
                        model: root.controller.aiDraft || !!root.controller.proposalScene
                            ? [{label: "活动盖盒", prompt: "生成一个300×200×120毫米的活动盖榫卯盒独立方案，板厚3毫米，榫宽15毫米，配合间隙0.2毫米，活动盖间隙0.2毫米，无孔，单张板1000×700毫米，排版间距10毫米。"},
                               {label: "单板榫卯桌", prompt: "生成一张1200×700×740毫米的单板榫卯桌独立方案。"}]
                            : [{label: "生成桌子", prompt: "生成一张 1200 × 700 × 740 mm 的桌子"},
                            {label: "整桌加长", prompt: "把整桌加长到 1400 mm"},
                            {label: "板面文字", prompt: "在选中的板面加文字‘MAKE ROOM’"},
                            {label: "板式盒", prompt: "生成一个 180 × 180 × 90 mm 的板式盒"}]
                        ActionButton {
                            required property var modelData
                            text: modelData.label; compact: true; implicitHeight: 28
                            onClicked: { root.controller.agent.draft = modelData.prompt; agentPrompt.forceActiveFocus() }
                        }
                    }
                }
            }
            ActionButton {
                visible: !root.controller.agentSettings.configured
                text: root.controller.agentSettings.connectionConfigured ? "选择 AI 模型" : "先设置 AI 模型"; iconName: "settings-2"; flat: true
                Layout.fillWidth: true
                onClicked: { root.settingsRequested() }
            }
            Rectangle {
                objectName: "agentPendingImage"
                visible: !!root.controller.agent.imageAttachment.url
                Layout.fillWidth: true
                implicitHeight: 64
                radius: 8
                color: Theme.surfaceRaised
                border.color: Theme.border
                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 8
                    Image {
                        objectName: "agentImagePreview"
                        Layout.preferredWidth: 48
                        Layout.preferredHeight: 48
                        source: root.controller.agent.imageAttachment.url || ""
                        sourceSize.width: 96
                        sourceSize.height: 96
                        fillMode: Image.PreserveAspectFit
                    }
                    Text {
                        Layout.fillWidth: true
                        text: root.controller.agent.imageAttachment.name || ""
                        textFormat: Text.PlainText
                        elide: Text.ElideMiddle
                        color: Theme.textMuted
                        font.family: Theme.fontFamily
                        font.pixelSize: 10
                    }
                    ActionButton {
                        objectName: "agentRemoveImage"
                        text: "移除图片"; iconName: "x"; iconOnly: true
                        enabled: root.controller.agent.state !== "running"
                        hoverTip: text
                        onClicked: root.controller.agent.clearImage()
                    }
                }
            }
            Connections {
                target: root.controller.agent
                function onDraftChanged() {
                    if (agentPrompt.text !== root.controller.agent.draft) agentPrompt.text = root.controller.agent.draft
                }
            }
            Rectangle {
                objectName: "agentPendingReference"
                visible: !!root.controller.agent.reference.id
                Layout.fillWidth: true
                implicitHeight: 48
                radius: 6; color: Theme.surfaceRaised
                RowLayout {
                    anchors.fill: parent; anchors.margins: 8
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text { text: "引用 · " + (root.controller.agent.reference.source || ""); color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10 }
                        Text { Layout.fillWidth: true; text: root.controller.agent.reference.summary || ""; textFormat: Text.PlainText; elide: Text.ElideRight; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 11 }
                    }
                    ActionButton { objectName: "cancelAgentReference"; text: "取消引用"; iconName: "x"; iconOnly: true; hoverTip: text; implicitWidth: 28; implicitHeight: 28; onClicked: root.controller.agent.clearReference() }
                }
            }
            TextArea {
                id: agentPrompt
                objectName: "agentPrompt"
                text: root.controller.agent.draft
                onTextChanged: if (!root.restoringContext) root.controller.agent.draft = text
                enabled: root.controller.agent.state !== "running"
                Layout.fillWidth: true
                implicitHeight: 72
                placeholderText: "继续修改这份工程…"
                wrapMode: TextEdit.Wrap
                color: Theme.text
                placeholderTextColor: Theme.textMuted
                font.family: Theme.fontFamily
                font.pixelSize: 12
                padding: 10
                Keys.priority: Keys.BeforeItem
                Keys.onPressed: function(event) {
                    if (event.key !== Qt.Key_Return && event.key !== Qt.Key_Enter) return
                    if (event.modifiers & Qt.ShiftModifier) return
                    if (inputMethodComposing) { event.accepted = false; return }
                    event.accepted = true
                    if (!event.isAutoRepeat && root.editable && root.controller.agent.state !== "running")
                        root.submitRequested(agentPrompt)
                }
                background: Rectangle { radius: 10; color: Theme.background; border.color: agentPrompt.activeFocus ? Theme.accent : Theme.border }
            }
            Text {
                Layout.fillWidth: true
                visible: text.length > 0
                text: root.controller.agentSettings.modelsStatus
                wrapMode: Text.WordWrap; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11
            }
            RowLayout {
                Layout.fillWidth: true
                ActionButton {
                    objectName: "agentAttachImage"
                    text: "添加图片"; iconName: "image-plus"; iconOnly: true
                    enabled: root.editable && root.controller.agent.state !== "running" && root.controller.agent.imageSupport
                    hoverTip: "添加图片，填写要求后发送"
                    onClicked: root.attachImageRequested()
                }
                StudioComboBox {
                    id: chatModel
                    objectName: "agentChatModel"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 50
                    implicitHeight: 30
                    font.pixelSize: 11
                    model: {
                        const available = root.controller.agentSettings.models.slice()
                        const selected = root.controller.agentSettings.model
                        if (selected && available.indexOf(selected) < 0) available.unshift(selected)
                        available.unshift("Auto")
                        return available
                    }
                    currentIndex: model.indexOf(root.controller.agentSettings.modelSelection)
                    displayText: currentIndex < 0 ? "选择模型" : currentText
                    Accessible.name: "当前 AI 模型"
                    onActivated: {
                        if (!root.controller.agentSettings.selectModel(currentText)) root.controller.showToast(root.controller.agentSettings.status)
                        currentIndex = Qt.binding(function() { return chatModel.model.indexOf(root.controller.agentSettings.modelSelection) })
                    }
                }
                ActionButton {
                    objectName: "agentChatRefreshModels"
                    text: "刷新模型"; iconName: "refresh-cw"; iconOnly: true; flat: true; implicitWidth: 28; implicitHeight: 28
                    enabled: root.controller.agentSettings.connectionConfigured && !root.controller.agentSettings.modelsLoading
                    onClicked: root.controller.agentSettings.fetchModels(root.controller.agentSettings.baseUrl, root.controller.agentSettings.apiKey)
                }
                ActionButton {
                    objectName: "agentSend"
                    text: root.controller.agent.state === "running" ? "停止" : "发送"
                    iconName: root.controller.agent.state === "running" ? "" : "arrow-up"
                    iconOnly: root.controller.agent.state !== "running"
                    accent: true
                    compact: true
                    enabled: (root.editable && agentPrompt.text.trim().length > 0) || root.controller.agent.state === "running"
                    onClicked: root.controller.agent.state === "running" ? root.controller.agent.cancel() : root.submitRequested(agentPrompt)
                }
            }
        }
    }
}
