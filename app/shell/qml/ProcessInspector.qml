pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Cavo.Studio

ColumnLayout {
    id: root

    objectName: "processInspector"
    required property AppController controller
    required property var selectedObject
    required property bool editable
    signal editRequested()
    readonly property var selectedLaser: selectedObject && selectedObject.laser ? selectedObject.laser : null
    readonly property bool jobActive: ["downloading", "downloaded", "loaded", "running"].includes(controller.device.jobPhase)
    readonly property bool hasDeviceJob: !["none", "empty", "unknown"].includes(controller.device.jobPhase)
    readonly property real authoritativeJobProgress: controller.device.jobProgress >= 0
        ? controller.device.jobProgress / 100 : controller.device.jobPhase === "finished" ? 1 : 0
    readonly property string jobPhaseLabel: {
        switch (controller.device.jobPhase) {
        case "downloading": return "下载进度"
        case "downloaded": return "正在装载"
        case "loaded": return "文件已就绪"
        case "running": return "加工进度"
        case "finished": return "加工完成"
        case "cancelled": return "加工已停止"
        case "failed": return "加工失败"
        default: return "尚无设备作业"
        }
    }

    function applyProcess() {
        if (!selectedLaser || !editable)
            return
        const interval = selectedLaser.lineIntervalMm !== undefined ? Number(camIntervalField.text) : 0.2
        controller.setSelectedProcess(Number(camPowerField.text), Number(camFeedField.text),
                                      Number(camRepeatField.text), interval)
    }
    spacing: 0

    RowLayout {
        Layout.fillWidth: true
        Layout.preferredHeight: 54
        Layout.leftMargin: 14
        Layout.rightMargin: 14
        Rectangle { width: 34; height: 34; radius: 9; color: Theme.surfaceRaised; StudioIcon { anchors.centerIn: parent; name: "printer"; color: Theme.text; width: 20; height: 20 } }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0
            Text { text: "设备 A"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.DemiBold }
            Text { text: root.controller.device.statusLabel; color: root.controller.device.connectionState === "connected" ? Theme.success : Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10; elide: Text.ElideRight; Layout.fillWidth: true }
        }
        ActionButton { text: root.controller.device.connectionState === "connected" ? "断开" : "连接"; compact: true; onClicked: root.controller.device.connectionState === "connected" ? root.controller.device.disconnectDevice() : root.controller.device.connectDevice() }
    }
    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border }

    StudioScrollView {
        Layout.fillWidth: true
        Layout.fillHeight: true
        contentWidth: availableWidth
        ColumnLayout {
            width: root.width - 26
            x: 13
            spacing: 12
            Item { Layout.preferredHeight: 2 }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: materialColumn.implicitHeight + 22
                radius: 11
                color: Theme.surfaceRaised
                border.color: Theme.border
                ColumnLayout {
                    id: materialColumn
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 11
                    Text { text: "材料"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.DemiBold }
                    Text { text: root.controller.layout.materialRects.length + " 块铭牌 · " + (root.controller.layout.locked ? "位置已确认" : "等待确认位置"); color: root.controller.layout.locked ? Theme.success : Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                    Text { text: "材料型号选择等待 maker-sdk/设备配置契约；当前不使用本地假参数。"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 9; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                    RowLayout {
                        Layout.fillWidth: true
                        ActionButton { text: "添加材料"; compact: true; Layout.fillWidth: true; enabled: root.editable && !root.controller.layout.locked; onClicked: root.controller.layout.addMaterial() }
                        ActionButton { text: root.controller.layout.locked ? "解锁" : "确认位置"; compact: true; Layout.fillWidth: true; enabled: root.editable && (root.controller.layout.locked || root.controller.layout.canLock); onClicked: root.controller.layout.locked ? root.controller.layout.unlockPlacement() : root.controller.layout.confirmPlacement() }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: camParameters.implicitHeight + 22
                radius: 11
                color: Theme.surfaceRaised
                border.color: Theme.border
                ColumnLayout {
                    id: camParameters
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 11
                    spacing: 7
                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "CAM 参数"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.DemiBold }
                        Item { Layout.fillWidth: true }
                        StatusPill { text: root.editable ? "可编辑" : "只读"; tone: root.editable ? Theme.success : Theme.warning }
                    }
                    Text { text: root.selectedLaser ? ((root.selectedObject && root.selectedObject.name ? root.selectedObject.name : "选中对象") + " · " + (root.selectedLaser.mode || "未指定模式")) : "请在“编辑”中选择可加工对象"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                    GridLayout {
                        columns: 2
                        Layout.fillWidth: true
                        columnSpacing: 7
                        rowSpacing: 7
                        StudioField {
                            id: camPowerField
                            objectName: "camPowerField"
                            Layout.fillWidth: true
                            enabled: !!root.selectedLaser && root.editable
                            placeholderText: "功率 %"
                            text: root.selectedLaser ? Number(root.selectedLaser.powerPercent).toFixed(1) : ""
                            validator: DoubleValidator { bottom: 0; top: 100 }
                            onEditingFinished: root.applyProcess()
                        }
                        StudioField {
                            id: camFeedField
                            Layout.fillWidth: true
                            enabled: !!root.selectedLaser && root.editable
                            placeholderText: "速度 mm/min"
                            text: root.selectedLaser ? Number(root.selectedLaser.feedMmMin).toFixed(0) : ""
                            validator: DoubleValidator { bottom: 1; top: 100000 }
                            onEditingFinished: root.applyProcess()
                        }
                        StudioField {
                            id: camRepeatField
                            Layout.fillWidth: true
                            enabled: !!root.selectedLaser && root.editable
                            placeholderText: "次数"
                            text: root.selectedLaser ? Number(root.selectedLaser.repeat).toFixed(0) : ""
                            validator: IntValidator { bottom: 1; top: 100 }
                            onEditingFinished: root.applyProcess()
                        }
                        StudioField {
                            id: camIntervalField
                            Layout.fillWidth: true
                            enabled: !!root.selectedLaser && root.editable && root.selectedLaser.lineIntervalMm !== undefined
                            placeholderText: "线距 mm"
                            text: root.selectedLaser && root.selectedLaser.lineIntervalMm !== undefined ? Number(root.selectedLaser.lineIntervalMm).toFixed(2) : "—"
                            validator: DoubleValidator { bottom: 0.01; top: 10 }
                            onEditingFinished: root.applyProcess()
                        }
                    }
                    Text { text: root.controller.process.statusLabel; color: root.controller.process.stale ? Theme.danger : Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                }
            }

            Rectangle {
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
                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: root.jobPhaseLabel; color: root.controller.device.jobPhase === "failed" ? Theme.danger : Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10 }
                        Item { Layout.fillWidth: true }
                        Text { text: root.controller.device.jobProgress >= 0 ? root.controller.device.jobProgress + "%" : ""; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10 }
                    }
                    ProgressBar {
                        id: jobProgress
                        Layout.fillWidth: true
                        implicitHeight: 6
                        visible: root.hasDeviceJob
                        from: 0
                        to: 1
                        value: root.authoritativeJobProgress
                        indeterminate: root.controller.device.jobProgress < 0
                                       && root.controller.device.jobPhase !== "finished"
                                       && root.controller.device.jobPhase !== "failed"
                                       && root.controller.device.jobPhase !== "cancelled"
                        Accessible.name: "设备权威作业进度"
                        background: Rectangle {
                            implicitHeight: 4
                            radius: 2
                            color: Theme.surfaceHover
                        }
                        contentItem: Item {
                            implicitHeight: 4
                            Rectangle {
                                width: jobProgress.indeterminate
                                       ? Math.max(24, parent.width * 0.28)
                                       : parent.width * jobProgress.visualPosition
                                height: 4
                                radius: 2
                                color: Theme.accent
                                x: jobProgress.indeterminate
                                   ? (parent.width - width) * 0.5 : 0
                            }
                        }
                    }
                }
            }
            Item { Layout.preferredHeight: 12 }
        }
    }

    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border }
    ColumnLayout {
        objectName: "processActions"
        Layout.fillWidth: true
        Layout.margins: 12
        spacing: 8
        ActionButton {
            objectName: "backToEditButton"
            visible: root.controller.process.state === "ready"
            text: "返回编辑"
            iconName: "arrow-left"
            Layout.fillWidth: true
            enabled: !root.jobActive && !root.controller.workflowBusy
            onClicked: { root.controller.beginProcessEdit(); root.editRequested() }
        }
        ActionButton {
            objectName: "generatePreviewButton"
            text: root.controller.process.state === "generating" ? "正在生成…"
                : root.controller.process.state === "ready" && !root.controller.process.stale ? "重新生成加工预览" : "加工预览"
            accent: true
            implicitHeight: 41
            Layout.fillWidth: true
            enabled: root.controller.project.revision > 0 && !root.controller.workflowBusy
                     && !root.controller.project.busy
                     && root.controller.layout.locked
                     && root.controller.process.state !== "generating"
                     && !root.jobActive
            onClicked: root.controller.generateCam()
        }
        ActionButton {
            text: "开始加工"
            Layout.fillWidth: true
            enabled: root.controller.process.canStart
                     && root.controller.device.connectionState === "connected"
                     && (root.controller.process.physicalMachine || root.controller.device.simulated)
                     && root.controller.assets.configured
                     && !root.controller.workflowBusy
            hoverTip: enabled ? "下发当前真实 CAM 产物" : "需要有效 CAM、已连接设备和对象存储"
            onClicked: root.controller.startJob()
        }
    }
}
