pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Cavo.Studio

Item {
    id: root
    required property var message
    property var toolSteps: []
    property bool retryVisible: false
    property bool retryEnabled: true
    property bool newConversationVisible: false
    property bool turnRunning: false
    property string terminalLabel: ""
    property string activityLabel: ""
    property string actualModel: message.model || ""
    property string modelNotice: ""
    property bool detailsExpanded: false
    readonly property int failedAttempts: toolSteps.filter(step => step.state === "error").length
    property alias attachments: attachmentColumn.data
    readonly property bool isUser: message.role === "user"
    readonly property string sourceText: message.text || ""
    readonly property string bodyText: {
        const parts = sourceText.length ? [sourceText] : []
        for (const step of toolSteps) {
            const state = step.recoveredBy ? "后续已完成" : ({done: "已返回结果", error: "尝试未成功", cancelled: "已停止"})[step.state]
            parts.push(toolLabel(step.tool) + (state ? " · " + state : ""))
        }
        return parts.join("\n")
    }
    signal retryRequested()
    signal newConversationRequested()
    signal replyRequested(string id, string text)
    implicitHeight: attachmentColumn.y + attachmentColumn.implicitHeight
    objectName: isUser ? "agentUserMessage" : "agentAssistantMessage"
    Accessible.role: Accessible.StaticText
    Accessible.name: (isUser ? "你" : "Cavo") + "：" + sourceText

    function toolLabel(tool) {
        const labels = {mako__furniture__generate: "生成板件", mako__project__history: "工程历史",
            mako__scene__view: "切换视图", mako__cam__generate: "生成加工预览", mako__cam__edit: "编辑加工参数",
            mako__project__apply: "修改工程", mako__project__scene: "读取工程", mako__studio__status: "读取当前状态",
            mako__device__status: "读取设备状态", mako__cam__status: "读取加工状态"}
        return labels[tool] || "处理工程"
    }
    ChatMarkdown {
        id: markdown
        objectName: "chatMarkdown"
        sourceText: root.isUser ? "" : root.sourceText
        foreground: Theme.text
        mutedColor: Theme.textMuted
        linkColor: Theme.accent
        codeBackground: Theme.background
        fontFamily: Theme.fontFamily
    }
    Text {
        id: measure
        visible: false
        text: root.sourceText
        textFormat: Text.PlainText
        font.family: Theme.fontFamily; font.pixelSize: 12
    }
    RowLayout {
        id: roleRow
        visible: !root.isUser
        x: bubble.x
        width: root.actualModel.length || root.turnRunning ? root.width * 0.94 : bubble.width
        height: visible ? 16 : 0
        spacing: 4
        Text {
            objectName: "chatMessageRole"
            text: "Cavo"
            color: Theme.textMuted
            font.family: Theme.fontFamily; font.pixelSize: 10
        }
        Item { Layout.fillWidth: true }
        Text {
            objectName: "agentActualModel"
            visible: root.actualModel.length > 0
            text: root.actualModel
            Layout.maximumWidth: roleRow.width * 0.48
            elide: Text.ElideRight
            textFormat: Text.PlainText
            color: Theme.textMuted
            font.family: Theme.fontFamily; font.pixelSize: 10
        }
        Text {
            objectName: "agentActivityLabel"
            visible: root.turnRunning && root.activityLabel.length > 0
            text: root.activityLabel
            textFormat: Text.PlainText
            color: Theme.textMuted
            font.family: Theme.fontFamily; font.pixelSize: 10
        }
    }
    Text {
        id: routeNotice
        objectName: "agentModelNotice"
        visible: !root.isUser && root.modelNotice.length > 0
        width: root.width * 0.94
        x: bubble.x
        y: roleRow.height + 3
        text: root.modelNotice
        textFormat: Text.PlainText
        elide: Text.ElideRight
        color: Theme.textMuted
        font.family: Theme.fontFamily; font.pixelSize: 10
    }
    Rectangle {
        id: bubble
        objectName: "chatMessageBubble"
        width: Math.min(root.width * (root.isUser ? 0.88 : 0.94), Math.max(72, measure.implicitWidth + 16,
            root.message.image ? 160 : 0, root.toolSteps.length ? root.width * 0.94 : 0))
        x: root.isUser ? root.width - width : 0
        y: root.isUser ? 0 : roleRow.height + 4 + (routeNotice.visible ? routeNotice.height + 3 : 0)
        height: content.implicitHeight + 12
        radius: 12
        topLeftRadius: root.isUser ? 12 : 4
        topRightRadius: root.isUser ? 4 : 12
        color: root.isUser ? Theme.accentSoft : Theme.surfaceRaised
        border.width: 0
        Column {
            id: content
            x: 8; y: 6
            width: parent.width - 16
            spacing: 4
            Rectangle {
                objectName: "chatSentReference"
                width: parent.width
                height: visible ? sentReference.implicitHeight + 12 : 0
                visible: !!root.message.reference
                radius: 6; color: Theme.background
                Text {
                    id: sentReference
                    x: 7; y: 6; width: parent.width - 14
                    text: root.message.reference ? root.message.reference.source + " · " + root.message.reference.summary : ""
                    textFormat: Text.PlainText
                    maximumLineCount: 2; elide: Text.ElideRight; wrapMode: Text.WordWrap
                    color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10
                }
            }
            Image {
                objectName: "agentMessageImage"
                width: parent.width
                height: visible ? Math.min(128, width) : 0
                visible: !!root.message.image
                source: root.message.image ? root.message.image.url : ""
                sourceSize.width: 256; sourceSize.height: 256
                fillMode: Image.PreserveAspectFit
            }
            TextEdit {
                id: userText
                objectName: "chatUserText"
                width: parent.width
                height: contentHeight
                visible: root.isUser && root.sourceText.length > 0
                text: root.isUser ? root.sourceText : ""
                textFormat: TextEdit.PlainText
                readOnly: true; selectByMouse: true; activeFocusOnPress: true
                wrapMode: TextEdit.Wrap
                horizontalAlignment: TextEdit.AlignLeft
                color: Theme.text; selectionColor: Theme.selection; selectedTextColor: Theme.selectionText
                font.family: Theme.fontFamily; font.pixelSize: 12
                onTextChanged: markdown.stylePlainText(textDocument)
                Component.onCompleted: markdown.stylePlainText(textDocument)
            }
            Repeater {
                model: root.isUser ? [] : markdown.segments
                delegate: Rectangle {
                    id: segment
                    required property var modelData
                    readonly property bool scrollable: modelData.kind === "code" || modelData.kind === "table"
                    readonly property real inset: modelData.kind === "code" || modelData.kind === "quote" ? 10 : 0
                    width: content.width
                    height: scroller.height + inset * 2
                    color: modelData.kind === "code" || modelData.kind === "quote" ? Theme.background : "transparent"
                    radius: 8
                    Flickable {
                        id: scroller
                        objectName: segment.scrollable ? "chatHorizontalBlock" : "chatTextBlock"
                        x: segment.inset; y: segment.inset
                        width: parent.width - segment.inset * 2
                        height: body.contentHeight + (contentWidth > width ? 9 : 0)
                        contentWidth: Math.max(width, body.contentWidth)
                        contentHeight: height
                        clip: true
                        interactive: segment.scrollable && contentWidth > width
                        flickableDirection: Flickable.HorizontalFlick
                        boundsBehavior: Flickable.StopAtBounds
                        TextEdit {
                            id: body
                            objectName: "chatMarkdownText"
                            width: scroller.width
                            height: contentHeight
                            text: segment.modelData.html
                            textFormat: TextEdit.RichText
                            readOnly: true; selectByMouse: true; activeFocusOnPress: true
                            wrapMode: segment.scrollable ? TextEdit.NoWrap : TextEdit.Wrap
                            horizontalAlignment: TextEdit.AlignLeft
                            color: Theme.text; selectionColor: Theme.selection; selectedTextColor: Theme.selectionText
                            font.family: Theme.fontFamily; font.pixelSize: 12
                            onSelectedTextChanged: markdown.selectionActive = selectedText.length > 0
                            onActiveFocusChanged: if (!activeFocus && selectedText.length > 0) deselect()
                            onLinkActivated: function(link) { if (markdown.isSafeLink(link)) Qt.openUrlExternally(link) }
                        }
                        ScrollBar.horizontal: ScrollBar { policy: scroller.contentWidth > scroller.width ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff; height: 6 }
                    }
                }
            }
            Text {
                objectName: "agentAttemptStatus"
                visible: root.turnRunning && root.failedAttempts > 0
                width: content.width
                text: "尝试未成功，仍在处理"
                color: Theme.textMuted
                font.family: Theme.fontFamily; font.pixelSize: 11
            }
            ToolButton {
                objectName: "agentExecutionDetailsToggle"
                visible: root.toolSteps.length > 0
                text: (root.detailsExpanded ? "收起" : "查看") + "执行详情（" + root.toolSteps.length + "）"
                font.family: Theme.fontFamily; font.pixelSize: 11
                onClicked: root.detailsExpanded = !root.detailsExpanded
            }
            Repeater {
                model: root.detailsExpanded ? root.toolSteps : []
                delegate: Column {
                    required property var modelData
                    width: content.width
                    spacing: 3
                    Text {
                        width: parent.width
                        text: root.toolLabel(modelData.tool) + " · " + (modelData.recoveredBy ? "后续操作已完成" : modelData.state === "running" ? "处理中" : modelData.state === "done" ? "已返回结果" : modelData.state === "cancelled" ? "已停止" : root.turnRunning ? "尝试未成功，仍在处理" : "尝试未成功")
                        textFormat: Text.PlainText
                        wrapMode: Text.WordWrap; color: Theme.textMuted
                        font.family: Theme.fontFamily; font.pixelSize: 11; lineHeight: 1.2
                    }
                    TextEdit {
                        objectName: "agentExecutionRawDetail"
                        width: parent.width
                        visible: text.length > 0
                        height: visible ? contentHeight : 0
                        text: parent.modelData.errorDetail || (parent.modelData.evidence && Object.keys(parent.modelData.evidence).length
                            ? JSON.stringify(parent.modelData.evidence, null, 2) : "")
                        textFormat: TextEdit.PlainText
                        readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap
                        color: Theme.textMuted; selectionColor: Theme.selection; selectedTextColor: Theme.selectionText
                        font.family: Theme.fontFamily; font.pixelSize: 10
                    }
                }
            }
            ActionButton {
                objectName: "agentNewConversation"
                visible: root.newConversationVisible
                text: "开启新对话"; compact: true
                enabled: !root.turnRunning
                onClicked: root.newConversationRequested()
            }
            ActionButton {
                objectName: "agentRetry"
                visible: root.retryVisible && !root.newConversationVisible
                text: "按当前版本重试"; compact: true
                enabled: root.retryEnabled
                onClicked: root.retryRequested()
            }
        }
    }
    ChatTurnActivity {
        id: activity
        objectName: "agentTurnActivity"
        visible: !root.isUser && root.turnRunning
        x: bubble.x
        y: bubble.y + bubble.height + 2
        width: bubble.width
        height: 10
    }
    Item {
        id: actionRow
        objectName: "chatMessageActionRow"
        x: bubble.x
        y: activity.visible ? activity.y + activity.height + 2 : bubble.y + bubble.height + 2
        width: bubble.width
        height: actions.implicitHeight
        ChatMessageActions {
            id: actions
            anchors.left: root.isUser ? undefined : parent.left
            anchors.right: root.isUser ? parent.right : undefined
            body: root.bodyText
            onReplyRequested: root.replyRequested(root.message.id || "", root.bodyText)
        }
    }
    Text {
        id: terminal
        objectName: "agentTurnOutcome"
        visible: !root.isUser && !root.turnRunning && root.terminalLabel.length > 0
        x: bubble.x
        y: actionRow.y + actionRow.height + 2
        width: root.width * 0.94
        text: root.terminalLabel
        textFormat: Text.PlainText
        wrapMode: Text.WordWrap
        color: root.retryVisible ? Theme.danger : Theme.textMuted
        font.family: Theme.fontFamily; font.pixelSize: 10
    }
    Column {
        id: attachmentColumn
        x: bubble.x
        y: (terminal.visible ? terminal.y + terminal.height : actionRow.y + actionRow.height)
            + (implicitHeight > 0 ? 4 : 0)
        width: root.width * 0.94
        spacing: 6
    }
}
