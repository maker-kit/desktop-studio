pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Cavo.Studio

ApplicationWindow {
    id: window
    AppController { id: app }
    width: 1440
    height: 900
    minimumWidth: 1080
    minimumHeight: 680
    visible: true
    title: "Cavo Studio"
    color: Theme.background

    Dialog {
        id: textDialog
        anchors.centerIn: parent
        title: "添加文字"
        modal: true
        standardButtons: Dialog.Ok | Dialog.Cancel
        onOpened: {
            textInput.forceActiveFocus()
            textInput.selectAll()
        }
        onAccepted: {
            app.addText(textInput.text)
            textInput.clear()
        }
        TextField {
            id: textInput
            width: 320
            placeholderText: "输入铭牌文字"
            color: Theme.text
            maximumLength: 128
        }
    }

    FileDialog {
        id: imageDialog
        title: "导入图片"
        fileMode: FileDialog.OpenFile
        nameFilters: ["图片文件 (*.png *.jpg *.jpeg *.webp)"]
        onAccepted: app.importImage(selectedFile)
    }

    Component.onCompleted: Theme.dark = app.darkMode
    Connections {
        target: app
        function onDarkModeChanged() { Theme.dark = app.darkMode }
    }

    header: Rectangle {
        implicitHeight: 68
        color: Theme.surface
        border.color: Theme.border

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 22
            anchors.rightMargin: 22
            spacing: 16

            Image {
                source: Qt.resolvedUrl("../assets/cavo-mark.svg")
                sourceSize: Qt.size(34, 34)
                Layout.preferredWidth: 34
                Layout.preferredHeight: 34
            }
            Text {
                text: "Cavo"
                color: Theme.text
                font.family: Theme.fontFamily
                font.pixelSize: 22
                font.weight: Font.Bold
            }
            Rectangle { Layout.preferredWidth: 1; Layout.preferredHeight: 26; color: Theme.border }
            ColumnLayout {
                spacing: 0
                Text {
                    text: app.project.title
                    color: Theme.text
                    font.family: Theme.fontFamily
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                }
                Text {
                    text: app.project.sdkAvailable
                          ? "Revision " + app.project.revision
                          : app.project.providerName
                    color: Theme.textMuted
                    font.family: Theme.fontFamily
                    font.pixelSize: 11
                }
            }
            Item { Layout.fillWidth: true }
            StatusPill {
                text: app.device.connectionState === "connected" ? "设备已连接" : "设备未连接"
                tone: app.device.connectionState === "connected" ? Theme.success : Theme.textMuted
            }
            ActionButton {
                text: "保存"
                compact: true
                enabled: app.project.dirty
                onClicked: app.project.saveProject()
            }
            ActionButton {
                text: app.darkMode ? "浅色" : "深色"
                compact: true
                Accessible.name: text + "主题"
                ToolTip.visible: hovered
                ToolTip.text: "切换明暗主题"
                onClicked: app.darkMode = !app.darkMode
            }
            ActionButton {
                text: "发布作品"
                compact: true
                enabled: app.project.revision > 0
                         && app.community.configured
                         && app.community.authenticated
                         && app.assets.configured
                         && !app.workflowBusy
                Accessible.name: "发布作品"
                ToolTip.visible: hovered
                ToolTip.text: enabled ? "保存、校验、上传工程与真实画布缩略图并回读确认"
                                      : "需要工程、社区账号与 IoT 对象存储配置"
                onClicked: {
                    const path = app.preparePublishThumbnail()
                    if (!path)
                        return
                    canvas.grabToImage(function(result) {
                        if (result.saveToFile(path))
                            app.publishCurrentProject(path)
                        else
                            app.publishThumbnailFailed()
                    }, Qt.size(960, 540))
                }
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.preferredWidth: 228
            Layout.fillHeight: true
            color: Theme.surface
            border.color: Theme.border

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 12

                Text {
                    text: "开始创作"
                    color: Theme.text
                    font.family: Theme.fontFamily
                    font.pixelSize: 17
                    font.weight: Font.Bold
                }
                Text {
                    text: "从云端灵感或本地工程出发"
                    color: Theme.textMuted
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }
                ActionButton {
                    text: "新建本地工程"
                    Layout.fillWidth: true
                    accent: true
                    enabled: app.project.sdkAvailable
                    onClicked: app.createProject()
                }
                ActionButton {
                    text: "Cavo 云社区"
                    Layout.fillWidth: true
                    onClicked: app.community.listWorks()
                }
                Text {
                    text: app.community.statusLabel
                    color: app.community.state === "error" ? Theme.accent : Theme.textMuted
                    font.family: Theme.fontFamily
                    font.pixelSize: 11
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }
                Repeater {
                    model: app.community.works
                    delegate: Rectangle {
                        id: workCard
                        required property var modelData
                        Layout.fillWidth: true
                        implicitHeight: 62
                        radius: 12
                        color: Theme.surfaceRaised
                        border.color: Theme.border
                        TapHandler {
                            onTapped: app.community.getWork(workCard.modelData.work_id || "")
                        }
                        Column {
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 2
                            Text {
                                text: workCard.modelData.title || "未命名作品"
                                color: Theme.text
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                            }
                            Text {
                                text: "来自 Cavo 云 · " + (workCard.modelData.publisher_user_id || "未知作者")
                                color: Theme.textMuted
                                font.family: Theme.fontFamily
                                font.pixelSize: 10
                                elide: Text.ElideRight
                                width: parent.width
                            }
                        }
                    }
                }
                Text {
                    visible: !!app.community.workDetail.work_id
                    text: visible
                          ? "已选：" + (app.community.workDetail.title || "未命名作品")
                            + "\n" + (app.community.workDetail.description || "暂无描述")
                          : ""
                    color: Theme.textMuted
                    font.family: Theme.fontFamily
                    font.pixelSize: 11
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }
                ActionButton {
                    text: "打开所选社区工程"
                    Layout.fillWidth: true
                    enabled: !!app.community.workDetail.work_id
                             && app.assets.configured
                             && !app.workflowBusy
                    onClicked: app.openSelectedCommunityWork()
                }
                Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border }
                Text {
                    text: "素材"
                    color: Theme.text
                    font.family: Theme.fontFamily
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                }
                ActionButton { text: "添加铭牌边框"; Layout.fillWidth: true; enabled: app.project.revision > 0; onClicked: app.addRectangle() }
                ActionButton { text: "添加文字"; Layout.fillWidth: true; enabled: app.project.revision > 0; onClicked: textDialog.open() }
                ActionButton { text: "导入图片"; Layout.fillWidth: true; enabled: app.project.revision > 0; onClicked: imageDialog.open() }
                ActionButton {
                    text: "标记一块铭牌"
                    Layout.fillWidth: true
                    onClicked: app.layout.addMaterial()
                }
                Item { Layout.fillHeight: true }
                Text {
                    text: "工程能力\n" + app.project.statusMessage
                    color: Theme.textMuted
                    font.family: Theme.fontFamily
                    font.pixelSize: 11
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            Rectangle {
                anchors.fill: parent
                anchors.margins: 18
                radius: 22
                color: Theme.canvas
                border.color: Theme.border
                clip: true

                BatchCanvas {
                    id: canvas
                    anchors.fill: parent
                    anchors.margins: 12
                    materialRects: app.layout.materialRects
                    layoutLocked: app.layout.locked
                    canvasColor: Theme.canvas
                    previewSegments: app.process.previewSegments
                    previewRasterRows: app.process.previewRasterRows
                    sceneObjects: app.project.sceneObjects
                    selectedObjectId: app.selectedObjectId
                    z: 2
                    Accessible.name: "毫米工作区画布"
                    onMaterialMoveCommitted: function(index, dxMm, dyMm) {
                        app.layout.moveMaterial(index, dxMm, dyMm)
                    }
                    onObjectSelected: function(objectId) {
                        app.selectSceneObject(objectId)
                    }
                    onObjectMoveCommitted: function(objectId, dxMm, dyMm) {
                        app.moveSceneObject(objectId, dxMm, dyMm)
                    }
                }

                Image {
                    x: canvas.x + canvas.workspaceOriginX
                    y: canvas.y + canvas.workspaceOriginY
                    width: 400 * canvas.workspaceScale
                    height: 280 * canvas.workspaceScale
                    z: 0
                    visible: app.layout.photoAvailable && source !== ""
                    source: app.layout.photoSource
                    fillMode: Image.Stretch
                    opacity: 0.42
                    cache: false
                    asynchronous: true
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.margins: 20
                    width: photoInfo.implicitWidth + 24
                    height: 34
                    radius: 12
                    color: Qt.rgba(Theme.surface.r, Theme.surface.g, Theme.surface.b, 0.9)
                    border.color: Theme.border
                    z: 3
                    Text {
                        id: photoInfo
                        anchors.centerIn: parent
                        text: app.layout.photoLabel
                        color: app.layout.calibrationValid ? Theme.success : Theme.textMuted
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                    }
                }

                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 20
                    spacing: 8
                    z: 3
                    ActionButton {
                        text: app.selectedObjectId ? "已选对象" : "选择"
                        compact: true
                        accent: !!app.selectedObjectId
                        enabled: app.project.sdkAvailable
                    }
                    ActionButton { text: "文字"; compact: true; enabled: app.project.revision > 0; onClicked: textDialog.open() }
                    ActionButton { text: "图片"; compact: true; enabled: app.project.revision > 0; onClicked: imageDialog.open() }
                    ActionButton { text: "缩小"; compact: true; enabled: !!app.selectedObjectId; onClicked: app.scaleSelectedObject(0.9) }
                    ActionButton { text: "放大"; compact: true; enabled: !!app.selectedObjectId; onClicked: app.scaleSelectedObject(1.1) }
                    ActionButton { text: "左转"; compact: true; enabled: !!app.selectedObjectId; onClicked: app.rotateSelectedObject(-15) }
                    ActionButton { text: "右转"; compact: true; enabled: !!app.selectedObjectId; onClicked: app.rotateSelectedObject(15) }
                    ActionButton { text: "删除"; compact: true; enabled: !!app.selectedObjectId; onClicked: app.deleteSelectedObject() }
                    ActionButton {
                        text: app.layout.locked ? "位置已确认" : "确认材料位置"
                        compact: true
                        accent: true
                        enabled: app.layout.canLock
                        onClicked: app.layout.confirmPlacement()
                    }
                }
            }
        }

        Rectangle {
            Layout.preferredWidth: 320
            Layout.fillHeight: true
            color: Theme.surface
            border.color: Theme.border

            ScrollView {
                anchors.fill: parent
                contentWidth: availableWidth
                ColumnLayout {
                    x: 18
                    width: parent.width - 36
                    spacing: 14

                    Item { Layout.preferredHeight: 4 }

                    Text {
                        text: "从材料到成品"
                        color: Theme.text
                        font.family: Theme.fontFamily
                        font.pixelSize: 18
                        font.weight: Font.Bold
                    }
                    Text {
                        text: "真实状态逐步点亮，不推演设备成功。"
                        color: Theme.textMuted
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 132
                        radius: 14
                        color: Theme.surfaceRaised
                        border.color: Theme.border
                        Column {
                            anchors.fill: parent
                            anchors.margins: 14
                            spacing: 7
                            Text { text: "01 设备照片与标定"; color: Theme.text; font.family: Theme.fontFamily; font.weight: Font.DemiBold }
                            Text { text: app.device.statusLabel; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; width: parent.width; wrapMode: Text.WordWrap }
                            Row {
                                spacing: 8
                                ActionButton { text: "连接设备"; compact: true; onClicked: app.device.connectDevice() }
                                ActionButton {
                                    text: "拍照定位"
                                    compact: true
                                    enabled: app.device.connectionState === "connected"
                                             && app.device.cameraAvailable
                                             && app.assets.configured
                                             && !app.workflowBusy
                                    onClicked: app.capturePhoto()
                                }
                            }
                        }
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 104
                        radius: 14
                        color: Theme.surfaceRaised
                        border.color: Theme.border
                        Column {
                            anchors.fill: parent
                            anchors.margins: 14
                            spacing: 7
                            Text { text: "02 材料布局"; color: Theme.text; font.family: Theme.fontFamily; font.weight: Font.DemiBold }
                            Text { text: app.layout.locked ? "位置已确认，材料移动后需重新定位" : "标记铭牌并确认实际摆放位置"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; width: parent.width; wrapMode: Text.WordWrap }
                            StatusPill { text: app.layout.locked ? "已锁定" : "未锁定"; tone: app.layout.locked ? Theme.success : Theme.warning }
                        }
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 112
                        radius: 14
                        color: Theme.surfaceRaised
                        border.color: Theme.border
                        Column {
                            anchors.fill: parent
                            anchors.margins: 14
                            spacing: 7
                            Text { text: "03 CAM 预览"; color: Theme.text; font.family: Theme.fontFamily; font.weight: Font.DemiBold }
                            Text { text: app.process.statusLabel; color: app.process.stale ? Theme.accent : Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; width: parent.width; wrapMode: Text.WordWrap }
                            ActionButton { text: "生成加工预览"; compact: true; onClicked: app.generateCam() }
                        }
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 112
                        radius: 14
                        color: Theme.surfaceRaised
                        border.color: Theme.border
                        Column {
                            anchors.fill: parent
                            anchors.margins: 14
                            spacing: 7
                            Text { text: "04 下发与加工"; color: Theme.text; font.family: Theme.fontFamily; font.weight: Font.DemiBold }
                            Text { text: app.process.state === "ready" && !app.process.physicalMachine
                                         ? (app.device.simulated
                                            ? "当前 G-code 仅可下发明确标记的模拟设备"
                                            : "当前 CAM 是虚拟 profile；等待 simulated=true 设备")
                                         : app.device.jobPhase === "none" ? "尚无真实设备作业" : app.device.jobPhase;
                                   color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; width: parent.width; wrapMode: Text.WordWrap }
                            ActionButton {
                                text: "开始加工"
                                accent: true
                                compact: true
                                enabled: app.process.canStart
                                         && app.device.connectionState === "connected"
                                         && (app.process.physicalMachine || app.device.simulated)
                                         && app.assets.configured
                                         && !app.workflowBusy
                                onClicked: app.startJob()
                            }
                        }
                    }

                    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border }
                    Text {
                        text: app.workflowStatus
                        color: app.workflowBusy ? Theme.warning : Theme.textMuted
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                    Text {
                        text: "和 Cavo 一起做"
                        color: Theme.text
                        font.family: Theme.fontFamily
                        font.pixelSize: 16
                        font.weight: Font.Bold
                    }
                    Text {
                        text: app.agent.statusLabel
                        color: Theme.textMuted
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                    Text {
                        text: "AI 工作区：" + app.project.workspaceState
                        color: Theme.textMuted
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        Layout.fillWidth: true
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        ActionButton {
                            text: "签出"
                            compact: true
                            enabled: app.project.revision > 0
                            onClicked: app.project.checkoutWorkspace()
                        }
                        ActionButton {
                            text: "检查"
                            compact: true
                            enabled: app.project.revision > 0
                            onClicked: app.project.checkWorkspace()
                        }
                        ActionButton {
                            text: "刷新"
                            compact: true
                            enabled: app.project.workspaceState === "changed"
                            onClicked: app.project.refreshWorkspace()
                        }
                        Item { Layout.fillWidth: true }
                    }
                    TextArea {
                        id: prompt
                        Layout.fillWidth: true
                        implicitHeight: 84
                        placeholderText: "例如：把三块铭牌分别排成姓名、编号和二维码"
                        wrapMode: TextEdit.Wrap
                        color: Theme.text
                        placeholderTextColor: Theme.textMuted
                        font.family: Theme.fontFamily
                        background: Rectangle { radius: 12; color: Theme.background; border.color: Theme.border }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        ActionButton { text: "添加图片"; compact: true; enabled: false }
                        Item { Layout.fillWidth: true }
                        ActionButton { text: "发送"; accent: true; compact: true; onClicked: app.agent.submit(prompt.text) }
                    }
                }
            }
        }
    }

    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 24
        visible: app.toast.length > 0
        width: Math.min(560, toastText.implicitWidth + 48)
        height: 46
        radius: 14
        color: Theme.text
        z: 100
        Text {
            id: toastText
            anchors.centerIn: parent
            text: app.toast
            color: Theme.background
            font.family: Theme.fontFamily
            font.pixelSize: 13
            elide: Text.ElideRight
            width: parent.width - 32
        }
        TapHandler { onTapped: app.dismissToast() }
    }
}
