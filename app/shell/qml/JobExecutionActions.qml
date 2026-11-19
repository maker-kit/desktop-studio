pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Cavo.Studio

ColumnLayout {
    id: root
    required property AppController controller
    property bool canPrepare: false
    property string prepareHint: "需要通过排版检查、已连接模拟设备和对象存储"
    signal restartPreparationRequested()
    spacing: 8
        ActionButton {
            objectName: "prepareJobButton"
            text: "准备加工"
            Layout.fillWidth: true
            enabled: root.canPrepare && !root.controller.project.busy
                     && root.controller.process.state !== "generating"
                     && root.controller.device.connectionState === "connected"
                     && (root.controller.process.physicalMachine || root.controller.device.simulated)
                     && root.controller.assets.configured
                     && !root.controller.workflowBusy
            hoverTip: enabled ? "自动生成、上传、下载、装载并回零，启动前确认" : root.prepareHint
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
