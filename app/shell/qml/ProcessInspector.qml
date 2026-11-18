pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Cavo.Studio

ColumnLayout {
    id: root

    objectName: "processInspector"
    required property AppController controller
    property bool surfaceMode: false
    required property var selectedObject
    required property bool editable
    signal editRequested()
    signal restartPreparationRequested()
    property bool borderSelected: false
    property var pendingMethod: null
    readonly property var selectedBorder: selectedObject && selectedObject.border ? selectedObject.border : null
    readonly property bool borderCanCut: !!selectedBorder && ["dash", "corners"].indexOf(selectedBorder.style.kind) < 0
    readonly property var objectLaser: selectedObject && selectedObject.laser ? selectedObject.laser : null
    readonly property var selectedLaser: borderSelected && selectedBorder ? selectedBorder.laser : objectLaser
    readonly property var parameterLaser: selectedLaser || (borderSelected ? objectLaser : null)
    readonly property bool contentMethodsSupported: !!selectedObject && selectedObject.kind !== "image"
    readonly property bool parametersEditable: editable && !!selectedLaser
    onSelectedObjectChanged: { if (!selectedBorder) borderSelected = false }
    readonly property bool jobActive: ["downloading", "downloaded", "loaded", "running"].includes(controller.device.jobPhase)
    readonly property bool methodEditable: controller.project.revision > 0 && !jobActive
        && !controller.workflowBusy && !["ready", "generating"].includes(controller.process.state)
    readonly property bool hasDeviceJob: !["none", "empty", "unknown"].includes(controller.device.jobPhase)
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

    function setBorderProcess(mode) {
        if (!editable || !selectedBorder || !parameterLaser) return
        if (!camPowerField.acceptableInput || !camFeedField.acceptableInput || !camRepeatField.acceptableInput) return
        controller.setSelectedBorder({style: selectedBorder.style, paddingMm: selectedBorder.paddingMm,
            output: true, laser: {mode: mode, powerPercent: Number(camPowerField.text),
                feedMmMin: Number(camFeedField.text), repeat: Number(camRepeatField.text),
                airAssist: parameterLaser.airAssist || false}})
    }
    function chooseMethod(mode) {
        if (!methodEditable || !selectedObject) return
        if (!camPowerField.acceptableInput || !camFeedField.acceptableInput || !camRepeatField.acceptableInput) return
        if (!controller.project.busy && !borderSelected) applyProcess()
        // A field can commit on focus loss before this click. Apply the method to its refreshed snapshot.
        if (controller.project.busy) {
            pendingMethod = {id: selectedObject.id, root: controller.project.projectRoot,
                generation: controller.activationGeneration, border: borderSelected, mode: mode}
            return
        }
        if (borderSelected) setBorderProcess(mode === "engraveFill" ? "engraveLine" : mode)
        else controller.setSelectedProcessMode(mode)
    }
    function flushPendingMethod() {
        const request = pendingMethod
        if (!request || controller.project.busy) return
        pendingMethod = null
        if (selectedObject && selectedObject.id === request.id
            && controller.activationGeneration === request.generation
            && controller.project.projectRoot === request.root && borderSelected === request.border)
            chooseMethod(request.mode)
    }
    Connections {
        target: root.controller.project
        function onBusyChanged() { if (!root.controller.project.busy) Qt.callLater(root.flushPendingMethod) }
        function onCommandFailed(code, message) { root.pendingMethod = null }
    }
    function applyProcess() {
        if (!selectedLaser || !editable || !camPowerField.acceptableInput
            || !camFeedField.acceptableInput || !camRepeatField.acceptableInput
            || (selectedLaser.lineIntervalMm != null && !camIntervalField.acceptableInput)) return
        const sameInterval = selectedLaser.lineIntervalMm == null
            || Number(camIntervalField.text) === Number(selectedLaser.lineIntervalMm)
        if (Number(camPowerField.text) === Number(selectedLaser.powerPercent)
            && Number(camFeedField.text) === Number(selectedLaser.feedMmMin)
            && Number(camRepeatField.text) === Number(selectedLaser.repeat) && sameInterval) return
        if (borderSelected) { setBorderProcess(selectedLaser.mode); return }
        const interval = selectedLaser.lineIntervalMm != null ? Number(camIntervalField.text) : 0.2
        controller.setSelectedProcess(Number(camPowerField.text), Number(camFeedField.text),
                                      Number(camRepeatField.text), interval)
    }
    spacing: 0

    RowLayout {
        visible: !root.surfaceMode
        Layout.fillWidth: true
        Layout.preferredHeight: 54
        Layout.leftMargin: 14
        Layout.rightMargin: 14
        Rectangle { width: 34; height: 34; radius: 9; color: Theme.surfaceRaised; StudioIcon { anchors.centerIn: parent; name: "printer"; color: Theme.text; width: 20; height: 20 } }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0
            Text { text: "设备 " + root.controller.device.deviceId; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.DemiBold }
            Text { text: root.controller.device.statusLabel; color: root.controller.device.connectionState === "connected" ? Theme.success : Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10; elide: Text.ElideRight; Layout.fillWidth: true }
        }
        ActionButton { text: root.controller.device.connectionState === "connected" ? "断开" : root.controller.device.connectionState === "recovering" ? "重新同步" : "连接"; compact: true; onClicked: root.controller.device.connectionState === "connected" ? root.controller.device.disconnectDevice() : root.controller.device.connectDevice() }
    }
    Text {
        visible: !root.surfaceMode && root.controller.device.connectionErrorCode.length > 0
        Layout.fillWidth: true
        Layout.leftMargin: 14; Layout.rightMargin: 14; Layout.bottomMargin: 8
        text: root.controller.device.statusLabel + "\n日志：" + root.controller.device.diagnosticLogPath
        color: Theme.danger; font.family: Theme.fontFamily; font.pixelSize: 10
        wrapMode: Text.WrapAnywhere
    }
    Text {
        visible: !root.surfaceMode && (!root.controller.assets.configured || root.controller.assets.state === "error")
        Layout.fillWidth: true
        Layout.leftMargin: 14; Layout.rightMargin: 14; Layout.bottomMargin: 8
        text: "对象存储：" + root.controller.assets.statusLabel
        color: Theme.danger; font.family: Theme.fontFamily; font.pixelSize: 10
        wrapMode: Text.WordWrap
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
                visible: !root.surfaceMode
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

            Text { visible: root.surfaceMode; Layout.fillWidth: true; text: root.controller.scene3d.surfaceLabel + (root.controller.scene3d.surfacePlanSupported ? "雕刻 · 表面局部毫米坐标。预览仅软件模拟，尚未开放设备加工。" : "雕刻 · 当前可编辑参数，尚不能生成加工任务。"); color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }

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
                        Text { text: "加工方式"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.DemiBold }
                        Item { Layout.fillWidth: true }
                    }
                    RowLayout {
                        visible: !!root.selectedBorder
                        Layout.fillWidth: true
                        ActionButton { objectName: "processObjectTarget"; text: "内容"; compact: true; Layout.fillWidth: true; selected: !root.borderSelected; onClicked: root.borderSelected = false }
                        ActionButton { objectName: "processBorderTarget"; text: "边框"; compact: true; Layout.fillWidth: true; selected: root.borderSelected; onClicked: root.borderSelected = true }
                    }
                    Text { text: root.selectedObject ? root.selectedObject.name || "选中对象" : "请在画布上选择对象"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                    RowLayout {
                        Layout.fillWidth: true
                        ActionButton { objectName: "processEngrave"; text: "雕刻"; iconName: "scan-line"; compact: true; Layout.fillWidth: true; enabled: root.methodEditable && !!root.parameterLaser && (root.borderSelected || root.contentMethodsSupported); selected: !!root.selectedLaser && (root.surfaceMode ? root.selectedLaser.mode !== "engraveLine" && root.selectedLaser.mode !== "cut" : root.selectedLaser.mode !== "cut"); onClicked: root.chooseMethod("engraveFill") }
                        ActionButton { objectName: "processOutline"; text: "走轮廓"; iconName: "route"; compact: true; Layout.fillWidth: true; enabled: root.methodEditable && !!root.parameterLaser && (root.borderSelected ? root.surfaceMode || root.borderCanCut : root.contentMethodsSupported); selected: !!root.selectedLaser && root.selectedLaser.mode === (root.surfaceMode ? "engraveLine" : "cut"); onClicked: root.chooseMethod(root.surfaceMode ? "engraveLine" : "cut") }
                    }
                    GridLayout {
                        columns: 2
                        Layout.fillWidth: true
                        columnSpacing: 7
                        rowSpacing: 7
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            Text { text: "功率 · %"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10 }
                            StudioField {
                                contextController: root.controller
                                id: camPowerField
                                objectName: "camPowerField"
                                Layout.fillWidth: true
                                enabled: root.parametersEditable
                                placeholderText: "功率 %"
                                text: root.parameterLaser ? String(root.parameterLaser.powerPercent) : ""
                                validator: DoubleValidator { bottom: 0; top: 100 }
                                onEditingFinished: if (editContextCurrent) root.applyProcess()
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            Text { text: "速度 · mm/min"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10 }
                            StudioField {
                                contextController: root.controller
                                id: camFeedField
                                Layout.fillWidth: true
                                enabled: root.parametersEditable
                                placeholderText: "速度 mm/min"
                                text: root.parameterLaser ? String(root.parameterLaser.feedMmMin) : ""
                                validator: DoubleValidator { bottom: 1; top: 100000 }
                                onEditingFinished: if (editContextCurrent) root.applyProcess()
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            Text { text: "次数"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10 }
                            StudioField {
                                contextController: root.controller
                                id: camRepeatField
                                Layout.fillWidth: true
                                enabled: root.parametersEditable
                                placeholderText: "次数"
                                text: root.parameterLaser ? String(root.parameterLaser.repeat) : ""
                                validator: IntValidator { bottom: 1; top: 100 }
                                onEditingFinished: if (editContextCurrent) root.applyProcess()
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            Text { text: "线间距 · mm"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10 }
                            StudioField {
                                contextController: root.controller
                                id: camIntervalField
                                Layout.fillWidth: true
                                enabled: root.parametersEditable && root.selectedLaser.lineIntervalMm != null
                                placeholderText: "线距 mm"
                                text: root.parameterLaser && root.parameterLaser.lineIntervalMm != null ? String(root.parameterLaser.lineIntervalMm) : "—"
                                validator: DoubleValidator { bottom: 0.01; top: 10 }
                                onEditingFinished: if (editContextCurrent) root.applyProcess()
                            }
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
                     && (root.surfaceMode ? root.controller.scene3d.surfacePlanSupported && root.controller.scene3d.surfaceObjects.length > 0 : root.controller.layout.locked)
                     && root.controller.process.state !== "generating"
                     && !root.jobActive
            onClicked: root.controller.generateCam()
        }
        ActionButton {
            objectName: "prepareJobButton"
            text: "准备加工"
            Layout.fillWidth: true
            enabled: !root.surfaceMode && root.controller.layout.locked && !root.controller.project.busy
                     && root.controller.process.state !== "generating"
                     && root.controller.device.connectionState === "connected"
                     && (root.controller.process.physicalMachine || root.controller.device.simulated)
                     && root.controller.assets.configured
                     && !root.controller.workflowBusy
            hoverTip: enabled ? "自动生成、上传、下载、装载并回零，启动前确认" : "需要确认材料摆放、已连接设备和对象存储"
            onClicked: root.controller.prepareJob()
        }
        ActionButton {
            objectName: "restartPreparationButton"
            visible: root.controller.device.dispatchStage === "terminal_unknown"
            text: "放弃旧准备并重新准备"
            Layout.fillWidth: true
            enabled: root.controller.canRestartJobPreparation
            onClicked: root.restartPreparationRequested()
        }
        ActionButton {
            visible: root.controller.device.dispatchStage === "ready_to_start"
            text: "启动加工"; Layout.fillWidth: true
            enabled: !!root.controller.jobStartConfirmation.jobId
            onClicked: root.controller.requestJobStartConfirmation()
        }
        ActionButton {
            visible: root.controller.workflowBusy && root.controller.jobPreparationSteps.length > 0
            text: root.controller.device.dispatchStage === "running" ? "停止加工" : "取消准备"
            Layout.fillWidth: true
            enabled: !["terminal_unknown", "awaiting_cancelled"].includes(root.controller.device.dispatchStage)
            onClicked: root.controller.cancelJobPreparation()
        }
    }
}
