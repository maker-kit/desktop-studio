pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Cavo.Studio

Item {
    id: root
    required property AppController controller
    required property var proposal
    objectName: "furnitureProposal_" + proposal.id
    readonly property bool available: proposal.state === "ready"
    readonly property bool opened: proposal.state === "opened"
    readonly property string bodyText: proposal.title + "\n" + proposal.widthMm + " × " + proposal.depthMm + " × " + proposal.heightMm
        + " mm · 板厚 " + proposal.thicknessMm + " mm\n" + proposal.partCount + " 个板件 · 源版本 r" + proposal.sourceRevision
    implicitHeight: bubble.height + 2 + actions.implicitHeight
    Rectangle {
        id: bubble
        width: parent.width
        height: content.implicitHeight + 12
        radius: 10
        color: Theme.surfaceHover
        ColumnLayout {
            id: content
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            anchors.leftMargin: 8; anchors.rightMargin: 8; anchors.topMargin: 6
            spacing: 4
            RowLayout {
                Layout.fillWidth: true
                StudioIcon { name: root.opened ? "check" : root.proposal.state === "expired" ? "info" : "box"; width: 16; height: 16; color: Theme.textMuted }
                Text {
                    Layout.fillWidth: true
                    text: ({ready: "方案已准备好", generating: "正在生成方案…", opening: "正在打开方案…", opened: "已打开方案", expired: "方案已过期", discarded: "已放弃方案", error: "方案生成失败"})[root.proposal.state] || ""
                    color: root.proposal.state === "error" ? Theme.danger : Theme.textMuted
                    font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap
                }
            }
            Text { Layout.fillWidth: true; text: root.proposal.title; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 13; font.weight: Font.Medium; wrapMode: Text.WordWrap }
            Text { Layout.fillWidth: true; text: "新工程方案 · 源版本 r" + root.proposal.sourceRevision; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
            Text { Layout.fillWidth: true; text: root.proposal.widthMm + " × " + root.proposal.depthMm + " × " + root.proposal.heightMm + " mm · 板厚 " + root.proposal.thicknessMm + " mm"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
            Text { visible: root.proposal.partCount > 0; Layout.fillWidth: true; text: root.proposal.partCount + " 个板件 · 可继续编辑"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
            Text { Layout.fillWidth: true; text: root.proposal.message || "源工程保持原样"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
            RowLayout {
                Layout.fillWidth: true
                visible: root.available || root.opened || root.proposal.state === "generating"
                ActionButton {
                    objectName: "openFurnitureProposal_" + root.proposal.id
                    Layout.fillWidth: true
                    visible: root.available || root.opened
                    text: root.opened ? "查看工程" : "打开此方案"
                    accent: true
                    enabled: !root.controller.workflowBusy && !root.controller.project.busy && !root.controller.projectOpening && root.controller.agent.state !== "running"
                    onClicked: root.controller.openFurnitureProposal(root.proposal.id)
                }
                ActionButton { objectName: "discardFurnitureProposal_" + root.proposal.id; text: "放弃"; visible: !root.opened; onClicked: root.controller.discardFurnitureProposal(root.proposal.id) }
            }
        }
    }
    ChatMessageActions {
        id: actions
        anchors.left: parent.left
        y: bubble.height + 2
        body: root.bodyText
        onReplyRequested: root.controller.agent.quoteMessage("proposal-" + root.proposal.id, root.bodyText)
    }
}
