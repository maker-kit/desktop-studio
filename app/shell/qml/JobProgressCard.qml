pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Cavo.Studio

Rectangle {
    id: root
    required property AppController controller
    readonly property bool downloading: controller.device.jobPhase === "downloading"
    readonly property real authoritativeJobProgress: downloading
        ? (controller.device.downloadTotal > 0 ? controller.device.downloadReceived / controller.device.downloadTotal : 0)
        : controller.device.jobProgress >= 0
        ? controller.device.jobProgress / 100 : controller.device.jobPhase === "finished" ? 1 : 0
    readonly property string jobPhaseLabel: {
        if (controller.device.dispatchStage === "awaiting_download_acceptance") return "等待设备受理下载"
        if (controller.device.dispatchStage === "awaiting_downloaded" && controller.device.jobPhase === "unknown") return "等待设备下载状态"
        if (controller.device.dispatchStage === "terminal_unknown" && controller.device.jobPhase !== "running")
            return "旧准备已失效 · 当前设备：" + ({empty: "空闲", downloaded: "已下载", loaded: "已装载",
                finished: "已完成", failed: "失败", cancelled: "已取消", downloading: "正在下载"}[controller.device.jobPhase] || "状态待确认")
        switch (controller.device.jobPhase) {
        case "downloading": return "下载进度"
        case "downloaded": return controller.device.dispatchStage === "awaiting_loaded" ? "正在装载" : "设备已下载"
        case "loaded": return controller.device.dispatchStage === "awaiting_homed" ? "正在回零" : "文件已就绪"
        case "running": return "加工进度"
        case "finished": return "加工完成"
        case "cancelled": return "加工已停止"
        case "failed": return "加工失败"
        case "terminal_unknown": return "作业终态未知，请恢复连接"
        default: return "尚无设备作业"
        }
    }


    Layout.fillWidth: true
    implicitHeight: jobColumn.implicitHeight + 22
    radius: 11
    color: Theme.surfaceRaised
    border.color: Theme.border
    ColumnLayout {
        id: jobColumn
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 11
        spacing: 7
        Text { text: "当前作业"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.DemiBold }
        Repeater {
            model: root.controller.jobPreparationSteps
            delegate: RowLayout {
                required property var modelData
                required property int index
                Layout.fillWidth: true
                spacing: 6
                Item {
                    width: 12; height: 16
                    readonly property bool waiting: modelData.state === "current" && index < 5
                    BrandActivity { anchors.centerIn: parent; active: parent.waiting }
                    StudioIcon { anchors.centerIn: parent; visible: !parent.waiting; name: modelData.state === "done" ? "check" : modelData.state === "failed" ? "x" : "chevron-right"; width: 12; height: 12; color: modelData.state === "current" ? Theme.accent : Theme.textMuted }
                }
                Text { text: modelData.label; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 10 }
                Item { Layout.fillWidth: true }
                Text {
                    text: modelData.detail || (modelData.state === "done" ? "完成" : modelData.state === "current" ? (index === 5 ? "等待确认" : "处理中") : modelData.state === "failed" ? "失败" : modelData.state === "unknown" ? "终态未知" : modelData.state === "cancelled" ? "已取消" : "等待")
                    color: modelData.state === "failed" ? Theme.danger : Theme.textMuted
                    font.family: Theme.fontFamily; font.pixelSize: 10
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Text { text: root.jobPhaseLabel; Layout.fillWidth: true; wrapMode: Text.WordWrap; color: root.controller.device.jobPhase === "failed" ? Theme.danger : Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10 }
            Item { Layout.fillWidth: true }
            Text { text: root.downloading && root.controller.device.downloadTotal > 0
                    ? Math.floor(root.authoritativeJobProgress * 100) + "%"
                    : root.controller.device.jobPhase === "running" && root.controller.device.jobProgress >= 0 ? root.controller.device.jobProgress + "%" : ""; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10 }
        }
        Text {
            objectName: "dispatchStatusReason"
            visible: text.length > 0
            text: root.controller.device.dispatchStatusLabel
            Layout.fillWidth: true; wrapMode: Text.WordWrap
            color: Theme.danger; font.family: Theme.fontFamily; font.pixelSize: 11
        }
        ActionButton {
            visible: root.controller.device.dispatchStage === "terminal_unknown"
                && root.controller.device.connectionState === "connected"
            text: "重新同步设备状态"; compact: true
            onClicked: root.controller.device.synchronizeState()
        }
        Text {
            visible: root.downloading && root.controller.device.downloadReceived >= 0
            text: root.controller.device.downloadReceived + (root.controller.device.downloadTotal > 0 ? " / " + root.controller.device.downloadTotal : "") + " B"
            color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10
        }
        ProgressBar {
            id: jobProgress
            objectName: "deviceJobProgress"
            Layout.fillWidth: true
            implicitHeight: 6
            visible: root.downloading || root.controller.device.jobPhase === "running" || root.controller.device.jobPhase === "finished"
            from: 0
            to: 1
            value: root.authoritativeJobProgress
            indeterminate: root.downloading ? root.controller.device.downloadTotal <= 0
                : root.controller.device.jobProgress < 0 && root.controller.device.jobPhase !== "finished"
            Accessible.name: "设备权威作业进度"
            background: Rectangle {
                implicitHeight: 4
                radius: 2
                color: Theme.surfaceHover
            }
            contentItem: Item {
                implicitHeight: 4
                Rectangle {
                    id: progressFill
                    objectName: "deviceJobProgressFill"
                    width: jobProgress.indeterminate
                           ? Math.max(24, parent.width * 0.28)
                           : parent.width * jobProgress.visualPosition
                    height: 4
                    radius: 2
                    color: Theme.accent
                    x: 0
                    SequentialAnimation on x {
                        running: jobProgress.visible && jobProgress.indeterminate
                        loops: Animation.Infinite
                        NumberAnimation { from: 0; to: Math.max(0, progressFill.parent.width - progressFill.width); duration: 900 }
                        NumberAnimation { to: 0; duration: 900 }
                        onStopped: progressFill.x = 0
                    }
                }
            }
        }
    }
}
