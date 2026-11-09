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

    property string page: "home"
    property string secondaryPanel: ""
    property string floatingMenu: ""
    property string pendingFloatingMenu: ""
    property real floatingMenuY: 0
    property string pendingHomePrompt: ""
    property bool awaitingProjectOpen: false
    property bool referencePhotoVisible: true
    property bool settingsOpen: false
    property bool projectTabOpen: false
    property string pendingConfirmation: ""
    property int homeSuggestionIndex: 0
    property int homeSuggestionChars: 0
    property bool homeSuggestionHolding: false
    readonly property var homeSuggestions: [
        "做一块 80 × 32 mm 的工作室铭牌，带山形图案",
        "设计一套桌椅装配方案",
        "做一个玻璃内雕作品"
    ]
    readonly property string currentHomeSuggestion: homeSuggestions[homeSuggestionIndex]
    readonly property string animatedHomeSuggestion: currentHomeSuggestion.slice(0, homeSuggestionChars)

    readonly property var selectedObject: {
        const objects = app.project.sceneObjects
        for (let i = 0; i < objects.length; ++i) {
            if (objects[i].id === app.selectedObjectId)
                return objects[i]
        }
        return null
    }
    readonly property var selectedTransform: selectedObject && selectedObject.transform
                                                 ? selectedObject.transform : []
    readonly property real selectedRotation: selectedTransform.length === 6
                                                 ? Math.atan2(selectedTransform[1], selectedTransform[0]) * 180 / Math.PI : 0
    readonly property real selectedScale: selectedTransform.length === 6
                                              ? Math.sqrt(selectedTransform[0] * selectedTransform[0]
                                                          + selectedTransform[1] * selectedTransform[1]) : 1
    readonly property var selectedLaser: selectedObject && selectedObject.laser
                                            ? selectedObject.laser : null
    readonly property bool camEditable: app.project.revision > 0
                                         && app.process.state !== "ready"
                                         && app.process.state !== "generating"
                                         && app.device.jobPhase !== "downloading"
                                         && app.device.jobPhase !== "downloaded"
                                         && app.device.jobPhase !== "loaded"
                                         && app.device.jobPhase !== "running"
    readonly property string jobPhaseLabel: {
        switch (app.device.jobPhase) {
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
    readonly property bool hasDeviceJob: app.device.jobPhase !== "none"
                                          && app.device.jobPhase !== "empty"
                                          && app.device.jobPhase !== "unknown"
    readonly property real authoritativeJobProgress: app.device.jobProgress >= 0
                                                       ? app.device.jobProgress / 100
                                                       : app.device.jobPhase === "finished" ? 1 : 0
    readonly property string selectedDimensions: {
        if (!selectedObject)
            return "未选择对象"
        if (selectedObject.widthMm === undefined || selectedObject.heightMm === undefined)
            return "尺寸由几何轮廓决定"
        const transform = selectedTransform
        const scale = transform.length === 6
                      ? Math.sqrt(transform[0] * transform[0] + transform[1] * transform[1]) : 1
        return (selectedObject.widthMm * scale).toFixed(1) + " × "
                + (selectedObject.heightMm * scale).toFixed(1) + " mm"
    }

    function beginNewProject(promptText) {
        pendingHomePrompt = promptText ? promptText.trim() : ""
        awaitingProjectOpen = true
        projectTabOpen = true
        app.createProject()
    }

    function acceptOrSubmitHomePrompt() {
        const text = homePrompt.text.trim()
        if (!text) {
            homePrompt.text = currentHomeSuggestion
            homePrompt.forceActiveFocus()
            homePrompt.cursorPosition = homePrompt.length
            return
        }
        beginNewProject(text)
    }

    function shortcutLabel(key, withAlt) {
        if (Qt.platform.os === "osx")
            return (withAlt ? "⌥⌘" : "⌘") + key
        return "Ctrl+" + (withAlt ? "Alt+" : "") + key
    }

    function enterWorkspace() {
        if (app.project.revision > 0) {
            projectTabOpen = true
            page = "workspace"
            return
        }
        beginNewProject("")
    }

    function applySelectedTransformFromFields() {
        if (!app.selectedObjectId)
            return
        app.setSelectedTransform(Number(objectXField.text), Number(objectYField.text),
                                 Number(objectScaleField.text), Number(objectRotationField.text))
    }

    function applySelectedProcessFromFields() {
        if (!selectedLaser || !camEditable)
            return
        const interval = selectedLaser.lineIntervalMm !== undefined
                         ? Number(camIntervalField.text) : 0.2
        app.setSelectedProcess(Number(camPowerField.text), Number(camFeedField.text),
                               Number(camRepeatField.text), interval)
    }

    function submitAgent(textArea) {
        const text = textArea.text.trim()
        if (!text)
            return
        app.agent.submit(text)
        textArea.clear()
    }

    function scheduleFloatingMenu(name, itemY) {
        pendingFloatingMenu = name
        floatingMenuY = itemY
        floatingCloseTimer.stop()
        floatingOpenTimer.restart()
    }

    function closeFloatingMenuSoon() {
        floatingOpenTimer.stop()
        floatingCloseTimer.restart()
    }

    function openFloatingMenu(name, itemY) {
        floatingOpenTimer.stop()
        floatingCloseTimer.stop()
        floatingMenuY = itemY
        floatingMenu = name
    }

    function closeFloatingMenu() {
        floatingOpenTimer.stop()
        floatingCloseTimer.stop()
        floatingMenu = ""
    }

    function showPublishDialog() {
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

    Timer {
        id: floatingOpenTimer
        interval: 120
        onTriggered: openFloatingMenu(pendingFloatingMenu, floatingMenuY)
    }
    Timer {
        id: floatingCloseTimer
        interval: 180
        onTriggered: floatingMenu = ""
    }
    Timer {
        id: homeSuggestionTimer
        interval: homeSuggestionHolding ? 2000 : 70
        running: window.page === "home" && homePrompt.text.length === 0
        repeat: true
        onTriggered: {
            if (homeSuggestionHolding) {
                homeSuggestionIndex = (homeSuggestionIndex + 1) % homeSuggestions.length
                homeSuggestionChars = 0
                homeSuggestionHolding = false
            } else if (homeSuggestionChars < currentHomeSuggestion.length) {
                homeSuggestionChars += 1
            } else {
                homeSuggestionHolding = true
            }
            interval = homeSuggestionHolding ? 2000 : 70
        }
    }

    Shortcut {
        sequence: "Escape"
        onActivated: {
            if (floatingMenu)
                closeFloatingMenu()
            else if (settingsOpen)
                settingsOpen = false
            else if (secondaryPanel)
                secondaryPanel = ""
        }
    }
    Shortcut { sequences: ["Meta+Shift+H", "Ctrl+Shift+H"]; context: Qt.ApplicationShortcut; onActivated: window.page = "home" }
    Shortcut { sequences: [StandardKey.New]; context: Qt.ApplicationShortcut; enabled: app.project.sdkAvailable; onActivated: beginNewProject("") }
    Shortcut { sequences: [StandardKey.Open]; context: Qt.ApplicationShortcut; enabled: app.project.sdkAvailable && !app.workflowBusy; onActivated: projectDialog.open() }
    Shortcut { sequences: [StandardKey.Save]; context: Qt.ApplicationShortcut; enabled: app.project.dirty; onActivated: app.project.saveProject() }
    Shortcut { sequences: [StandardKey.Undo]; context: Qt.ApplicationShortcut; enabled: page === "workspace" && app.project.canUndo; onActivated: app.project.undo() }
    Shortcut { sequences: [StandardKey.Redo]; context: Qt.ApplicationShortcut; enabled: page === "workspace" && app.project.canRedo; onActivated: app.project.redo() }
    Shortcut { sequences: ["Meta+J", "Ctrl+J"]; context: Qt.ApplicationShortcut; enabled: page === "workspace"; onActivated: secondaryPanel = secondaryPanel === "ai" ? "" : "ai" }
    Shortcut { sequences: ["Meta+2", "Ctrl+2"]; context: Qt.ApplicationShortcut; enabled: page === "workspace"; onActivated: openFloatingMenu("shape", shapeRailButton.y + 2) }
    Shortcut { sequences: ["Meta+3", "Ctrl+3"]; context: Qt.ApplicationShortcut; enabled: page === "workspace"; onActivated: openFloatingMenu("image", imageRailButton.y + 2) }
    Shortcut { sequences: ["Meta+4", "Ctrl+4"]; context: Qt.ApplicationShortcut; enabled: page === "workspace"; onActivated: openFloatingMenu("text", textRailButton.y + 2) }
    Shortcut { sequences: ["Meta+Alt+L", "Ctrl+Alt+L"]; context: Qt.ApplicationShortcut; enabled: page === "workspace"; onActivated: secondaryPanel = secondaryPanel === "object" ? "" : "object" }
    Shortcut { sequences: ["Meta+,", "Ctrl+,"]; context: Qt.ApplicationShortcut; onActivated: settingsOpen = !settingsOpen }
    Shortcut { sequences: ["Meta+Alt+R", "Ctrl+Alt+R"]; context: Qt.ApplicationShortcut; enabled: page === "workspace" && app.project.revision > 0; onActivated: app.addRectangle() }
    Shortcut { sequences: ["Meta+Alt+I", "Ctrl+Alt+I"]; context: Qt.ApplicationShortcut; enabled: page === "workspace" && app.project.revision > 0; onActivated: imageDialog.open() }
    Shortcut { sequences: ["Meta+Alt+T", "Ctrl+Alt+T"]; context: Qt.ApplicationShortcut; enabled: page === "workspace" && app.project.revision > 0; onActivated: textDialog.open() }

    Dialog {
        id: textDialog
        anchors.centerIn: parent
        width: 380
        padding: 18
        modal: true
        standardButtons: Dialog.NoButton
        closePolicy: Popup.CloseOnEscape
        background: Rectangle {
            radius: 14
            color: Theme.surface
            border.color: Theme.border
        }
        onOpened: {
            textInput.forceActiveFocus()
            textInput.selectAll()
        }
        contentItem: ColumnLayout {
            spacing: 14
            Text { text: "添加文字"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 15; font.weight: Font.DemiBold }
            StudioField { id: textInput; Layout.fillWidth: true; placeholderText: "输入铭牌文字"; maximumLength: 128 }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                ActionButton { text: "取消"; compact: true; onClicked: textDialog.reject() }
                ActionButton {
                    text: "添加"
                    compact: true
                    accent: true
                    enabled: textInput.text.trim().length > 0
                    onClicked: {
                        app.addText(textInput.text)
                        textInput.clear()
                        textDialog.accept()
                    }
                }
            }
        }
    }

    Dialog {
        id: confirmationDialog
        anchors.centerIn: parent
        width: 390
        padding: 18
        modal: true
        standardButtons: Dialog.NoButton
        closePolicy: Popup.CloseOnEscape
        background: Rectangle {
            radius: 14
            color: Theme.surface
            border.color: Theme.border
        }
        onOpened: confirmationCancel.forceActiveFocus()
        function confirmAction() {
            if (pendingConfirmation === "deleteObject")
                app.deleteSelectedObject()
            else if (pendingConfirmation === "closeProject") {
                projectTabOpen = false
                page = "home"
                secondaryPanel = ""
                closeFloatingMenu()
            }
            pendingConfirmation = ""
            confirmationDialog.accept()
        }
        onRejected: pendingConfirmation = ""
        contentItem: ColumnLayout {
            spacing: 13
            Text {
                text: pendingConfirmation === "deleteObject" ? "删除对象？" : "关闭工程视图？"
                color: Theme.text
                font.family: Theme.fontFamily
                font.pixelSize: 15
                font.weight: Font.DemiBold
            }
            Text {
                text: pendingConfirmation === "deleteObject"
                      ? "对象将从当前 maker-sdk 工程中删除，可通过撤销恢复。"
                      : "仅关闭当前视图，不会删除工程文件；之后可从最近工程重新打开。"
                color: Theme.textMuted
                font.family: Theme.fontFamily
                font.pixelSize: 12
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                ActionButton { id: confirmationCancel; text: "取消"; compact: true; onClicked: confirmationDialog.reject() }
                ActionButton { text: pendingConfirmation === "deleteObject" ? "删除" : "关闭"; compact: true; accent: true; onClicked: confirmationDialog.confirmAction() }
            }
        }
    }

    FileDialog {
        id: imageDialog
        title: "导入图片"
        fileMode: FileDialog.OpenFile
        nameFilters: ["图片文件 (*.png *.jpg *.jpeg *.webp)"]
        onAccepted: app.importImage(selectedFile)
    }

    FileDialog {
        id: projectDialog
        title: "打开 Cavo 工程归档"
        fileMode: FileDialog.OpenFile
        nameFilters: ["Cavo 工程归档 (*.zip)"]
        onAccepted: {
            awaitingProjectOpen = true
            app.openProjectArchive(selectedFile)
        }
    }

    Component.onCompleted: Theme.dark = app.darkMode

    Connections {
        target: app
        function onDarkModeChanged() { Theme.dark = app.darkMode }
    }

    Connections {
        target: app.project
        function onProjectChanged() {
            if (!window.awaitingProjectOpen && !window.pendingHomePrompt)
                return
            window.awaitingProjectOpen = false
            window.projectTabOpen = true
            window.page = "workspace"
            if (window.pendingHomePrompt) {
                const prompt = window.pendingHomePrompt
                window.pendingHomePrompt = ""
                window.secondaryPanel = "ai"
                app.agent.submit(prompt)
            }
        }
    }

    Rectangle {
        id: topBar
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 44
        color: Theme.surface
        border.color: Theme.border
        z: 20

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            spacing: 8

            Button {
                id: logoButton
                text: "cavo"
                implicitWidth: 68
                implicitHeight: 34
                hoverEnabled: true
                onClicked: window.page = "home"
                contentItem: Text {
                    text: logoButton.text
                    color: Theme.text
                    font.family: Theme.fontFamily
                    font.pixelSize: 21
                    font.weight: 750
                    font.letterSpacing: -1.6
                    verticalAlignment: Text.AlignVCenter
                }
                background: Rectangle {
                    radius: 8
                    color: logoButton.hovered ? Theme.surfaceHover : "transparent"
                }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                Accessible.name: "返回首页"
                ToolTip {
                    id: logoToolTip
                    visible: logoButton.hovered
                    delay: 420
                    text: "首页   " + (Qt.platform.os === "osx" ? "⇧⌘H" : "Ctrl+Shift+H")
                    background: Rectangle { color: "#11151B"; radius: 6; border.color: "#28FFFFFF" }
                    contentItem: Text { text: logoToolTip.text; color: "#FFFFFF"; font.family: Theme.fontFamily; font.pixelSize: 11 }
                }
            }

            Rectangle {
                id: projectTab
                visible: app.project.revision > 0 && projectTabOpen
                activeFocusOnTab: visible
                Layout.preferredWidth: Math.min(210, projectTabLabel.implicitWidth + 58)
                Layout.preferredHeight: 44
                color: window.page === "workspace" ? Theme.surfaceRaised
                                                    : projectTabHover.hovered ? Theme.surfaceHover : "transparent"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 6
                    spacing: 7
                    StudioIcon { name: "file-pen-line"; color: Theme.textMuted; width: 14; height: 14 }
                    Text {
                        id: projectTabLabel
                        text: app.project.title
                        color: Theme.text
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        width: Math.min(190, implicitWidth)
                        Layout.fillWidth: true
                    }
                    Rectangle {
                        visible: app.project.dirty
                        Layout.alignment: Qt.AlignVCenter
                        width: 5
                        height: 5
                        radius: 2.5
                        color: Theme.textMuted
                    }
                    Button {
                        id: closeProjectButton
                        implicitWidth: 22
                        implicitHeight: 22
                        visible: projectTabHover.hovered || projectTab.activeFocus || closeProjectButton.activeFocus
                                 || closeProjectButton.hovered
                        hoverEnabled: true
                        onClicked: {
                            pendingConfirmation = "closeProject"
                            confirmationDialog.open()
                        }
                        contentItem: Item {
                            StudioIcon { anchors.centerIn: parent; name: "x"; color: Theme.textMuted; width: 14; height: 14 }
                        }
                        background: Rectangle {
                            radius: 6
                            color: closeProjectButton.hovered ? Theme.surfaceHover : "transparent"
                        }
                        Accessible.name: "关闭工程视图"
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                    }
                }
                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 2
                    color: window.page === "workspace" ? Theme.accent : "transparent"
                }
                TapHandler { acceptedButtons: Qt.LeftButton; onTapped: window.enterWorkspace() }
                HoverHandler { id: projectTabHover; cursorShape: Qt.PointingHandCursor }
                Keys.onReturnPressed: window.enterWorkspace()
                Keys.onSpacePressed: window.enterWorkspace()
                Accessible.role: Accessible.PageTab
                Accessible.name: app.project.title
            }

            Item { Layout.fillWidth: true }

            StatusPill {
                visible: window.page === "workspace"
                text: app.device.connectionState === "connected" ? "设备已连接" : "设备未连接"
                tone: app.device.connectionState === "connected" ? Theme.success : Theme.textMuted
            }

            ActionButton {
                visible: window.page === "workspace"
                text: "保存"
                compact: true
                enabled: app.project.dirty
                onClicked: app.project.saveProject()
            }

            ActionButton {
                visible: window.page === "workspace"
                text: "发布"
                compact: true
                enabled: app.project.revision > 0
                         && app.community.configured
                         && app.community.authenticated
                         && app.assets.configured
                         && !app.workflowBusy
                hoverTip: enabled ? "发布真实工程归档与画布缩略图" : "需要工程、社区账号与对象存储配置"
                onClicked: showPublishDialog()
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        anchors.topMargin: topBar.height
        color: Theme.background

        Item {
            id: homeView
            anchors.fill: parent
            visible: window.page === "home" || window.page === "community"
                     || window.page === "recents"

            Rectangle {
                width: 420
                height: 420
                radius: 210
                x: parent.width - 250
                y: -210
                color: Theme.accentSoft
                opacity: Theme.dark ? 0.18 : 0.7
            }
            Rectangle {
                width: 280
                height: 280
                radius: 140
                x: -150
                y: parent.height - 160
                color: Theme.accentSoft
                opacity: Theme.dark ? 0.12 : 0.42
            }

            Rectangle {
                id: homeRail
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: 64
                color: Theme.surface
                border.color: Theme.border
                z: 4

                RailButton {
                    anchors.top: parent.top
                    anchors.topMargin: 13
                    anchors.horizontalCenter: parent.horizontalCenter
                    iconName: "house"
                    text: window.page === "home" ? "首页" : "返回首页"
                    shortcutText: Qt.platform.os === "osx" ? "⇧⌘H" : "Ctrl+Shift+H"
                    active: window.page === "home"
                    onClicked: window.page = "home"
                }
                RailButton {
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 10
                    anchors.horizontalCenter: parent.horizontalCenter
                    iconName: "settings-2"
                    text: "设置"
                    shortcutText: shortcutLabel(",", false)
                    active: settingsOpen
                    onClicked: settingsOpen = !settingsOpen
                }
            }

            StudioScrollView {
                id: homeScroll
                anchors.fill: parent
                anchors.leftMargin: homeRail.width
                anchors.topMargin: 0
                contentWidth: availableWidth

                ColumnLayout {
                    width: Math.min(936, homeScroll.availableWidth - 84)
                    x: Math.max(42, (homeScroll.availableWidth - width) / 2)
                    y: 34
                    spacing: 18

                    ActionButton {
                        visible: window.page !== "home"
                        text: "返回首页"
                        iconName: "arrow-left"
                        flat: true
                        compact: true
                        Layout.alignment: Qt.AlignLeft
                        onClicked: window.page = "home"
                    }

                    Text {
                        visible: window.page !== "home"
                        text: window.page === "community" ? "社区灵感" : "最近的工程"
                        color: Theme.text
                        font.family: Theme.fontFamily
                        font.pixelSize: 28
                        font.weight: Font.DemiBold
                        font.letterSpacing: -1
                    }
                    Text {
                        visible: window.page !== "home"
                        text: window.page === "community"
                              ? "发现真实云端作品，把喜欢的灵感变成自己的创作。"
                              : "接着当前本地工程继续创作。"
                        color: Theme.textMuted
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                    }

                    RowLayout {
                        visible: window.page === "home"
                        Layout.fillWidth: true
                        spacing: 8
                        Item { Layout.fillWidth: true }
                        ActionButton {
                            text: "新建作品"
                            iconName: "plus"
                            compact: true
                            enabled: app.project.sdkAvailable
                            onClicked: beginNewProject("")
                        }
                        ActionButton {
                            text: "打开工程"
                            iconName: "folder-open"
                            compact: true
                            enabled: app.project.sdkAvailable && !app.workflowBusy
                            onClicked: projectDialog.open()
                        }
                    }

                    Item {
                        objectName: "homeHero"
                        visible: window.page === "home"
                        Layout.fillWidth: true
                        Layout.topMargin: 4
                        Layout.bottomMargin: 10
                        implicitHeight: greetingText.height + 8 + homeQuestion.implicitHeight
                        Text {
                            id: greetingText
                            objectName: "homeGreeting"
                            anchors.top: parent.top
                            anchors.horizontalCenter: parent.horizontalCenter
                            height: 39
                            verticalAlignment: Text.AlignVCenter
                            rotation: -3
                            textFormat: Text.RichText
                            text: '<span style="color:' + Theme.accent + '">hi </span>'
                                  + '<span style="color:' + (Theme.dark ? '#FF9AAA' : '#CC586A') + '">m</span>'
                                  + '<span style="color:' + (Theme.dark ? '#9FC6FF' : '#407EC4') + '">a</span>'
                                  + '<span style="color:' + Theme.accent + '">k</span>'
                                  + '<span style="color:' + (Theme.dark ? '#E7BC79' : '#C17D26') + '">e</span>'
                                  + '<span style="color:' + Theme.success + '">r</span>'
                            font.family: Theme.greetingFontFamily
                            font.pixelSize: 30
                            font.weight: Font.Normal
                            font.letterSpacing: -1
                            lineHeight: 1.3
                            Accessible.name: "hi maker"
                        }
                        Text {
                            id: homeQuestion
                            objectName: "homeQuestion"
                            anchors.top: greetingText.bottom
                            anchors.topMargin: 8
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: "今天想做点儿什么？"
                            color: Theme.text
                            font.family: Theme.fontFamily
                            font.pixelSize: 14
                            font.weight: Font.Normal
                        }
                    }

                    Rectangle {
                        objectName: "homePromptCard"
                        visible: window.page === "home"
                        Layout.preferredWidth: Math.min(720, parent.width)
                        Layout.alignment: Qt.AlignHCenter
                        Layout.bottomMargin: 26
                        implicitHeight: 148
                        radius: 14
                        color: Theme.surface
                        border.color: homePrompt.activeFocus ? Theme.accent : Theme.border

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 16
                            spacing: 10
                            TextArea {
                                id: homePrompt
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                placeholderText: animatedHomeSuggestion
                                wrapMode: TextEdit.Wrap
                                color: Theme.text
                                placeholderTextColor: Theme.textMuted
                                font.family: Theme.fontFamily
                                font.pixelSize: 14
                                topPadding: 0
                                bottomPadding: 0
                                leftPadding: 0
                                rightPadding: 0
                                background: null
                                Keys.onPressed: function(event) {
                                    if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                                            && !(event.modifiers & Qt.ShiftModifier)
                                            && !inputMethodComposing) {
                                        event.accepted = true
                                        acceptOrSubmitHomePrompt()
                                    }
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                Text {
                                    text: app.agent.configured ? "由 mako-core 在工程内执行" : app.agent.statusLabel
                                    color: Theme.textMuted
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 10
                                }
                                Item { Layout.fillWidth: true }
                                ActionButton {
                                    text: "开始创作"
                                    iconName: "arrow-up-right"
                                    iconTrailing: true
                                    accent: true
                                    compact: true
                                    implicitHeight: 34
                                    enabled: app.project.sdkAvailable
                                    onClicked: acceptOrSubmitHomePrompt()
                                }
                            }
                        }
                    }

                    RowLayout {
                        visible: window.page === "home"
                        Layout.fillWidth: true
                        Layout.topMargin: 4
                        Text { text: "继续创作"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 14; font.weight: Font.DemiBold }
                        Item { Layout.fillWidth: true }
                        ActionButton { text: "最近的工程"; iconName: "arrow-right"; iconTrailing: true; flat: true; compact: true; font.pixelSize: 11; onClicked: window.page = "recents" }
                    }

                    GridLayout {
                        visible: window.page === "home"
                        Layout.fillWidth: true
                        columns: 4
                        columnSpacing: 12
                        rowSpacing: 12

                        Rectangle {
                            Layout.preferredWidth: 224
                            Layout.preferredHeight: 122
                            radius: 14
                            color: Theme.surface
                            border.color: Theme.border
                            opacity: app.project.revision > 0 ? 1 : 0.5
                            Column {
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: 7
                                Text { text: "最近工程"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10 }
                                Text { text: app.project.revision > 0 ? app.project.title : "尚无打开的工程"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 15; font.weight: Font.DemiBold; width: parent.width; elide: Text.ElideRight }
                                Text { text: app.project.revision > 0 ? "Revision " + app.project.revision + (app.project.dirty ? " · 已修改" : " · 已保存") : "创建或打开后会出现在这里"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10; width: parent.width; wrapMode: Text.WordWrap }
                            }
                            TapHandler { enabled: app.project.revision > 0; onTapped: window.page = "recents" }
                            HoverHandler { cursorShape: app.project.revision > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor }
                        }

                        Rectangle {
                            visible: false
                            Layout.fillWidth: true
                            Layout.preferredHeight: 122
                            radius: 14
                            color: newProjectHover.hovered ? Theme.surfaceHover : Theme.surface
                            border.color: Theme.border
                            Column {
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: 8
                                StudioIcon { name: "plus"; color: Theme.accent; width: 22; height: 22 }
                                Text { text: "新建工程"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 14; font.weight: Font.DemiBold }
                                Text { text: "创建空白 maker-sdk 工程"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10 }
                            }
                            TapHandler { enabled: app.project.sdkAvailable; onTapped: beginNewProject("") }
                            HoverHandler { id: newProjectHover; cursorShape: app.project.sdkAvailable ? Qt.PointingHandCursor : Qt.ArrowCursor }
                        }

                        Rectangle {
                            visible: false
                            Layout.fillWidth: true
                            Layout.preferredHeight: 122
                            radius: 14
                            color: openProjectHover.hovered ? Theme.surfaceHover : Theme.surface
                            border.color: Theme.border
                            Column {
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: 8
                                StudioIcon { name: "folder-open"; color: Theme.accent; width: 21; height: 21 }
                                Text { text: "打开工程"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 14; font.weight: Font.DemiBold }
                                Text { text: "校验并导入本地 Cavo 归档"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10 }
                            }
                            TapHandler { enabled: app.project.sdkAvailable && !app.workflowBusy; onTapped: projectDialog.open() }
                            HoverHandler { id: openProjectHover; cursorShape: app.project.sdkAvailable && !app.workflowBusy ? Qt.PointingHandCursor : Qt.ArrowCursor }
                        }

                        Rectangle {
                            visible: false
                            Layout.fillWidth: true
                            Layout.preferredHeight: 122
                            radius: 14
                            color: cloudHover.hovered ? Theme.surfaceHover : Theme.surface
                            border.color: Theme.border
                            Column {
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: 8
                                StudioIcon { name: "sparkles"; color: Theme.accent; width: 22; height: 22 }
                                Text { text: "Cavo 云社区"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 14; font.weight: Font.DemiBold }
                                Text { text: app.community.configured ? "加载真实社区作品与模板" : "社区端点尚未配置"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10; width: parent.width; wrapMode: Text.WordWrap }
                            }
                            TapHandler {
                                enabled: app.community.configured
                                onTapped: {
                                    window.page = "community"
                                    app.community.listWorks()
                                }
                            }
                            HoverHandler { id: cloudHover; cursorShape: app.community.configured ? Qt.PointingHandCursor : Qt.ArrowCursor }
                        }
                    }

                    RowLayout {
                        visible: window.page === "home"
                        Layout.fillWidth: true
                        Layout.topMargin: 12
                        Text { text: "社区灵感"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 14; font.weight: Font.DemiBold }
                        Item { Layout.fillWidth: true }
                        Text { text: "来自 Cavo 云"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10 }
                        ActionButton {
                            text: "查看社区"
                            iconName: "arrow-right"
                            iconTrailing: true
                            flat: true
                            compact: true
                            enabled: app.community.configured
                            onClicked: {
                                window.page = "community"
                                app.community.listWorks()
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        visible: window.page === "community"
                        Text {
                            text: "来自 Cavo 云"
                            color: Theme.text
                            font.family: Theme.fontFamily
                            font.pixelSize: 15
                            font.weight: Font.DemiBold
                        }
                        Item { Layout.fillWidth: true }
                        Text {
                            text: app.community.statusLabel
                            color: app.community.state === "error" ? Theme.danger : Theme.textMuted
                            font.family: Theme.fontFamily
                            font.pixelSize: 10
                        }
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: 10
                        visible: (window.page === "community" || window.page === "home")
                                 && app.community.works.length > 0
                        Repeater {
                            model: app.community.works
                            delegate: Rectangle {
                                id: cloudWork
                                required property var modelData
                                width: 180
                                height: 252
                                radius: 12
                                color: cloudWorkHover.hovered ? Theme.surfaceHover : Theme.surface
                                border.color: Theme.border
                                clip: true
                                ColumnLayout {
                                    anchors.fill: parent
                                    spacing: 0
                                    Rectangle {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        color: Theme.canvas
                                        Text { anchors.centerIn: parent; text: "Cavo"; color: Theme.accent; font.family: Theme.fontFamily; font.pixelSize: 24; font.weight: Font.Bold }
                                    }
                                    Item {
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: 65
                                        Column {
                                            anchors.fill: parent
                                            anchors.leftMargin: 14
                                            anchors.rightMargin: 14
                                            anchors.topMargin: 10
                                            spacing: 4
                                            Text { text: cloudWork.modelData.title || "未命名作品"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.DemiBold; width: parent.width; elide: Text.ElideRight }
                                            Text { text: "来自 Cavo 云 · " + (cloudWork.modelData.publisher_user_id || "未知作者"); color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 9; width: parent.width; elide: Text.ElideRight }
                                        }
                                    }
                                }
                                TapHandler { onTapped: app.community.getWork(cloudWork.modelData.work_id || "") }
                                HoverHandler { id: cloudWorkHover; cursorShape: Qt.PointingHandCursor }
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: selectedCommunityColumn.implicitHeight + 24
                        radius: 12
                        color: Theme.surface
                        border.color: Theme.border
                        visible: window.page === "community" && !!app.community.workDetail.work_id
                        ColumnLayout {
                            id: selectedCommunityColumn
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 12
                            Text { text: app.community.workDetail.title || "未命名作品"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 13; font.weight: Font.DemiBold }
                            Text { text: app.community.workDetail.description || "暂无描述"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                            ActionButton {
                                text: "打开为本地工程"
                                compact: true
                                enabled: app.assets.configured && !app.workflowBusy
                                onClicked: {
                                    awaitingProjectOpen = true
                                    app.openSelectedCommunityWork()
                                }
                            }
                        }
                    }

                    Text {
                        visible: window.page === "community" && app.community.works.length === 0
                                 && app.community.state !== "loading"
                        text: app.community.configured
                              ? app.community.statusLabel
                              : "社区不可用：请配置 CAVO_COMMUNITY_MCP_URL。"
                        color: app.community.state === "error" ? Theme.danger : Theme.textMuted
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }

                    Text {
                        visible: window.page === "home" && app.community.works.length === 0
                        text: app.community.configured
                              ? "进入社区后加载真实云端作品；当前不使用本地假模板占位。"
                              : "社区暂不可用：尚未配置社区服务。"
                        color: Theme.textMuted
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }

                    Rectangle {
                        visible: window.page === "recents"
                        Layout.preferredWidth: 360
                        Layout.preferredHeight: 148
                        radius: 14
                        color: recentProjectHover.hovered ? Theme.surfaceHover : Theme.surface
                        border.color: Theme.border
                        opacity: app.project.revision > 0 ? 1 : 0.58
                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 16
                            Text { text: app.project.revision > 0 ? app.project.title : "尚无当前会话工程"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 16; font.weight: Font.DemiBold; Layout.fillWidth: true; elide: Text.ElideRight }
                            Text { text: app.project.revision > 0 ? "Revision " + app.project.revision + (app.project.dirty ? " · 已修改" : " · 已保存") : "当前 maker-sdk 尚未打开工程"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            Item { Layout.fillHeight: true }
                            Text { text: "打开当前工程"; color: Theme.accent; font.family: Theme.fontFamily; font.pixelSize: 11 }
                        }
                        TapHandler { enabled: app.project.revision > 0; onTapped: window.enterWorkspace() }
                        HoverHandler { id: recentProjectHover; cursorShape: app.project.revision > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor }
                    }

                    Item { Layout.preferredHeight: 32 }
                }
            }

        }

        Item {
            id: workspaceView
            anchors.fill: parent
            visible: window.page === "workspace"

            RowLayout {
                anchors.fill: parent
                spacing: 0

                Rectangle {
                    id: rail
                    Layout.preferredWidth: 64
                    Layout.fillHeight: true
                    color: Theme.surface
                    border.color: "transparent"
                    z: 4
                    Rectangle { anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.right: parent.right; width: 1; color: Theme.border }

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.topMargin: 13
                        anchors.bottomMargin: 8
                        spacing: 5
                        RailButton {
                            id: shapeRailButton
                            Layout.alignment: Qt.AlignHCenter
                            iconName: "shapes"
                            text: "图形"
                            showToolTip: false
                            active: floatingMenu === "shape"
                            onHoveredChanged: hovered ? scheduleFloatingMenu("shape", y + 2) : closeFloatingMenuSoon()
                            onClicked: openFloatingMenu("shape", y + 2)
                        }
                        RailButton {
                            id: imageRailButton
                            Layout.alignment: Qt.AlignHCenter
                            iconName: "image"
                            text: "图片"
                            showToolTip: false
                            active: floatingMenu === "image"
                            onHoveredChanged: hovered ? scheduleFloatingMenu("image", y + 2) : closeFloatingMenuSoon()
                            onClicked: openFloatingMenu("image", y + 2)
                        }
                        RailButton {
                            id: textRailButton
                            Layout.alignment: Qt.AlignHCenter
                            iconName: "type"
                            text: "文字"
                            showToolTip: false
                            active: floatingMenu === "text"
                            onHoveredChanged: hovered ? scheduleFloatingMenu("text", y + 2) : closeFloatingMenuSoon()
                            onClicked: openFloatingMenu("text", y + 2)
                        }
                        Rectangle { Layout.alignment: Qt.AlignHCenter; Layout.topMargin: 6; Layout.bottomMargin: 6; width: 26; height: 1; color: Theme.border }
                        RailButton {
                            id: aiRailButton
                            Layout.alignment: Qt.AlignHCenter
                            iconName: "sparkles"
                            text: "AI 助手"
                            shortcutText: shortcutLabel("J", false)
                            active: secondaryPanel === "ai"
                            onClicked: {
                                closeFloatingMenu()
                                secondaryPanel = secondaryPanel === "ai" ? "" : "ai"
                            }
                        }
                        Item { Layout.fillHeight: true }
                        RailButton {
                            Layout.alignment: Qt.AlignHCenter
                            iconName: "layers-2"
                            text: "对象"
                            shortcutText: shortcutLabel("L", true)
                            active: secondaryPanel === "object"
                            onClicked: {
                                closeFloatingMenu()
                                secondaryPanel = secondaryPanel === "object" ? "" : "object"
                            }
                        }
                        RailButton {
                            Layout.alignment: Qt.AlignHCenter
                            iconName: "settings-2"
                            text: "设置"
                            shortcutText: shortcutLabel(",", false)
                            active: settingsOpen
                            onClicked: settingsOpen = !settingsOpen
                        }
                    }
                }

                Rectangle {
                    id: aiPanel
                    visible: secondaryPanel === "ai"
                    Layout.preferredWidth: visible ? 244 : 0
                    Layout.fillHeight: true
                    color: Theme.surface
                    border.color: Theme.border
                    clip: true

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 57
                            Layout.leftMargin: 14
                            Layout.rightMargin: 8
                            Text { text: "AI 助手"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 13; font.weight: Font.DemiBold }
                            Item { Layout.fillWidth: true }
                            Button {
                                id: closeAiPanelButton
                                implicitWidth: 32
                                implicitHeight: 32
                                onClicked: secondaryPanel = ""
                                background: Rectangle { radius: 7; color: closeAiPanelButton.hovered ? Theme.surfaceHover : "transparent" }
                                contentItem: Item { StudioIcon { anchors.centerIn: parent; name: "x"; color: Theme.textMuted; width: 16; height: 16 } }
                                HoverHandler { cursorShape: Qt.PointingHandCursor }
                            }
                        }
                        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border }

                        StudioScrollView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            contentWidth: availableWidth
                            Column {
                                width: aiPanel.width - 28
                                x: 14
                                spacing: 10
                                topPadding: 14
                                bottomPadding: 14

                                Text {
                                    width: parent.width
                                    text: app.agent.statusLabel
                                    color: app.agent.state === "error" ? Theme.danger : Theme.textMuted
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 10
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: app.agent.messages
                                    delegate: Rectangle {
                                        id: messageBubble
                                        required property var modelData
                                        width: parent.width
                                        implicitHeight: messageText.implicitHeight + 20
                                        radius: 10
                                        color: modelData.role === "user" ? Theme.accentSoft : Theme.surfaceRaised
                                        border.color: modelData.role === "user" ? Theme.accent : Theme.border
                                        Text {
                                            id: messageText
                                            anchors.fill: parent
                                            anchors.margins: 10
                                            text: messageBubble.modelData.text || ""
                                            color: Theme.text
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 12
                                            lineHeight: 1.8
                                            wrapMode: Text.WordWrap
                                        }
                                    }
                                }

                                Rectangle {
                                    width: parent.width
                                    implicitHeight: workspaceControls.implicitHeight + 20
                                    radius: 10
                                    color: Theme.surfaceRaised
                                    border.color: Theme.border
                                    ColumnLayout {
                                        id: workspaceControls
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.margins: 10
                                        spacing: 7
                                        Text { text: "AI 工作区 · " + app.project.workspaceState; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10 }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            ActionButton { text: "签出"; compact: true; enabled: app.project.revision > 0; onClicked: app.project.checkoutWorkspace() }
                                            ActionButton { text: "检查"; compact: true; enabled: app.project.revision > 0; onClicked: app.project.checkWorkspace() }
                                            ActionButton { text: "刷新"; compact: true; enabled: app.project.workspaceState === "changed"; onClicked: app.project.refreshWorkspace() }
                                        }
                                    }
                                }
                            }
                        }

                        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.margins: 12
                            spacing: 8
                            TextArea {
                                id: agentPrompt
                                Layout.fillWidth: true
                                implicitHeight: 72
                                placeholderText: "继续修改这份工程…"
                                wrapMode: TextEdit.Wrap
                                color: Theme.text
                                placeholderTextColor: Theme.textMuted
                                font.family: Theme.fontFamily
                                font.pixelSize: 11
                                background: Rectangle { radius: 10; color: Theme.background; border.color: agentPrompt.activeFocus ? Theme.accent : Theme.border }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                ActionButton { text: "图片"; iconName: "image-plus"; iconOnly: true; enabled: false; hoverTip: "图片对话输入尚未接入" }
                                Item { Layout.fillWidth: true }
                                ActionButton {
                                    text: app.agent.state === "running" ? "停止" : "发送"
                                    iconName: app.agent.state === "running" ? "" : "arrow-up"
                                    iconOnly: app.agent.state !== "running"
                                    accent: true
                                    compact: true
                                    enabled: agentPrompt.text.trim().length > 0 || app.agent.state === "running"
                                    onClicked: app.agent.state === "running" ? app.agent.cancel() : submitAgent(agentPrompt)
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    id: objectPanel
                    visible: secondaryPanel === "object"
                    Layout.preferredWidth: visible ? 244 : 0
                    Layout.fillHeight: true
                    color: Theme.surface
                    border.color: Theme.border
                    clip: true

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 57
                            Layout.leftMargin: 14
                            Layout.rightMargin: 8
                            Text { text: "对象"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 13; font.weight: Font.DemiBold }
                            Item { Layout.fillWidth: true }
                            Button {
                                id: closeObjectPanelButton
                                implicitWidth: 32
                                implicitHeight: 32
                                onClicked: secondaryPanel = ""
                                background: Rectangle { radius: 7; color: closeObjectPanelButton.hovered ? Theme.surfaceHover : "transparent" }
                                contentItem: Item { StudioIcon { anchors.centerIn: parent; name: "x"; color: Theme.textMuted; width: 16; height: 16 } }
                                HoverHandler { cursorShape: Qt.PointingHandCursor }
                            }
                        }
                        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border }

                        StudioScrollView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            contentWidth: availableWidth

                            ColumnLayout {
                                width: objectPanel.width - 28
                                x: 14
                                spacing: 10
                                Item { Layout.preferredHeight: 2 }
                                Text {
                                    text: app.selectedObjectId && selectedObject && selectedObject.name
                                          ? selectedObject.name : "工程对象"
                                    color: Theme.text
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                }

                                Repeater {
                                    model: app.project.sceneObjects
                                    delegate: ActionButton {
                                        required property var modelData
                                        text: modelData.name || modelData.id || "未命名对象"
                                        compact: true
                                        Layout.fillWidth: true
                                        accent: (modelData.id || "") === app.selectedObjectId
                                        onClicked: app.selectSceneObject(modelData.id || "")
                                    }
                                }

                                Text { text: "位置与变换"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.DemiBold; Layout.topMargin: 4 }
                                GridLayout {
                                    columns: 2
                                    Layout.fillWidth: true
                                    columnSpacing: 7
                                    rowSpacing: 7

                                    StudioField {
                                        id: objectXField
                                        Layout.fillWidth: true
                                        enabled: !!app.selectedObjectId
                                        placeholderText: "X mm"
                                        text: selectedTransform.length === 6 ? Number(selectedTransform[4]).toFixed(1) : ""
                                        validator: DoubleValidator { bottom: -10000; top: 10000 }
                                        onEditingFinished: applySelectedTransformFromFields()
                                    }
                                    StudioField {
                                        id: objectYField
                                        Layout.fillWidth: true
                                        enabled: !!app.selectedObjectId
                                        placeholderText: "Y mm"
                                        text: selectedTransform.length === 6 ? Number(selectedTransform[5]).toFixed(1) : ""
                                        validator: DoubleValidator { bottom: -10000; top: 10000 }
                                        onEditingFinished: applySelectedTransformFromFields()
                                    }
                                    StudioField {
                                        id: objectScaleField
                                        Layout.fillWidth: true
                                        enabled: !!app.selectedObjectId
                                        placeholderText: "缩放"
                                        text: app.selectedObjectId ? selectedScale.toFixed(3) : ""
                                        validator: DoubleValidator { bottom: 0.001; top: 100 }
                                        onEditingFinished: applySelectedTransformFromFields()
                                    }
                                    StudioField {
                                        id: objectRotationField
                                        Layout.fillWidth: true
                                        enabled: !!app.selectedObjectId
                                        placeholderText: "旋转 °"
                                        text: app.selectedObjectId ? selectedRotation.toFixed(1) : ""
                                        validator: DoubleValidator { bottom: -36000; top: 36000 }
                                        onEditingFinished: applySelectedTransformFromFields()
                                    }
                                }

                                Text { text: window.selectedDimensions; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10 }
                                GridLayout {
                                    columns: 2
                                    Layout.fillWidth: true
                                    columnSpacing: 7
                                    rowSpacing: 7
                                    ActionButton { text: "缩小"; compact: true; Layout.fillWidth: true; enabled: !!app.selectedObjectId; onClicked: app.scaleSelectedObject(0.9) }
                                    ActionButton { text: "放大"; compact: true; Layout.fillWidth: true; enabled: !!app.selectedObjectId; onClicked: app.scaleSelectedObject(1.1) }
                                    ActionButton { text: "左转 15°"; compact: true; Layout.fillWidth: true; enabled: !!app.selectedObjectId; onClicked: app.rotateSelectedObject(-15) }
                                    ActionButton { text: "右转 15°"; compact: true; Layout.fillWidth: true; enabled: !!app.selectedObjectId; onClicked: app.rotateSelectedObject(15) }
                                }
                                ActionButton {
                                    text: "删除对象"
                                    compact: true
                                    Layout.fillWidth: true
                                    enabled: !!app.selectedObjectId
                                    onClicked: {
                                        pendingConfirmation = "deleteObject"
                                        confirmationDialog.open()
                                    }
                                }
                                Item { Layout.preferredHeight: 12 }
                            }
                        }
                    }
                }

                Rectangle {
                    id: canvasRegion
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    color: Theme.background

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 13
                        anchors.rightMargin: 13
                        anchors.topMargin: 14
                        anchors.bottomMargin: 12
                        spacing: 9

                        Rectangle {
                            Layout.alignment: Qt.AlignHCenter
                            Layout.maximumWidth: canvasRegion.width - 26
                            implicitWidth: canvasToolbarRow.implicitWidth + 8
                            implicitHeight: 38
                            Layout.bottomMargin: 4
                            radius: 11
                            color: Theme.surface
                            border.color: Theme.border
                            z: 5

                            Row {
                                id: canvasToolbarRow
                                anchors.centerIn: parent
                                spacing: 2
                                ActionButton { text: "选择"; iconName: "mouse-pointer-2"; iconOnly: true; selected: true; hoverTip: "选择" }
                                ActionButton { text: "撤销"; iconName: "undo-2"; iconOnly: true; hoverTip: "撤销 · " + shortcutLabel("Z", false); enabled: app.project.canUndo; onClicked: app.project.undo() }
                                ActionButton { text: "重做"; iconName: "redo-2"; iconOnly: true; hoverTip: "重做"; enabled: app.project.canRedo; onClicked: app.project.redo() }
                                Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 1; height: 18; color: Theme.border }
                                StatusPill { text: app.layout.calibrationValid ? "照片定位有效" : "照片未校准"; tone: app.layout.calibrationValid ? Theme.success : Theme.textMuted }
                                Text { visible: canvasRegion.width > 600; anchors.verticalCenter: parent.verticalCenter; text: window.selectedDimensions; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                                Text { visible: canvasRegion.width > 600; anchors.verticalCenter: parent.verticalCenter; text: app.selectedObjectId ? "旋转 " + window.selectedRotation.toFixed(1) + "°" : ""; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                                ActionButton { visible: canvasRegion.width <= 600; text: "尺寸"; flat: true; compact: true; font.pixelSize: 11; hoverTip: window.selectedDimensions; onClicked: secondaryPanel = "object" }
                                ActionButton { text: referencePhotoVisible ? "隐藏底图" : "显示底图"; hoverTip: text; iconName: "camera"; iconOnly: true; selected: referencePhotoVisible && app.layout.photoAvailable; enabled: app.layout.photoAvailable; onClicked: referencePhotoVisible = !referencePhotoVisible }
                                ActionButton {
                                    text: "获取底板照片"
                                    iconName: "camera"
                                    compact: true
                                    enabled: app.device.connectionState === "connected"
                                             && app.device.cameraAvailable
                                             && app.assets.configured
                                             && !app.workflowBusy
                                    onClicked: app.capturePhoto()
                                }
                            }
                        }

                        Rectangle {
                            id: canvasFrame
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 12
                            color: Theme.canvas
                            border.color: Theme.border
                            clip: true

                            BatchCanvas {
                                id: canvas
                                anchors.fill: parent
                                anchors.leftMargin: 24
                                anchors.rightMargin: 0
                                anchors.topMargin: 20
                                anchors.bottomMargin: 0
                                materialRects: app.layout.materialRects
                                layoutLocked: app.layout.locked
                                canvasColor: Theme.canvas
                                previewSegments: app.process.previewSegments
                                previewRasterRows: app.process.previewRasterRows
                                sceneObjects: app.project.sceneObjects
                                selectedObjectId: app.selectedObjectId
                                z: 2
                                Accessible.name: "毫米工作区画布"
                                onMaterialMoveCommitted: function(index, dxMm, dyMm) { app.layout.moveMaterial(index, dxMm, dyMm) }
                                onObjectSelected: function(objectId) { app.selectSceneObject(objectId) }
                                onObjectMoveCommitted: function(objectId, dxMm, dyMm) { app.moveSceneObject(objectId, dxMm, dyMm) }
                            }

                            Image {
                                x: canvas.x + canvas.workspaceOriginX
                                y: canvas.y + canvas.workspaceOriginY
                                width: 400 * canvas.workspaceScale
                                height: 280 * canvas.workspaceScale
                                z: 1
                                visible: referencePhotoVisible && app.layout.photoAvailable && source !== ""
                                source: app.layout.photoSource
                                fillMode: Image.Stretch
                                opacity: 0.42
                                cache: false
                                asynchronous: true
                            }

                            CanvasRuler {
                                x: canvas.x
                                y: 0
                                width: canvas.width
                                height: 20
                                workspaceScale: canvas.workspaceScale
                                workspaceOrigin: canvas.workspaceOriginX
                                workspaceLengthMm: 400
                                z: 4
                            }
                            CanvasRuler {
                                x: 0
                                y: canvas.y
                                width: 24
                                height: canvas.height
                                vertical: true
                                workspaceScale: canvas.workspaceScale
                                workspaceOrigin: canvas.workspaceOriginY
                                workspaceLengthMm: 280
                                z: 4
                            }
                            Rectangle {
                                anchors.left: parent.left
                                anchors.bottom: parent.bottom
                                anchors.margins: 8
                                width: canvasStatus.implicitWidth + 16
                                height: 25
                                radius: 7
                                color: Theme.surface
                                border.color: Theme.border
                                z: 5
                                Text {
                                    id: canvasStatus
                                    anchors.centerIn: parent
                                    text: app.layout.photoAvailable ? app.layout.photoLabel : "400 × 280 mm 工作区"
                                    color: app.layout.calibrationValid ? Theme.success : Theme.textMuted
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 9
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 24
                            Text { text: app.project.statusMessage; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 9; elide: Text.ElideRight; Layout.fillWidth: true }
                            Text { text: app.workflowStatus; color: app.workflowBusy ? Theme.warning : Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 9 }
                        }
                    }
                }

                Rectangle {
                    id: inspector
                    Layout.preferredWidth: 236
                    Layout.fillHeight: true
                    color: Theme.surface
                    border.color: "transparent"
                    Rectangle { anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.left: parent.left; width: 1; color: Theme.border; z: 2 }

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 54
                            Layout.leftMargin: 14
                            Layout.rightMargin: 14
                            Rectangle { width: 34; height: 34; radius: 9; color: Theme.surfaceRaised; StudioIcon { anchors.centerIn: parent; name: "printer"; color: Theme.text; width: 20; height: 20 } }
                            ColumnLayout {
                                spacing: 0
                                Text { text: "设备 A"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.DemiBold }
                                Text { text: app.device.statusLabel; color: app.device.connectionState === "connected" ? Theme.success : Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10; elide: Text.ElideRight; Layout.maximumWidth: 180 }
                            }
                            Item { Layout.fillWidth: true }
                            ActionButton { text: app.device.connectionState === "connected" ? "断开" : "连接"; compact: true; onClicked: app.device.connectionState === "connected" ? app.device.disconnectDevice() : app.device.connectDevice() }
                        }
                        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border }

                        Text {
                            text: "材料与加工"
                            color: Theme.text
                            font.family: Theme.fontFamily
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                            Layout.leftMargin: 14
                            Layout.topMargin: 12
                            Layout.bottomMargin: 4
                        }

                        StudioScrollView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            contentWidth: availableWidth
                            ColumnLayout {
                                width: inspector.width - 26
                                x: 13
                                spacing: 12
                                Item { Layout.preferredHeight: 2 }
                                Text { text: "同一工程修订生成预览与作业产物。"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10; Layout.fillWidth: true; wrapMode: Text.WordWrap }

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
                                        Text { text: app.layout.materialRects.length + " 块铭牌 · " + (app.layout.locked ? "位置已确认" : "等待确认位置"); color: app.layout.locked ? Theme.success : Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                                        Text { text: "材料型号选择等待 maker-sdk/设备配置契约；当前不使用本地假参数。"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 9; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            ActionButton { text: "添加材料"; compact: true; Layout.fillWidth: true; enabled: !app.layout.locked; onClicked: app.layout.addMaterial() }
                                            ActionButton { text: app.layout.locked ? "解锁" : "确认位置"; compact: true; Layout.fillWidth: true; enabled: app.layout.locked || app.layout.canLock; onClicked: app.layout.locked ? app.layout.unlockPlacement() : app.layout.confirmPlacement() }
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
                                            ActionButton {
                                                visible: app.process.state === "ready"
                                                text: "返回编辑"
                                                compact: true
                                                enabled: app.device.jobPhase !== "downloading"
                                                         && app.device.jobPhase !== "downloaded"
                                                         && app.device.jobPhase !== "loaded"
                                                         && app.device.jobPhase !== "running"
                                                onClicked: app.beginProcessEdit()
                                            }
                                            StatusPill { text: camEditable ? "可编辑" : "只读"; tone: camEditable ? Theme.success : Theme.warning }
                                        }
                                        Text { text: selectedLaser ? ((selectedObject && selectedObject.name ? selectedObject.name : "选中对象") + " · " + (selectedLaser.mode || "未指定模式")) : "请在左侧对象面板选择可加工对象"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                                        GridLayout {
                                            columns: 2
                                            Layout.fillWidth: true
                                            columnSpacing: 7
                                            rowSpacing: 7
                                            StudioField {
                                                id: camPowerField
                                                Layout.fillWidth: true
                                                enabled: !!selectedLaser && camEditable
                                                placeholderText: "功率 %"
                                                text: selectedLaser ? Number(selectedLaser.powerPercent).toFixed(1) : ""
                                                validator: DoubleValidator { bottom: 0; top: 100 }
                                                onEditingFinished: applySelectedProcessFromFields()
                                            }
                                            StudioField {
                                                id: camFeedField
                                                Layout.fillWidth: true
                                                enabled: !!selectedLaser && camEditable
                                                placeholderText: "速度 mm/min"
                                                text: selectedLaser ? Number(selectedLaser.feedMmMin).toFixed(0) : ""
                                                validator: DoubleValidator { bottom: 1; top: 100000 }
                                                onEditingFinished: applySelectedProcessFromFields()
                                            }
                                            StudioField {
                                                id: camRepeatField
                                                Layout.fillWidth: true
                                                enabled: !!selectedLaser && camEditable
                                                placeholderText: "次数"
                                                text: selectedLaser ? Number(selectedLaser.repeat).toFixed(0) : ""
                                                validator: IntValidator { bottom: 1; top: 100 }
                                                onEditingFinished: applySelectedProcessFromFields()
                                            }
                                            StudioField {
                                                id: camIntervalField
                                                Layout.fillWidth: true
                                                enabled: !!selectedLaser && camEditable && selectedLaser.lineIntervalMm !== undefined
                                                placeholderText: "线距 mm"
                                                text: selectedLaser && selectedLaser.lineIntervalMm !== undefined ? Number(selectedLaser.lineIntervalMm).toFixed(2) : "—"
                                                validator: DoubleValidator { bottom: 0.01; top: 10 }
                                                onEditingFinished: applySelectedProcessFromFields()
                                            }
                                        }
                                        Text { text: app.process.statusLabel; color: app.process.stale ? Theme.danger : Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10; Layout.fillWidth: true; wrapMode: Text.WordWrap }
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
                                            Text { text: jobPhaseLabel; color: app.device.jobPhase === "failed" ? Theme.danger : Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10 }
                                            Item { Layout.fillWidth: true }
                                            Text { text: app.device.jobProgress >= 0 ? app.device.jobProgress + "%" : ""; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10 }
                                        }
                                        ProgressBar {
                                            id: jobProgress
                                            Layout.fillWidth: true
                                            implicitHeight: 6
                                            visible: hasDeviceJob
                                            from: 0
                                            to: 1
                                            value: authoritativeJobProgress
                                            indeterminate: app.device.jobProgress < 0
                                                           && app.device.jobPhase !== "finished"
                                                           && app.device.jobPhase !== "failed"
                                                           && app.device.jobPhase !== "cancelled"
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
                            Layout.fillWidth: true
                            Layout.margins: 12
                            spacing: 8
                            ActionButton {
                                text: app.process.state === "ready" && !app.process.stale ? "重新生成加工预览" : "生成加工预览"
                                accent: true
                                Layout.fillWidth: true
                                enabled: app.project.revision > 0 && !app.workflowBusy
                                         && app.layout.locked
                                         && app.process.state !== "generating"
                                onClicked: app.generateCam()
                            }
                            ActionButton {
                                text: "开始加工"
                                Layout.fillWidth: true
                                enabled: app.process.canStart
                                         && app.device.connectionState === "connected"
                                         && (app.process.physicalMachine || app.device.simulated)
                                         && app.assets.configured
                                         && !app.workflowBusy
                                hoverTip: enabled ? "下发当前真实 CAM 产物" : "需要有效 CAM、已连接设备和对象存储"
                                onClicked: app.startJob()
                            }
                        }
                    }
                }
            }

            Rectangle {
                id: floatingPanel
                visible: floatingMenu !== ""
                x: rail.width - 1
                y: Math.min(workspaceView.height - height - 8, floatingMenuY)
                width: 190
                implicitHeight: floatingContent.implicitHeight + 20
                radius: 11
                color: Theme.surface
                border.color: Theme.border
                z: 30

                HoverHandler {
                    id: floatingHover
                    onHoveredChanged: hovered ? floatingCloseTimer.stop() : closeFloatingMenuSoon()
                }

                ColumnLayout {
                    id: floatingContent
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 10
                    spacing: 7
                    Text { text: floatingMenu === "shape" ? "图形" : floatingMenu === "image" ? "图片" : "文字"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.DemiBold }

                    ActionButton {
                        visible: floatingMenu === "shape"
                        text: "添加图案 · 山形"
                        compact: true
                        Layout.fillWidth: true
                        enabled: app.project.revision > 0
                        onClicked: { app.addMountainPattern(); closeFloatingMenu() }
                    }
                    ActionButton {
                        visible: floatingMenu === "shape"
                        text: "添加铭牌边框   " + shortcutLabel("R", true)
                        compact: true
                        Layout.fillWidth: true
                        enabled: app.project.revision > 0
                        onClicked: { app.addRectangle(); closeFloatingMenu() }
                    }
                    Text {
                        visible: floatingMenu === "shape"
                        text: "直线、圆形和多边形需 maker-sdk 新增对应编辑命令。"
                        color: Theme.textMuted
                        font.family: Theme.fontFamily
                        font.pixelSize: 9
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                    ActionButton {
                        visible: floatingMenu === "image"
                        text: "导入图片   " + shortcutLabel("I", true)
                        compact: true
                        Layout.fillWidth: true
                        enabled: app.project.revision > 0
                        onClicked: { imageDialog.open(); closeFloatingMenu() }
                    }
                    Text {
                        visible: floatingMenu === "image"
                        text: "导入 PNG、JPEG 或 WebP；轮廓提取尚未暴露为宿主命令。"
                        color: Theme.textMuted
                        font.family: Theme.fontFamily
                        font.pixelSize: 9
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                    ActionButton {
                        visible: floatingMenu === "text"
                        text: "添加文字   " + shortcutLabel("T", true)
                        compact: true
                        Layout.fillWidth: true
                        enabled: app.project.revision > 0
                        onClicked: { textDialog.open(); closeFloatingMenu() }
                    }
                    Text {
                        visible: floatingMenu === "text"
                        text: "文字通过配置字体转换为真实轮廓。"
                        color: Theme.textMuted
                        font.family: Theme.fontFamily
                        font.pixelSize: 9
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                }
            }
        }

        Rectangle {
            id: settingsPanel
            visible: settingsOpen
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            anchors.leftMargin: 70
            anchors.bottomMargin: 12
            width: 218
            implicitHeight: settingsContent.implicitHeight + 24
            radius: 13
            color: Theme.surface
            border.color: Theme.border
            z: 80

            ColumnLayout {
                id: settingsContent
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 12
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true
                    Text { text: "设置"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.DemiBold }
                    Item { Layout.fillWidth: true }
                    Button {
                        id: closeSettingsButton
                        implicitWidth: 28
                        implicitHeight: 28
                        onClicked: settingsOpen = false
                        background: Rectangle { radius: 7; color: closeSettingsButton.hovered ? Theme.surfaceHover : "transparent" }
                        contentItem: Item { StudioIcon { anchors.centerIn: parent; name: "x"; color: Theme.textMuted; width: 15; height: 15 } }
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                    }
                }
                Text { text: "语言"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                StudioComboBox {
                    Layout.fillWidth: true
                    model: ["简体中文", "English（入口，尚未完整翻译）"]
                    font.family: Theme.fontFamily
                }
                Text { text: "外观"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                RowLayout {
                    Layout.fillWidth: true
                    ActionButton { text: "浅色"; iconName: "sun"; compact: true; flat: true; Layout.fillWidth: true; selected: !app.darkMode; onClicked: app.darkMode = false }
                    ActionButton { text: "深色"; iconName: "moon"; compact: true; flat: true; Layout.fillWidth: true; selected: app.darkMode; onClicked: app.darkMode = true }
                }
                Text { text: "候选主题色 · 尚未定稿"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Repeater {
                        model: [
                            { name: "blue", color: "#3366EE", label: "清蓝" },
                            { name: "teal", color: "#087E8B", label: "湖青" },
                            { name: "green", color: "#16784B", label: "松绿" },
                            { name: "coral", color: "#C44458", label: "莓红" }
                        ]
                        delegate: Button {
                            id: colorChoice
                            required property var modelData
                            Layout.fillWidth: true
                            implicitHeight: 34
                            hoverEnabled: true
                            onClicked: Theme.accentName = modelData.name
                            contentItem: Row {
                                spacing: 9
                                Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 11; height: 11; radius: 5.5; color: colorChoice.modelData.color }
                                Text { anchors.verticalCenter: parent.verticalCenter; text: colorChoice.modelData.label; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 11 }
                                Text { anchors.verticalCenter: parent.verticalCenter; text: colorChoice.modelData.color.toUpperCase(); color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 9 }
                            }
                            background: Rectangle { radius: 8; color: Theme.accentName === colorChoice.modelData.name ? Theme.surfaceHover : "transparent"; border.color: Theme.accentName === colorChoice.modelData.name ? Theme.border : "transparent" }
                            HoverHandler { cursorShape: Qt.PointingHandCursor }
                        }
                    }
                }
            }
        }
    }

    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 18
        visible: app.toast.length > 0
        width: Math.min(560, toastText.implicitWidth + 48)
        height: 42
        radius: 11
        color: Theme.text
        z: 100
        Text {
            id: toastText
            anchors.centerIn: parent
            text: app.toast
            color: Theme.background
            font.family: Theme.fontFamily
            font.pixelSize: 12
            elide: Text.ElideRight
            width: parent.width - 32
        }
        TapHandler { onTapped: app.dismissToast() }
        HoverHandler { cursorShape: Qt.PointingHandCursor }
    }
}
