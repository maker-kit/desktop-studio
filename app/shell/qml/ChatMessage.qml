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
    readonly property bool isUser: message.role === "user"
    readonly property string sourceText: message.text || ""
    signal retryRequested()
    implicitHeight: roleRow.height + 4 + bubble.height
    objectName: isUser ? "agentUserMessage" : "agentAssistantMessage"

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
        x: bubble.x
        width: bubble.width
        height: 16
        spacing: 4
        Text {
            objectName: "chatMessageRole"
            text: root.isUser ? "你" : "Cavo"
            color: Theme.textMuted
            font.family: Theme.fontFamily; font.pixelSize: 10
        }
        Item { Layout.fillWidth: true }
        ActionButton {
            objectName: "chatCopyMessage"
            text: "复制"; flat: true; compact: true
            implicitHeight: 16; implicitWidth: 34; padding: 0; font.pixelSize: 10
            visible: root.sourceText.length > 0
            onClicked: {
                if (root.isUser) userText.copyWholeMessage()
                else markdown.copySource()
            }
        }
    }
    Rectangle {
        id: bubble
        objectName: "chatMessageBubble"
        width: root.isUser ? Math.min(root.width * 0.88, Math.max(88, measure.implicitWidth + 24, root.message.image ? 160 : 0)) : root.width * 0.94
        x: root.isUser ? root.width - width : 0
        y: roleRow.height + 4
        height: content.implicitHeight + 20
        radius: 12
        topLeftRadius: root.isUser ? 12 : 4
        topRightRadius: root.isUser ? 4 : 12
        color: root.isUser ? Theme.accentSoft : Theme.surfaceRaised
        border.width: 0
        Column {
            id: content
            x: 12; y: 10
            width: parent.width - 24
            spacing: 8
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
                color: Theme.text; selectionColor: Theme.accent; selectedTextColor: Theme.accentForeground
                font.family: Theme.fontFamily; font.pixelSize: 12
                onTextChanged: markdown.stylePlainText(textDocument)
                Component.onCompleted: markdown.stylePlainText(textDocument)
                function copyWholeMessage() {
                    const start = selectionStart, end = selectionEnd
                    selectAll(); copy(); select(start, end)
                }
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
                            color: Theme.text; selectionColor: Theme.accent; selectedTextColor: Theme.accentForeground
                            font.family: Theme.fontFamily; font.pixelSize: 12
                            onSelectedTextChanged: markdown.selectionActive = selectedText.length > 0
                            onActiveFocusChanged: if (!activeFocus && selectedText.length > 0) deselect()
                            onLinkActivated: function(link) { if (markdown.isSafeLink(link)) Qt.openUrlExternally(link) }
                        }
                        ScrollBar.horizontal: ScrollBar { policy: scroller.contentWidth > scroller.width ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff; height: 6 }
                    }
                }
            }
            Repeater {
                model: root.toolSteps
                delegate: RowLayout {
                    required property var modelData
                    width: content.width
                    spacing: 7
                    StudioIcon { name: modelData.state === "done" ? "check" : modelData.state === "running" ? "loader-circle" : "info"; width: 14; height: 14; color: modelData.state === "error" ? Theme.danger : Theme.textMuted }
                    Text {
                        Layout.fillWidth: true
                        text: root.toolLabel(modelData.tool) + " · " + (modelData.state === "running" ? "处理中" : modelData.state === "done" ? "已完成" : modelData.state === "cancelled" ? "已停止" : modelData.message || "未完成")
                        textFormat: Text.PlainText
                        wrapMode: Text.WordWrap; color: modelData.state === "error" ? Theme.danger : Theme.textMuted
                        font.family: Theme.fontFamily; font.pixelSize: 11; lineHeight: 1.5
                    }
                }
            }
            ActionButton {
                objectName: "agentRetry"
                visible: root.retryVisible
                text: "按当前版本重试"; compact: true
                enabled: root.retryEnabled
                onClicked: root.retryRequested()
            }
        }
    }
}
