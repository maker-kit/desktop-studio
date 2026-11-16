pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Cavo.Studio

RowLayout {
    id: root
    required property string body
    property string feedback: ""
    signal replyRequested()
    spacing: 0
    ChatMarkdown { id: clipboard }
    Timer { id: feedbackTimer; interval: 1800; onTriggered: root.feedback = "" }
    ToolTip { visible: root.feedback.length > 0; text: root.feedback }
    ActionButton {
        objectName: "chatCopyMessage"
        text: "复制消息"; iconName: "copy"; iconOnly: true; flat: true
        implicitWidth: 24; implicitHeight: 24; iconSize: 14; hoverTip: text
        enabled: root.body.length > 0
        onClicked: {
            root.feedback = clipboard.copyText(root.body) ? "已复制" : "复制失败，请选中正文复制"
            feedbackTimer.restart()
        }
    }
    ActionButton {
        objectName: "chatReplyMessage"
        text: "引用回复"; iconName: "reply"; iconOnly: true; flat: true
        implicitWidth: 24; implicitHeight: 24; iconSize: 14; hoverTip: text
        enabled: root.body.length > 0
        onClicked: root.replyRequested()
    }
}
