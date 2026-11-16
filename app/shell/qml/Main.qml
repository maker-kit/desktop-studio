pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Cavo.Studio

ApplicationWindow {
    id: window

    AppController { id: app; objectName: "studioController" }
    ProjectCoverRenderer { controller: app }

    width: 1440
    height: 900
    minimumWidth: 1080
    minimumHeight: 680
    visible: true
    title: "Cavo Studio"
    color: Theme.background

    property string page: "home"
    onPageChanged: if (page !== "workspace") {
        app.agent.invalidateImagePicker()
        app.scene3d.playing = false
        app.process.playing = false
    }
    property bool restoringContext: false
    property bool exitConfirmed: false
    onClosing: function(event) { event.accepted = exitConfirmed || app.requestExit() }

    function rememberContext() {
        app.process.playing = false
        app.viewState = { secondaryPanel: secondaryPanel, inspectorTab: inspectorTab,
            photoVisible: referencePhotoVisible, proportional: canvas.proportionalScaling,
            artworkY: artworkScroll.contentItem.contentY, agentY: agentScroll.contentItem.contentY,
            sceneInspector: sceneInspector.viewState(), sceneProcess: sceneProcessInspector.viewState() }
    }
    function restoreContext() {
        const state = app.viewState
        secondaryPanel = state.secondaryPanel || ""
        inspectorTab = state.inspectorTab || "edit"
        referencePhotoVisible = state.photoVisible === undefined ? true : state.photoVisible
        canvas.proportionalScaling = state.proportional === undefined ? true : state.proportional
        const generation = app.activationGeneration
        Qt.callLater(function() {
            if (generation !== app.activationGeneration) return
            artworkScroll.contentItem.contentY = state.artworkY || 0
            agentScroll.contentItem.contentY = state.agentY || 0
            agentPrompt.text = app.agent.draft
            sceneInspector.restoreViewState(state.sceneInspector || {})
            sceneProcessInspector.restoreViewState(state.sceneProcess || {})
            restoringContext = false
        })
    }
    property string secondaryPanel: ""
    property string inspectorTab: "edit"
    property string floatingMenu: ""
    property string pendingFloatingMenu: ""
    property real floatingMenuY: 0
    property string pendingHomePrompt: ""
    property bool awaitingProjectOpen: false
    property bool referencePhotoVisible: true
    property bool settingsOpen: false
    property bool projectTabOpen: false
    property string pendingConfirmation: ""
    property var pendingBorderTarget: ({})
    property var pendingNodeTarget: ({})
    property var pendingRecentRecord: ({})
    property string relocatingProjectId: ""
    property bool renameOnOpen: false
    readonly property bool has3dScene: app.scene3d.nodes.length > 0
    readonly property bool surfaceEditing: app.scene3d.surfaceEditing
    readonly property bool editing2d: !has3dScene || surfaceEditing
    readonly property var surfaceBounds: surfaceEditing ? app.scene3d.surfaceBounds : ({min:[0,0],max:[400,280]})
    readonly property bool tableLayout: has3dScene && !surfaceEditing && app.scene3d.hasFurniture && app.scene3d.viewMode === "layout"
    readonly property bool show3dViewport: has3dScene && !tableLayout && !surfaceEditing
    onHas3dSceneChanged: if (has3dScene && !restoringContext) {
        closeFloatingMenu()
        if (secondaryPanel === "shape") secondaryPanel = ""
        canvas.cancelInteraction()
        inlineEditor.cancel()
    }
    onSurfaceEditingChanged: {
        if (restoringContext) return
        closeFloatingMenu()
        secondaryPanel = ""
        canvas.cancelInteraction()
        inlineEditor.cancel()
        app.selectSceneObject("")
        inspectorTab = "edit"
    }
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
    readonly property bool camEditable: app.project.revision > 0
                                         && app.process.state !== "ready"
                                         && app.process.state !== "generating"
                                         && app.device.jobPhase !== "downloading"
                                         && app.device.jobPhase !== "downloaded"
                                         && app.device.jobPhase !== "loaded"
                                         && app.device.jobPhase !== "running"
    readonly property bool editingEnabled: camEditable && !app.workflowBusy && !app.project.busy && !app.projectOpening
                                          && (!has3dScene || !app.scene3d.previewLocked)
    readonly property string selectedDimensions: {
        if (!selectedObject)
            return "未选择对象"
        const geometry = canvas.selectionGeometry
        return Number(geometry.widthMm || 0).toFixed(1) + " × "
                + Number(geometry.heightMm || 0).toFixed(1) + " mm"
    }

    function beginNewProject(promptText) {
        pendingHomePrompt = promptText ? promptText.trim() : ""
        newProjectDialog.begin()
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

    function submitAgent(textArea) {
        if (textArea.inputMethodComposing) return
        const text = textArea.text.trim()
        if (!text)
            return
        app.agent.submit(text)
    }
    readonly property string agentSelectionName: {
        const node = app.scene3d.nodes.find(function(value) { return value.id === app.scene3d.selectedNodeId })
        return node ? node.name : window.selectedObject ? window.selectedObject.name || "选中对象" : "整个工程"
    }

    function scheduleFloatingMenu(name, itemY) {
        pendingFloatingMenu = name
        floatingMenuY = itemY
        floatingCloseTimer.stop()
        floatingOpenTimer.restart()
    }

    function closeFloatingMenuSoon() {
        floatingOpenTimer.stop()
        if (floatingHover.hovered)
            return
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

    function openPatternPicker() {
        if (!editing2d) return
        closeFloatingMenu()
        secondaryPanel = "shape"
    }

    function showPublishDialog() {
        if (has3dScene) return
        const path = app.preparePublishThumbnail()
        if (!path)
            return
        const accepted = canvas.grabToImage(function(result) {
            if (result.saveToFile(path))
                app.publishCurrentProject(path)
            else
                app.publishThumbnailFailed()
        }, Qt.size(960, 540))
        if (!accepted) app.publishThumbnailFailed()
    }

    Timer {
        id: floatingOpenTimer
        interval: 120
        onTriggered: openFloatingMenu(pendingFloatingMenu, floatingMenuY)
    }
    Timer {
        id: floatingCloseTimer
        interval: 180
        onTriggered: {
            if (!floatingHover.hovered && !imageRailButton.hovered && !textRailButton.hovered)
                floatingMenu = ""
        }
    }
    Shortcut {
        sequence: "Escape"
        enabled: (!inlineEditor.editing || !inlineEditor.activeFocus) && !assistantDivider.resizing
        onActivated: {
            if (inlineEditor.editing) {
                inlineEditor.cancel()
                return
            }
            if (canvas.cancelInteraction())
                return
            if (floatingMenu)
                closeFloatingMenu()
            else if (settingsOpen)
                settingsOpen = false
            else if (secondaryPanel)
                secondaryPanel = ""
        }
    }
    Shortcut { sequences: ["Meta+Shift+H", "Ctrl+Shift+H"]; context: Qt.ApplicationShortcut; onActivated: window.page = "home" }
    Shortcut { sequences: [StandardKey.New]; context: Qt.ApplicationShortcut; enabled: app.project.sdkAvailable && !app.project.busy && !app.workflowBusy; onActivated: beginNewProject("") }
    Shortcut { sequences: [StandardKey.Open]; context: Qt.ApplicationShortcut; enabled: app.project.sdkAvailable && !app.workflowBusy; onActivated: projectDialog.open() }
    Shortcut { sequences: [StandardKey.Save]; context: Qt.ApplicationShortcut; enabled: app.project.dirty; onActivated: app.project.saveProject() }
    Shortcut { sequences: [StandardKey.Undo]; context: Qt.ApplicationShortcut; enabled: page === "workspace" && editingEnabled && !inlineEditor.editing && app.project.canUndo; onActivated: app.project.undo() }
    Shortcut { sequences: [StandardKey.Redo]; context: Qt.ApplicationShortcut; enabled: page === "workspace" && editingEnabled && !inlineEditor.editing && app.project.canRedo; onActivated: app.project.redo() }
    Shortcut { sequences: ["Meta+J", "Ctrl+J"]; context: Qt.ApplicationShortcut; enabled: page === "workspace"; onActivated: { closeFloatingMenu(); secondaryPanel = secondaryPanel === "ai" ? "" : "ai" } }
    Shortcut { sequences: ["Meta+2", "Ctrl+2"]; context: Qt.ApplicationShortcut; enabled: editing2d && page === "workspace"; onActivated: openPatternPicker() }
    Shortcut { sequences: ["Meta+3", "Ctrl+3"]; context: Qt.ApplicationShortcut; enabled: editing2d && page === "workspace"; onActivated: openFloatingMenu("image", imageRailButton.y + 2) }
    Shortcut { sequences: ["Meta+4", "Ctrl+4"]; context: Qt.ApplicationShortcut; enabled: editing2d && page === "workspace"; onActivated: openFloatingMenu("text", textRailButton.y + 2) }
    Shortcut { sequences: ["Meta+Alt+L", "Ctrl+Alt+L"]; context: Qt.ApplicationShortcut; enabled: page === "workspace"; onActivated: inspectorTab = "edit" }
    Shortcut { sequences: ["Meta+,", "Ctrl+,"]; context: Qt.ApplicationShortcut; onActivated: settingsOpen = !settingsOpen }
    Shortcut { sequences: ["Meta+Alt+R", "Ctrl+Alt+R"]; context: Qt.ApplicationShortcut; enabled: editing2d && page === "workspace" && editingEnabled; onActivated: app.applyPattern("rectangle", canvas.selectionGeometry) }
    Shortcut { sequences: ["Meta+Alt+I", "Ctrl+Alt+I"]; context: Qt.ApplicationShortcut; enabled: editing2d && page === "workspace" && editingEnabled; onActivated: imageDialog.open() }
    Shortcut { sequences: ["Meta+Alt+T", "Ctrl+Alt+T"]; context: Qt.ApplicationShortcut; enabled: editing2d && page === "workspace" && editingEnabled; onActivated: app.createText() }

    AgentSettingsDialog { id: agentSettingsDialog; settings: app.agentSettings; onSaved: app.showToast("AI 模型设置已保存") }

    Dialog {
        id: confirmationDialog
        property double editGeneration: -1
        onAboutToShow: editGeneration = app.activationGeneration
        objectName: "confirmationDialog"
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
            if (editGeneration !== app.activationGeneration) { reject(); return }
            if (pendingConfirmation === "deleteObject") {
                if (window.editingEnabled)
                    app.deleteSelectedObject()
            } else if (pendingConfirmation === "removeBorder") {
                app.removeSelectedBorder(window.pendingBorderTarget.id, window.pendingBorderTarget.revision,
                                         window.pendingBorderTarget.root)
            } else if (pendingConfirmation === "delete3dNode") {
                if (window.editingEnabled && app.project.projectRoot === window.pendingNodeTarget.root)
                    app.scene3d.deleteNodeSubtree(window.pendingNodeTarget.id, window.pendingNodeTarget.revision)
            } else if (pendingConfirmation === "closeProject") {
                projectTabOpen = false
                page = "home"
                secondaryPanel = ""
                closeFloatingMenu()
            } else if (pendingConfirmation === "removeRecent") {
                app.projectLibrary.removeConfirmed(window.pendingRecentRecord.id)
            }
            pendingConfirmation = ""
            window.pendingBorderTarget = ({})
            window.pendingNodeTarget = ({})
            confirmationDialog.accept()
        }
        onRejected: { pendingConfirmation = ""; window.pendingBorderTarget = ({}); window.pendingNodeTarget = ({}) }
        contentItem: ColumnLayout {
            spacing: 13
            Text {
                text: pendingConfirmation === "removeRecent" ? "移除最近工程记录？"
                      : pendingConfirmation === "removeBorder" ? "移除边框？"
                      : pendingConfirmation === "delete3dNode" ? "删除所选模型？"
                      : pendingConfirmation === "deleteObject" ? "删除对象？" : "关闭工程视图？"
                color: Theme.text
                font.family: Theme.fontFamily
                font.pixelSize: 15
                font.weight: Font.DemiBold
            }
            Text {
                text: pendingConfirmation === "removeRecent"
                      ? "移除「" + window.pendingRecentRecord.title + "」的列表记录，磁盘工程文件会保留。"
                      : pendingConfirmation === "removeBorder"
                      ? "移除「" + window.pendingBorderTarget.name + "」的边框，保留对象内容，可通过撤销恢复。"
                      : pendingConfirmation === "delete3dNode"
                      ? "所选模型及其子级将被删除，可通过撤销恢复。若关联表面仍有加工内容，将无法删除。"
                      : pendingConfirmation === "deleteObject"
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
                ActionButton { objectName: "confirmRemoval"; text: pendingConfirmation === "removeRecent" ? "移除记录" : pendingConfirmation === "removeBorder" ? "移除边框" : pendingConfirmation === "deleteObject" || pendingConfirmation === "delete3dNode" ? "删除" : "关闭"; compact: true; accent: true; onClicked: confirmationDialog.confirmAction() }
            }
        }
    }

    FileDialog {
        id: modelDialog
        objectName: "modelImportDialog"
        property string editRoot: ""
        property double editGeneration: -1
        property string editSurface: ""
        property double editRevision: -1
        readonly property bool targetValid: window.editingEnabled && editGeneration === app.activationGeneration
            && editRoot === app.project.projectRoot && editSurface === app.scene3d.surfaceTargetId
            && editRevision === app.project.revision
        title: "导入三维模型"
        fileMode: FileDialog.OpenFile
        nameFilters: ["glTF 模型 (*.glb *.gltf)"]
        onVisibleChanged: if (visible) { editGeneration = app.activationGeneration; editRoot = app.project.projectRoot; editSurface = app.scene3d.surfaceTargetId; editRevision = app.project.revision }
        onAccepted: if (targetValid) { modelImportOptions.communitySource = false; modelImportOptions.open() }
    }
    ModelImportOptions {
        id: modelImportOptions
        objectName: "modelImportOptions"
        property bool communitySource: false
        property var communityDetail: ({})
        targetInvalidMessage: communitySource ? "作品信息已变化，请重新打开作品详情。" : "工程或选区已变化，请重新选择模型。"
        targetValid: communitySource
                     ? !app.workflowBusy && !app.projectOpening && app.community.workDetailOpenable
                       && JSON.stringify(communityDetail) === JSON.stringify(app.community.workDetail)
                     : modelDialog.targetValid
        geometryOnlyAvailable: !!app.project.scene3dCapabilities.gltfImportModes?.includes("geometryOnly")
        onImportRequested: function(mode) {
            if (!targetValid) return
            if (communitySource) {
                window.pendingHomePrompt = ""
                window.awaitingProjectOpen = true
                app.openSelectedCommunityWork("", mode)
            } else app.project.importGltf(app.localPath(modelDialog.selectedFile), mode)
        }
    }
    FileDialog {
        id: imageDialog
        property string editRoot: ""
        property double editGeneration: -1
        property string editSurface: ""
        title: "导入图片"
        fileMode: FileDialog.OpenFile
        nameFilters: ["图片文件 (*.png *.jpg *.jpeg *.webp)"]
        onVisibleChanged: if (visible) { editGeneration = app.activationGeneration; editRoot = app.project.projectRoot; editSurface = app.scene3d.surfaceTargetId }
        onAccepted: if (window.editingEnabled && editGeneration === app.activationGeneration && editRoot === app.project.projectRoot && editSurface === app.scene3d.surfaceTargetId) app.importImage(selectedFile)
    }

    FileDialog {
        id: agentImageDialog
        objectName: "agentImageDialog"
        property string editRoot: ""
        property double editGeneration: -1
        property double inputRevision: -1
        title: "添加对话图片"
        fileMode: FileDialog.OpenFile
        nameFilters: ["图片文件 (*.png *.jpg *.jpeg)"]
        function begin() {
            editGeneration = app.activationGeneration
            editRoot = app.project.projectRoot
            inputRevision = app.agent.inputRevision
            open()
        }
        onAccepted: if (window.page === "workspace" && window.editingEnabled
                        && editGeneration === app.activationGeneration && editRoot === app.project.projectRoot)
                        app.agent.attachImage(selectedFile, inputRevision)
    }

    FileDialog {
        id: engravePlanDialog
        objectName: "engravePlanExportDialog"
        property string editRoot: ""
        property double editGeneration: -1
        property double editRevision: 0
        property string editPlanHash: ""
        property bool routerPlan: false
        title: "导出预览计划"
        fileMode: FileDialog.SaveFile
        defaultSuffix: "json"
        nameFilters: ["预览计划 JSON (*.json)"]
        onVisibleChanged: if (visible) {
            editGeneration = app.activationGeneration
            editRoot = app.project.projectRoot
            editRevision = app.scene3d.revision
            routerPlan = app.process.plan.process === "router2.5d"
            editPlanHash = (routerPlan ? app.process.plan.planHash : app.scene3d.pointPlan.planHash) || ""
        }
        onAccepted: if (editGeneration === app.activationGeneration) {
            if (routerPlan) app.exportFurniturePlan(app.localPath(selectedFile),editRoot,editRevision,editPlanHash)
            else app.scene3d.exportPointPlan(app.localPath(selectedFile),editRoot,editRevision,editPlanHash)
        }
    }

    FolderDialog {
        id: projectDialog
        objectName: "openProjectDirectoryDialog"
        property double editGeneration: -1
        property string editRelocatedId: ""
        onVisibleChanged: if (visible) { editGeneration = app.activationGeneration; editRelocatedId = window.relocatingProjectId }
        title: window.relocatingProjectId ? "重新定位工程目录" : "打开工程目录"
        onAccepted: {
            if (editGeneration !== app.activationGeneration) { window.relocatingProjectId = ""; return }
            pendingHomePrompt = ""
            awaitingProjectOpen = true
            if (!app.openProjectDirectory(selectedFolder, editRelocatedId))
                awaitingProjectOpen = false
            window.relocatingProjectId = ""
        }
        onRejected: window.relocatingProjectId = ""
    }

    FileDialog {
        id: archiveDialog
        objectName: "openProjectArchiveDialog"
        property double editGeneration: -1
        onVisibleChanged: if (visible) editGeneration = app.activationGeneration
        title: "导入工程归档为本地副本"
        fileMode: FileDialog.OpenFile
        nameFilters: ["Cavo 工程归档 (*.zip *.cavo)"]
        onAccepted: {
            if (editGeneration !== app.activationGeneration) return
            pendingHomePrompt = ""
            awaitingProjectOpen = true
            app.openProjectArchive(selectedFile)
        }
    }

    Dialog {
        id: switchProjectDialog
        objectName: "projectCloseDialog"
        anchors.centerIn: parent
        width: 470; modal: true; padding: 18
        closePolicy: Popup.CloseOnEscape
        onOpened: switchCancel.forceActiveFocus()
        onRejected: app.confirmProjectClose("cancel")
        background: Rectangle { radius: 14; color: Theme.surface; border.color: Theme.border }
        contentItem: ColumnLayout {
            spacing: 16
            Text { text: app.projectCloseRequest.exiting ? "退出前处理未保存工程" : "关闭「" + (app.projectCloseRequest.title || "") + "」？"; textFormat: Text.PlainText; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 15; font.weight: Font.DemiBold }
            Text {
                Layout.fillWidth: true
                text: app.projectCloseRequest.exiting ? "「" + app.projectCloseRequest.title + "」有未保存修改。"
                    : app.projectCloseRequest.dirty ? "未保存修改仅保留在本次运行中；退出后无法恢复。也可以先保存再关闭标签。"
                    : "只关闭标签，工程和编辑状态保留在本次运行中；不会删除文件。"
                textFormat: Text.PlainText; wrapMode: Text.WordWrap; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 12
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                ActionButton { id: switchCancel; text: "取消"; compact: true; enabled: !app.projectCloseRequest.saving; onClicked: switchProjectDialog.reject() }
                ActionButton {
                    objectName: "keepAndClose"
                    text: app.projectCloseRequest.exiting ? "不保存，退出" : "关闭标签"
                    compact: true; enabled: !app.projectCloseRequest.saving
                    onClicked: app.confirmProjectClose(app.projectCloseRequest.exiting ? "discard" : "keep")
                }
                ActionButton {
                    objectName: "saveAndClose"; text: "保存并继续"
                    visible: !!app.projectCloseRequest.dirty
                    compact: true; accent: true; enabled: !app.projectCloseRequest.saving
                    onClicked: app.confirmProjectClose("save")
                }
            }
        }
    }

    Component.onCompleted: Theme.dark = app.darkMode

    Dialog {
        id: renameProjectDialog
        objectName: "renameProjectDialog"
        anchors.centerIn: parent
        width: 390
        modal: true
        padding: 18
        property double editGeneration: -1
        function begin() {
            window.renameOnOpen = false
            editGeneration = app.activationGeneration
            renameProjectField.text = app.project.title
            open()
            renameProjectField.forceActiveFocus()
            renameProjectField.selectAll()
        }
        background: Rectangle { radius: 14; color: Theme.surface; border.color: Theme.border }
        contentItem: ColumnLayout {
            spacing: 14
            Text { text: "重命名工程"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 15; font.weight: Font.DemiBold }
            StudioField { id: renameProjectField; objectName: "renameProjectField"; Layout.fillWidth: true; maximumLength: 256 }
            Text { Layout.fillWidth: true; text: app.project.canRename ? "名称最多 128 个字符，会与当前未保存的修改一并保存。" : "此版本暂不支持重命名，请更新后重试。"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                ActionButton { text: "取消"; compact: true; onClicked: renameProjectDialog.reject() }
                ActionButton { objectName: "confirmProjectRename"; text: "重命名并保存"; compact: true; accent: true; enabled: renameProjectDialog.editGeneration === app.activationGeneration && app.project.canRename && !app.project.busy && app.project.validProjectTitle(renameProjectField.text); onClicked: { if (renameProjectDialog.editGeneration === app.activationGeneration && app.renameCurrentProject(renameProjectField.text)) renameProjectDialog.accept() } }
            }
        }
    }

    NewProjectDialog {
        id: newProjectDialog
        objectName: "newProjectDialog"
        controller: app
        onCreateRequested: function(name, parentDirectory) {
            window.awaitingProjectOpen = true
            if (!app.createProject(name, parentDirectory))
                window.awaitingProjectOpen = false
        }
        onRejected: {
            window.awaitingProjectOpen = false
            window.pendingHomePrompt = ""
        }
    }

    Connections {
        target: app
        function onProjectSwitchConfirmationRequested() { switchProjectDialog.open() }
        function onProjectSwitchCancelled() { window.restoringContext = false; window.awaitingProjectOpen = false; window.renameOnOpen = false }
        function onActiveContextChanging() {
            if (inlineEditor.preeditText.length || (window.activeFocusItem && window.activeFocusItem.inputMethodComposing === true)) {
                app.cancelActivation(); return
            }
            if (inlineEditor.editing) inlineEditor.finish()
            if (inlineEditor.editing && !app.project.busy) { app.cancelActivation(); return }
            canvas.cancelInteraction()
            sceneViewport.cancelInteraction()
            window.contentItem.forceActiveFocus()
            window.rememberContext()
            window.restoringContext = true
        }
        function onActiveContextChanged() { window.restoreContext() }
        function onProjectTabsChanged() {
            if (!app.projectTabs.length && !app.projectOpening) window.page = "home"
        }
        function onProjectCloseRequested() { switchProjectDialog.open() }
        function onProjectCloseCompleted() { switchProjectDialog.accept() }
        function onExitApproved() { window.exitConfirmed = true; window.close() }
        function onProjectViewRequested() {
            window.awaitingProjectOpen = false
            newProjectDialog.close()
            window.enterWorkspace()
            if (window.renameOnOpen) renameProjectDialog.begin()
            if (window.pendingHomePrompt) {
                app.agent.draft = window.pendingHomePrompt
                window.pendingHomePrompt = ""
                window.secondaryPanel = "ai"
                app.agent.submit(app.agent.draft)
            }
        }
        function onLocalExampleOpening() {
            window.pendingHomePrompt = ""
            window.awaitingProjectOpen = true
        }
        function onLocalExamplePreviewRequested(work) { homeView.showPreview(work) }
        function onInlineTextEditRequested(id) { Qt.callLater(function() { inlineEditor.begin(id) }) }
        function onDarkModeChanged() { Theme.dark = app.darkMode }
        function onSelectedObjectChanged() {
            if (app.selectedObjectId && !window.restoringContext && !window.tableLayout)
                window.inspectorTab = "edit"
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
                font.family: Theme.fontFamily
                font.pixelSize: 21
                font.weight: 750
                font.letterSpacing: -1.6
                hoverEnabled: true
                onClicked: window.page = "home"
                contentItem: Item {
                    implicitWidth: wordmark.implicitWidth
                    implicitHeight: wordmark.implicitHeight
                    Row {
                        id: wordmark
                        objectName: "brandWordmark"
                        anchors.centerIn: parent
                        spacing: 3
                        Text { text: "ca"; color: Theme.text; font: logoButton.font }
                        Text { objectName: "brandAccentLetter"; text: "v"; color: Theme.accent; font: logoButton.font }
                        Text { text: "o"; color: Theme.text; font: logoButton.font }
                    }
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

            ProjectTabs {
                controller: app
                Layout.fillWidth: true
                Layout.preferredHeight: 44
                onRenameRequested: if (app.project.canRename) renameProjectDialog.begin()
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
                enabled: !window.has3dScene && app.project.revision > 0
                         && app.community.configured
                         && app.community.authenticated
                         && app.assets.configured
                         && !app.workflowBusy
                hoverTip: window.has3dScene ? "三维作品发布尚未就绪"
                          : enabled ? "发布真实工程归档与画布缩略图" : "需要工程、社区账号与对象存储配置"
                onClicked: showPublishDialog()
            }
            ActionButton {
                objectName: "aiToolButton"
                visible: window.page === "workspace"
                text: "AI 助手"; iconName: "sparkles"; iconOnly: true
                implicitWidth: 34; implicitHeight: 32
                selected: secondaryPanel === "ai"
                hoverTip: text + "   " + shortcutLabel("J", false)
                onClicked: { closeFloatingMenu(); secondaryPanel = secondaryPanel === "ai" ? "" : "ai" }
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        anchors.topMargin: topBar.height
        color: Theme.background

        HomePage {
            id: homeView
            anchors.fill: parent
            visible: window.page !== "workspace"
            controller: app
            page: window.page
            onNavigateRequested: function(page) { window.page = page }
            onNewProjectRequested: function(prompt) { window.beginNewProject(prompt) }
            onOpenProjectRequested: projectDialog.open()
            onImportArchiveRequested: archiveDialog.open()
            onRecentProjectRequested: function(id) {
                window.awaitingProjectOpen = true
                if (!app.openRecentProject(id)) window.awaitingProjectOpen = false
            }
            onRelocateProjectRequested: function(record) {
                window.relocatingProjectId = record.id
                projectDialog.open()
            }
            onRemoveProjectRequested: function(record) {
                window.pendingRecentRecord = record
                window.pendingConfirmation = "removeRecent"
                confirmationDialog.open()
            }
            onRenameProjectRequested: function(record) {
                window.renameOnOpen = true
                window.awaitingProjectOpen = true
                if (!app.openRecentProject(record.id)) {
                    window.renameOnOpen = false
                    window.awaitingProjectOpen = false
                }
            }
            onOpenCloudProjectRequested: {
                if (app.community.workDetail.support === "asset") {
                    modelImportOptions.communitySource = true
                    modelImportOptions.communityDetail = app.community.workDetail
                    modelImportOptions.open()
                } else {
                    window.pendingHomePrompt = ""
                    window.awaitingProjectOpen = true
                    app.openSelectedCommunityWork()
                }
            }
            onEnterWorkspaceRequested: window.enterWorkspace()
            onSettingsRequested: window.settingsOpen = !window.settingsOpen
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
                            visible: window.editing2d
                            objectName: "shapeToolButton"
                            Layout.alignment: Qt.AlignHCenter
                            iconName: "shapes"
                            text: "图形"
                            showToolTip: false
                            active: secondaryPanel === "shape"
                            onClicked: {
                                if (secondaryPanel === "shape")
                                    secondaryPanel = ""
                                else
                                    openPatternPicker()
                            }
                        }
                        RailButton {
                            id: imageRailButton
                            visible: window.editing2d
                            objectName: "imageToolButton"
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
                            visible: window.editing2d
                            Layout.alignment: Qt.AlignHCenter
                            iconName: "type"
                            text: "文字"
                            showToolTip: false
                            active: floatingMenu === "text"
                            onHoveredChanged: hovered ? scheduleFloatingMenu("text", y + 2) : closeFloatingMenuSoon()
                            onClicked: openFloatingMenu("text", y + 2)
                        }
                        Rectangle { Layout.alignment: Qt.AlignHCenter; Layout.topMargin: 6; Layout.bottomMargin: 6; width: 26; height: 1; color: Theme.border }
                        Item { Layout.fillHeight: true }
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

                Item {
                    id: shapePanelSlot
                    visible: secondaryPanel === "shape"
                    Layout.preferredWidth: visible ? 244 : 0
                    Layout.fillHeight: true
                Rectangle {
                    id: secondaryPanelView
                    objectName: "secondaryPanelView"
                    visible: secondaryPanel === "ai" || secondaryPanel === "shape"
                    parent: secondaryPanel === "ai" ? assistantHost : shapePanelSlot
                    anchors.fill: parent
                    color: Theme.surface
                    border.color: Theme.border
                    clip: true

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0

                        RowLayout {
                            objectName: "assistantPanelHeader"
                            Layout.fillWidth: true
                            Layout.preferredHeight: secondaryPanel === "ai" ? 43 : 57
                            Layout.minimumHeight: Layout.preferredHeight
                            Layout.maximumHeight: Layout.preferredHeight
                            Layout.leftMargin: 14
                            Layout.rightMargin: 8
                            Text { text: secondaryPanel === "shape" ? "图形" : "AI 助手"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 13; font.weight: Font.DemiBold }
                            Item { Layout.fillWidth: true }
                            Button {
                                id: closeSecondaryPanelButton
                                objectName: "closeSecondaryPanel"
                                implicitWidth: 32
                                implicitHeight: 32
                                onClicked: secondaryPanel = ""
                                background: Rectangle { radius: 7; color: closeSecondaryPanelButton.hovered ? Theme.surfaceHover : "transparent" }
                                contentItem: Item { StudioIcon { anchors.centerIn: parent; name: "x"; color: Theme.textMuted; width: 16; height: 16 } }
                                HoverHandler { cursorShape: Qt.PointingHandCursor }
                            }
                        }
                        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border }

                        StudioScrollView {
                            id: artworkScroll
                            objectName: "artworkPanelScroll"
                            visible: secondaryPanel === "shape"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            contentWidth: availableWidth
                            ArtworkPicker {
                                id: artworkPicker
                                width: artworkScroll.availableWidth - 28
                                x: 14
                                y: 14
                                controller: app
                                selectedObject: window.selectedObject
                                selectionGeometry: canvas.selectionGeometry
                                editable: window.editingEnabled
                                onRemoveBorderRequested: {
                                    window.pendingBorderTarget = {id: app.selectedObjectId, revision: app.project.revision,
                                        root: app.project.projectRoot, name: window.selectedObject.name || "选中对象"}
                                    window.pendingConfirmation = "removeBorder"
                                    confirmationDialog.open()
                                }
                            }
                            contentHeight: artworkPicker.implicitHeight + 28
                        }

                        StudioScrollView {
                            id: agentScroll
                            objectName: "aiPanel"
                            visible: secondaryPanel === "ai"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            contentWidth: availableWidth
                            Column {
                                width: secondaryPanelView.width - 32
                                x: 16
                                spacing: 8
                                topPadding: 12
                                bottomPadding: 12

                                Text {
                                    width: parent.width
                                    text: app.agent.statusLabel
                                    visible: app.agent.state !== "running"
                                    textFormat: Text.PlainText
                                    color: app.agent.state === "error" ? Theme.danger : Theme.textMuted
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 10
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: app.agent.messages
                                    delegate: ChatMessage {
                                        required property var modelData
                                        required property int index
                                        readonly property bool currentTurn: modelData.turnId === app.agent.turnId && modelData.role === "assistant"
                                        width: parent.width
                                        message: modelData
                                        toolSteps: currentTurn && index === app.agent.messages.length - 1 ? app.agent.toolSteps : []
                                        turnRunning: currentTurn && index === app.agent.messages.length - 1 && app.agent.state === "running"
                                        terminalLabel: currentTurn && index === app.agent.messages.length - 1 && app.agent.outcome.terminal !== "completed" ? app.agent.statusLabel : ""
                                        retryVisible: currentTurn && index === app.agent.messages.length - 1 && app.agent.state === "error" && app.agent.lastPrompt.length > 0
                                        retryEnabled: window.editingEnabled
                                        onRetryRequested: { app.agent.draft = app.agent.lastPrompt; window.submitAgent(agentPrompt) }
                                        onReplyRequested: function(id, text) { app.agent.quoteMessage(id, text) }
                                    }
                                }
                                ChatMessage {
                                    width: parent.width
                                    visible: app.agent.messages.length === 0 && app.agent.toolSteps.length === 0 && app.agent.state !== "running"
                                    message: ({id: "welcome", role: "assistant", text: "你好，我是 Cavo。告诉我想做什么，或先选择一个部件继续编辑。"})
                                    onReplyRequested: function(id, text) { app.agent.quoteMessage(id, text) }
                                }
                                ChatMessage {
                                    width: parent.width
                                    visible: (app.agent.messages.length === 0 || app.agent.messages[app.agent.messages.length - 1].role !== "assistant"
                                        || app.agent.messages[app.agent.messages.length - 1].turnId !== app.agent.turnId)
                                        && (app.agent.state === "running" || app.agent.toolSteps.length > 0 || (app.agent.state === "error" && app.agent.lastPrompt.length > 0))
                                    message: ({id: "task-" + app.agent.turnId, role: "assistant", text: ""})
                                    toolSteps: app.agent.toolSteps
                                    turnRunning: app.agent.state === "running"
                                    terminalLabel: app.agent.outcome.terminal !== "completed" ? app.agent.statusLabel : ""
                                    retryVisible: app.agent.state === "error" && app.agent.lastPrompt.length > 0
                                    retryEnabled: window.editingEnabled
                                    onRetryRequested: { app.agent.draft = app.agent.lastPrompt; window.submitAgent(agentPrompt) }
                                    onReplyRequested: function(id, text) { app.agent.quoteMessage(id, text) }
                                }
                                Repeater {
                                    model: app.furnitureProposals
                                    delegate: FurnitureProposalCard {
                                        required property var modelData
                                        width: parent.width
                                        controller: app
                                        proposal: modelData
                                    }
                                }
                            }
                        }

                        Rectangle { visible: secondaryPanel === "ai"; Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border }
                        ColumnLayout {
                            visible: secondaryPanel === "ai"
                            Layout.fillWidth: true
                            Layout.margins: 16
                            spacing: 8
                            Rectangle {
                                objectName: "agentScope"
                                Layout.fillWidth: true
                                implicitHeight: 34
                                radius: 6; color: Theme.accentSoft
                                RowLayout {
                                    anchors.fill: parent; anchors.leftMargin: 9; anchors.rightMargin: 7
                                    Text { Layout.fillWidth: true; text: "修改范围 · " + window.agentSelectionName; elide: Text.ElideRight; color: Theme.accent; font.family: Theme.fontFamily; font.pixelSize: 11; font.weight: Font.Medium }
                                    ActionButton { visible: app.scene3d.selectedNodeId.length > 0 || app.selectedObjectId.length > 0; text: "清除选择"; iconName: "x"; iconOnly: true; flat: true; implicitWidth: 24; implicitHeight: 24; onClicked: { app.scene3d.selectNode(""); app.selectSceneObject("") } }
                                }
                            }
                            Text { text: "发送时固定选区 · r" + app.project.revision; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                            Item {
                                Layout.fillWidth: true
                                implicitHeight: agentPresets.implicitHeight
                                Flow {
                                    id: agentPresets; width: parent.width; spacing: 4
                                    Repeater {
                                        model: [{label: "生成桌子", prompt: "生成一张 1200 × 700 × 740 mm 的桌子"},
                                            {label: "整桌加长", prompt: "把整桌加长到 1400 mm"},
                                            {label: "板面文字", prompt: "在选中的板面加文字‘MAKE ROOM’"},
                                            {label: "板式盒", prompt: "生成一个 180 × 180 × 90 mm 的板式盒"}]
                                        ActionButton {
                                            required property var modelData
                                            text: modelData.label; compact: true; implicitHeight: 28
                                            onClicked: { app.agent.draft = modelData.prompt; agentPrompt.forceActiveFocus() }
                                        }
                                    }
                                }
                            }
                            ActionButton {
                                visible: !app.agentSettings.configured
                                text: app.agentSettings.connectionConfigured ? "选择 AI 模型" : "先设置 AI 模型"; iconName: "settings-2"; flat: true
                                Layout.fillWidth: true
                                onClicked: { window.settingsOpen = true; agentSettingsDialog.begin() }
                            }
                            Rectangle {
                                objectName: "agentPendingImage"
                                visible: !!app.agent.imageAttachment.url
                                Layout.fillWidth: true
                                implicitHeight: 64
                                radius: 8
                                color: Theme.surfaceRaised
                                border.color: Theme.border
                                RowLayout {
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    spacing: 8
                                    Image {
                                        objectName: "agentImagePreview"
                                        Layout.preferredWidth: 48
                                        Layout.preferredHeight: 48
                                        source: app.agent.imageAttachment.url || ""
                                        sourceSize.width: 96
                                        sourceSize.height: 96
                                        fillMode: Image.PreserveAspectFit
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: app.agent.imageAttachment.name || ""
                                        textFormat: Text.PlainText
                                        elide: Text.ElideMiddle
                                        color: Theme.textMuted
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 10
                                    }
                                    ActionButton {
                                        objectName: "agentRemoveImage"
                                        text: "移除图片"; iconName: "x"; iconOnly: true
                                        enabled: app.agent.state !== "running"
                                        hoverTip: text
                                        onClicked: app.agent.clearImage()
                                    }
                                }
                            }
                            Connections {
                                target: app.agent
                                function onDraftChanged() {
                                    if (agentPrompt.text !== app.agent.draft) agentPrompt.text = app.agent.draft
                                }
                            }
                            Rectangle {
                                objectName: "agentPendingReference"
                                visible: !!app.agent.reference.id
                                Layout.fillWidth: true
                                implicitHeight: 48
                                radius: 6; color: Theme.surfaceRaised
                                RowLayout {
                                    anchors.fill: parent; anchors.margins: 8
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2
                                        Text { text: "引用 · " + (app.agent.reference.source || ""); color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10 }
                                        Text { Layout.fillWidth: true; text: app.agent.reference.summary || ""; textFormat: Text.PlainText; elide: Text.ElideRight; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 11 }
                                    }
                                    ActionButton { objectName: "cancelAgentReference"; text: "取消引用"; iconName: "x"; iconOnly: true; hoverTip: text; implicitWidth: 28; implicitHeight: 28; onClicked: app.agent.clearReference() }
                                }
                            }
                            TextArea {
                                id: agentPrompt
                                objectName: "agentPrompt"
                                text: app.agent.draft
                                onTextChanged: if (!window.restoringContext) app.agent.draft = text
                                enabled: app.agent.state !== "running"
                                Layout.fillWidth: true
                                implicitHeight: 72
                                placeholderText: "继续修改这份工程…"
                                wrapMode: TextEdit.Wrap
                                color: Theme.text
                                placeholderTextColor: Theme.textMuted
                                font.family: Theme.fontFamily
                                font.pixelSize: 12
                                padding: 10
                                Keys.priority: Keys.BeforeItem
                                Keys.onPressed: function(event) {
                                    if (event.key !== Qt.Key_Return && event.key !== Qt.Key_Enter) return
                                    if (event.modifiers & Qt.ShiftModifier) return
                                    if (inputMethodComposing) { event.accepted = false; return }
                                    event.accepted = true
                                    if (!event.isAutoRepeat && window.editingEnabled && app.agent.state !== "running")
                                        window.submitAgent(agentPrompt)
                                }
                                background: Rectangle { radius: 10; color: Theme.background; border.color: agentPrompt.activeFocus ? Theme.accent : Theme.border }
                            }
                            Text {
                                Layout.fillWidth: true
                                visible: text.length > 0
                                text: app.agentSettings.modelsStatus
                                wrapMode: Text.WordWrap; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                ActionButton {
                                    objectName: "agentAttachImage"
                                    text: "添加图片"; iconName: "image-plus"; iconOnly: true
                                    enabled: window.editingEnabled && app.agent.state !== "running" && app.agent.imageSupport
                                    hoverTip: "添加图片，填写要求后发送"
                                    onClicked: agentImageDialog.begin()
                                }
                                StudioComboBox {
                                    id: chatModel
                                    objectName: "agentChatModel"
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 50
                                    implicitHeight: 30
                                    font.pixelSize: 11
                                    model: {
                                        const available = app.agentSettings.models.slice()
                                        const selected = app.agentSettings.model
                                        if (selected && available.indexOf(selected) < 0) available.unshift(selected)
                                        return available
                                    }
                                    currentIndex: model.indexOf(app.agentSettings.model)
                                    displayText: currentIndex < 0 ? "选择模型" : currentText
                                    Accessible.name: "当前 AI 模型"
                                    onActivated: {
                                        if (!app.agentSettings.selectModel(currentText)) app.showToast(app.agentSettings.status)
                                        currentIndex = Qt.binding(function() { return chatModel.model.indexOf(app.agentSettings.model) })
                                    }
                                }
                                ActionButton {
                                    objectName: "agentChatRefreshModels"
                                    text: "刷新模型"; iconName: "refresh-cw"; iconOnly: true; flat: true; implicitWidth: 28; implicitHeight: 28
                                    enabled: app.agentSettings.connectionConfigured && !app.agentSettings.modelsLoading
                                    onClicked: app.agentSettings.fetchModels(app.agentSettings.baseUrl, app.agentSettings.apiKey)
                                }
                                ActionButton {
                                    objectName: "agentSend"
                                    text: app.agent.state === "running" ? "停止" : "发送"
                                    iconName: app.agent.state === "running" ? "" : "arrow-up"
                                    iconOnly: app.agent.state !== "running"
                                    accent: true
                                    compact: true
                                    enabled: (window.editingEnabled && agentPrompt.text.trim().length > 0) || app.agent.state === "running"
                                    onClicked: app.agent.state === "running" ? app.agent.cancel() : submitAgent(agentPrompt)
                                }
                            }
                        }
                    }
                }

                }

                Rectangle {
                    id: canvasRegion
                    objectName: "workspaceViewportRegion"
                    Layout.fillWidth: true
                    Layout.minimumWidth: assistantHost.visible ? 320 : 0
                    Layout.fillHeight: true
                    color: Theme.background

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0

                        Rectangle {
                            id: canvasFrame
                            objectName: "workspaceViewportFrame"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 12
                            color: Theme.canvas
                            border.color: Theme.border
                            clip: true

                            SceneViewport {
                                id: sceneViewport
                                objectName: "workspaceSceneViewport"
                                anchors.fill: parent
                                visible: window.show3dViewport
                                session: app.scene3d
                                editable: window.editingEnabled
                                backgroundColor: Theme.background
                                accentColor: Theme.accent
                                foregroundColor: Theme.text
                                darkMode: Theme.dark
                            }
                            RowLayout {
                                objectName: "sceneViewToolbar"
                                visible: window.has3dScene && !window.surfaceEditing
                                anchors.top: parent.top
                                anchors.topMargin: window.tableLayout ? canvas.y + 12 : 12
                                anchors.horizontalCenter: window.tableLayout ? canvas.horizontalCenter : parent.horizontalCenter
                                z: 5
                                ActionButton { objectName: "sceneOrbitTool"; visible: !app.scene3d.hasFurniture; text: "旋转视角"; iconName: "orbit"; iconOnly: true; hoverTip: text; selected: !sceneViewport.moveMode; onClicked: sceneViewport.moveMode = false }
                                ActionButton { objectName: "sceneMoveTool"; visible: !app.scene3d.hasFurniture; text: "移动模型"; iconName: "move-3d"; iconOnly: true; hoverTip: text; selected: sceneViewport.moveMode; enabled: window.editingEnabled; onClicked: sceneViewport.moveMode = true }
                                ActionButton { text: "撤销"; iconName: "undo-2"; iconOnly: true; enabled: window.editingEnabled && app.project.canUndo; onClicked: app.project.undo() }
                                ActionButton { text: "重做"; iconName: "redo-2"; iconOnly: true; enabled: window.editingEnabled && app.project.canRedo; onClicked: app.project.redo() }
                                ActionButton { visible: !app.scene3d.hasFurniture; text: "整体"; selected: !app.scene3d.selectedNodeId; compact: true; onClicked: app.scene3d.selectNode("") }
                                Repeater {
                                    model: app.scene3d.hasFurniture ? [{ mode: "whole", label: "整体" }, { mode: "explode", label: "爆炸" }, { mode: "layout", label: "切割排版" }, { mode: "assembly", label: "装配" }] : []
                                    ActionButton {
                                        required property var modelData
                                        objectName: "furnitureView-" + modelData.mode
                                        text: modelData.label
                                        selected: app.scene3d.viewMode === modelData.mode
                                        compact: true
                                        onClicked: {
                                            app.scene3d.viewMode = modelData.mode
                                            window.inspectorTab = modelData.mode === "layout" ? "process" : "edit"
                                            if (modelData.mode === "layout" && !app.scene3d.selectedLayoutObjectId) {
                                                const role = app.scene3d.furnitureKind === "finger-joint-box" ? "bottom" : "top"
                                                const part = app.project.sceneObjects.find(function(object) { return object.extensions?.derivedFrom === "furniture-part" && object.extensions?.furnitureRole === role })
                                                if (part) app.scene3d.selectLayoutObject(part.id)
                                            }
                                            sceneViewport.fit()
                                        }
                                    }
                                }
                                ActionButton { visible: window.show3dViewport; text: "适应视口"; compact: true; onClicked: sceneViewport.fit() }
                                ActionButton { visible: app.scene3d.hasPoints || app.scene3d.canSampleMesh; text: "玻璃体"; iconName: "box"; compact: true; selected: sceneViewport.showMaterial; onClicked: sceneViewport.showMaterial = !sceneViewport.showMaterial }
                            }
                            RowLayout {
                                visible: window.show3dViewport && app.scene3d.hasFurniture && app.scene3d.viewMode === "explode"
                                anchors.bottom: parent.bottom
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottomMargin: 24
                                width: Math.min(300, parent.width - 40)
                                Text { text: "拆解"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                                Slider { objectName: "furnitureExplosion"; Layout.fillWidth: true; from: 0; to: 1; value: app.scene3d.explosion; onMoved: app.scene3d.explosion = value; Accessible.name: "爆炸分离程度" }
                                Text { text: Math.round(app.scene3d.explosion * 100) + "%"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                            }
                            RowLayout {
                                visible: window.show3dViewport && app.scene3d.hasFurniture && app.scene3d.viewMode === "assembly"
                                anchors.bottom: parent.bottom
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottomMargin: 24
                                ActionButton { text: "上一步装配"; iconName: "chevron-down"; iconRotation: 90; iconOnly: true; enabled: app.scene3d.assemblyStep > 0; onClicked: --app.scene3d.assemblyStep }
                                Text { text: (app.scene3d.assemblyStep + 1) + " / " + app.scene3d.assemblySteps.length + " · " + app.scene3d.assemblySteps[app.scene3d.assemblyStep]; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12 }
                                ActionButton { text: "下一步装配"; iconName: "chevron-down"; iconRotation: -90; iconOnly: true; enabled: app.scene3d.assemblyStep < app.scene3d.assemblySteps.length - 1; onClicked: ++app.scene3d.assemblyStep }
                            }
                            RowLayout {
                                visible: window.has3dScene && app.scene3d.previewState === "ready"
                                anchors.bottom: parent.bottom
                                anchors.bottomMargin: 52
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: Math.min(380, parent.width - 32)
                                z: 5
                                ActionButton { objectName: "engravePlay"; text: app.scene3d.playing ? "暂停" : "播放"; compact: true; onClicked: app.scene3d.playing = !app.scene3d.playing }
                                Slider { objectName: "engraveProgress"; Layout.fillWidth: true; from: 0; to: 1; value: app.scene3d.pointProgress; onMoved: { app.scene3d.playing = false; app.scene3d.pointProgress = value } Accessible.name: "点序预览位置" }
                                Text { text: Math.round(app.scene3d.pointProgress * 100) + "%"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                            }
                            RowLayout {
                                visible: window.show3dViewport
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                anchors.margins: 12
                                z: 5
                                ActionButton { text: "等轴"; compact: true; onClicked: sceneViewport.setView("iso") }
                                ActionButton { text: "正视"; compact: true; onClicked: sceneViewport.setView("front") }
                                ActionButton { text: "俯视"; compact: true; onClicked: sceneViewport.setView("top") }
                            }
                            Text {
                                visible: window.show3dViewport && (sceneViewport.status || app.scene3d.loading || app.scene3d.error)
                                anchors.centerIn: parent
                                width: parent.width - 60
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.WordWrap
                                text: app.scene3d.error || (app.scene3d.loading ? "正在加载模型…" : sceneViewport.status)
                                font.family: Theme.fontFamily
                                font.pixelSize: 12
                                color: Theme.textMuted
                            }

                            BatchCanvas {
                                id: canvas
                                visible: !window.show3dViewport
                                objectName: "workspaceCanvas"
                                anchors.fill: parent
                                anchors.leftMargin: 24
                                anchors.rightMargin: 0
                                anchors.topMargin: 20
                                anchors.bottomMargin: 0
                                materialRects: window.surfaceEditing ? [] : app.layout.materialRects
                                layoutLocked: app.layout.locked
                                editingEnabled: window.editingEnabled && !window.show3dViewport
                                canvasColor: Theme.canvas
                                previewSegments: app.process.previewSegments
                                previewRasterRows: app.process.previewRasterRows
                                sceneObjects: window.surfaceEditing ? app.scene3d.surfaceObjects : app.project.sceneObjects
                                workspaceWidthMm: window.surfaceEditing ? window.surfaceBounds.max[0] - window.surfaceBounds.min[0] : app.project.sceneCanvas.width || 400
                                workspaceHeightMm: window.surfaceEditing ? window.surfaceBounds.max[1] - window.surfaceBounds.min[1] : app.project.sceneCanvas.height || 280
                                workspaceMinMm: window.surfaceEditing ? Qt.point(window.surfaceBounds.min[0], window.surfaceBounds.min[1]) : Qt.point(0,0)
                                selectedObjectId: window.tableLayout ? app.scene3d.selectedLayoutObjectId : app.selectedObjectId
                                z: 2
                                Accessible.name: "毫米工作区画布"
                                onMaterialMoveCommitted: function(index, dxMm, dyMm) { app.layout.moveMaterial(index, dxMm, dyMm) }
                                onObjectSelected: function(objectId) { app.selectSceneObject(objectId); if (window.tableLayout) app.scene3d.selectLayoutObject(objectId); if (objectId && !window.tableLayout) window.inspectorTab = "edit" }
                                onObjectMoveCommitted: function(objectId, dxMm, dyMm) { app.moveSceneObject(objectId, dxMm, dyMm) }
                                onObjectTransformCommitted: function(objectId, transform) { app.setSceneObjectTransform(objectId, transform) }
                                onTextEditRequested: function(objectId) { inlineEditor.begin(objectId) }
                            }

                            Item {
                                visible: window.tableLayout && app.process.state === "ready" && app.process.plan.process === "router2.5d"
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottom: parent.bottom
                                anchors.bottomMargin: 20
                                width: Math.min(parent.width - 64, 480)
                                height: routerPlayback.implicitHeight
                                z: 4
                                Rectangle { anchors.fill: parent; anchors.margins: -10; color: Theme.surface; radius: 8; border.color: Theme.border }
                                ColumnLayout {
                                    id: routerPlayback
                                    anchors.fill: parent
                                    spacing: 4
                                    RowLayout {
                                        Layout.fillWidth: true
                                        ActionButton { objectName: "routerPlay"; text: app.process.playing ? "暂停" : "播放"; compact: true; onClicked: app.process.playing = !app.process.playing }
                                        Slider { objectName: "routerProgress"; Layout.fillWidth: true; from: 0; to: 1; value: app.process.previewProgress; onMoved: { app.process.playing = false; app.process.previewProgress = value } Accessible.name: "整板刀路预览位置" }
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: "软件顺序预览 · " + (app.process.routerPass.passNumber || 0) + "/" + (app.process.routerPass.passCount || 0)
                                            + " · 深度 " + Number(app.process.routerPass.depthMm || 0).toFixed(1) + " mm"
                                            + (app.process.routerPass.tabLimited ? " · 连接桥限深 " + Number(app.process.routerPass.tabTopDepthMm).toFixed(1) + " mm" : "")
                                        color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap
                                    }
                                }
                            }

                            InlineTextEditor {
                                id: inlineEditor
                                visible: window.editing2d && inlineEditor.editing
                                controller: app
                                canvas: canvas
                                editable: window.editingEnabled && window.editing2d
                                z: 10
                            }

                            Image {
                                x: canvas.x + canvas.workspaceOriginX
                                y: canvas.y + canvas.workspaceOriginY
                                width: canvas.workspaceWidthMm * canvas.workspaceScale
                                height: canvas.workspaceHeightMm * canvas.workspaceScale
                                z: 1
                                visible: !window.has3dScene && referencePhotoVisible && app.layout.photoAvailable && source !== ""
                                source: app.layout.photoSource
                                fillMode: Image.Stretch
                                opacity: 0.42
                                cache: false
                                asynchronous: true
                            }

                            Item {
                                objectName: "canvasToolsOverlay"
                                anchors.fill: canvas
                                visible: window.editing2d
                                z: 20
                                CanvasToolbar {
                                    visible: window.editing2d
                                    objectName: "canvasToolbar"
                                    id: floatingCanvasToolbar
                                    anchors.top: parent.top
                                    anchors.topMargin: 12
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    width: Math.min(implicitWidth, availableWidth)
                                    controller: app
                                    surfaceMode: window.surfaceEditing
                                    geometry: canvas.selectionGeometry
                                    editable: window.editingEnabled
                                    photoVisible: window.referencePhotoVisible
                                    availableWidth: Math.max(0, parent.width - 24)
                                    proportionalScaling: canvas.proportionalScaling
                                    onPhotoVisibilityRequested: window.referencePhotoVisible = !window.referencePhotoVisible
                                    onPropertiesRequested: window.inspectorTab = "edit"
                                    onPatternRequested: window.openPatternPicker()
                                    onProportionalScalingRequested: canvas.proportionalScaling = !canvas.proportionalScaling
                                    onCenterRequested: app.moveSceneObject(app.selectedObjectId,
                                        canvas.workspaceMinMm.x + canvas.workspaceWidthMm / 2 - canvas.selectionGeometry.centerXMm,
                                        canvas.workspaceMinMm.y + canvas.workspaceHeightMm / 2 - canvas.selectionGeometry.centerYMm)
                                    onDeleteRequested: {
                                        window.pendingConfirmation = "deleteObject"
                                        confirmationDialog.open()
                                    }
                                }

                                RowLayout {
                                    visible: window.surfaceEditing
                                    anchors.top: floatingCanvasToolbar.bottom
                                    anchors.topMargin: 8
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.leftMargin: 12
                                    anchors.rightMargin: 12
                                    ActionButton { objectName: "returnFromSurface"; text: "返回三维"; iconName: "arrow-left"; compact: true; enabled: !app.project.busy; onClicked: { app.beginProcessEdit(); app.scene3d.endSurfaceEdit() } }
                                    Text { text: app.scene3d.surfaceName + " · " + app.scene3d.surfaceLabel; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; Layout.fillWidth: true; elide: Text.ElideRight }
                                    Text { text: app.scene3d.surfaceScopeLabel; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                                }
                            }

                            CanvasRuler {
                                objectName: "workspaceHorizontalRuler"
                                visible: !window.show3dViewport
                                x: canvas.x
                                y: 0
                                width: canvas.width
                                height: 20
                                workspaceScale: canvas.workspaceScale
                                workspaceOrigin: canvas.workspaceOriginX
                                workspaceLengthMm: canvas.workspaceWidthMm
                                workspaceMinMm: canvas.workspaceMinMm.x
                                z: 4
                            }
                            CanvasRuler {
                                objectName: "workspaceVerticalRuler"
                                visible: !window.show3dViewport
                                x: 0
                                y: canvas.y
                                width: 24
                                height: canvas.height
                                vertical: true
                                workspaceScale: canvas.workspaceScale
                                workspaceOrigin: canvas.workspaceOriginY
                                workspaceLengthMm: canvas.workspaceHeightMm
                                workspaceMinMm: canvas.workspaceMinMm.y
                                z: 4
                            }
                            Rectangle {
                                visible: !window.show3dViewport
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
                                    text: window.surfaceEditing ? app.scene3d.surfaceName + " · " + app.scene3d.surfaceLabel + " · mm" : app.layout.photoAvailable ? app.layout.photoLabel
                                        : canvas.workspaceWidthMm + " × " + canvas.workspaceHeightMm + " mm 工作区"
                                    color: app.layout.calibrationValid ? Theme.success : Theme.textMuted
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 9
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.leftMargin: 13
                            Layout.rightMargin: 13
                            Layout.preferredHeight: 24
                            Text { text: app.project.statusMessage; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 9; elide: Text.ElideRight; Layout.fillWidth: true }
                            Text { text: app.workflowStatus; color: app.workflowBusy ? Theme.warning : Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 9 }
                        }
                    }
                }

                Rectangle {
                    id: inspector
                    objectName: "workspaceInspector"
                    Layout.preferredWidth: 236
                    Layout.minimumWidth: 236
                    Layout.maximumWidth: 236
                    Layout.fillHeight: true
                    color: Theme.surface
                    clip: true
                    Rectangle { anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.left: parent.left; width: 1; color: Theme.border; z: 2 }

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0
                        TabBar {
                            id: inspectorTabs
                            objectName: "inspectorTabs"
                            Layout.fillWidth: true
                            Layout.leftMargin: 14
                            Layout.rightMargin: 14
                            implicitHeight: 43
                            Layout.minimumHeight: 43
                            Layout.maximumHeight: 43
                            spacing: 0
                            currentIndex: window.inspectorTab === "process" ? 1 : 0
                            onCurrentIndexChanged: window.inspectorTab = currentIndex === 1 ? "process" : "edit"
                            background: Item {}
                            Repeater {
                                model: ["编辑", "加工"]
                                TabButton {
                                    id: inspectorTabButton
                                    required property string modelData
                                    required property int index
                                    objectName: index === 0 ? "editTab" : "processTab"
                                    text: modelData
                                    implicitHeight: 43
                                    padding: 9
                                    contentItem: Text {
                                        text: inspectorTabButton.text
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 12
                                        color: inspectorTabButton.checked ? Theme.accent : Theme.textMuted
                                        horizontalAlignment: Text.AlignHCenter
                                        verticalAlignment: Text.AlignVCenter
                                    }
                                    background: Rectangle {
                                        color: inspectorTabButton.hovered ? Theme.surfaceRaised : "transparent"
                                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 2; color: inspectorTabButton.checked ? Theme.accent : "transparent" }
                                        border.color: inspectorTabButton.visualFocus ? Theme.focusRing : "transparent"
                                    }
                                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                                }
                            }
                        }
                        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.border }
                        ObjectInspector {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            visible: window.inspectorTab === "edit" && window.editing2d
                            controller: app
                            onImportModelRequested: modelDialog.open()
                            selectedObject: window.selectedObject
                            editable: window.editingEnabled
                            readOnly: !window.camEditable
                            dimensions: window.selectedDimensions
                            onDeleteRequested: { window.pendingConfirmation = "deleteObject"; confirmationDialog.open() }
                        }
                        ProcessInspector {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            visible: window.inspectorTab === "process" && window.editing2d
                            surfaceMode: window.surfaceEditing
                            controller: app
                            selectedObject: window.selectedObject
                            editable: window.editingEnabled
                            onEditRequested: window.inspectorTab = "edit"
                        }
                        SceneInspector {
                            id: sceneInspector
                            objectName: "sceneInspector"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            visible: window.has3dScene && !window.surfaceEditing && window.inspectorTab === "edit"
                            controller: app
                            editable: window.editingEnabled
                            onImportModelRequested: modelDialog.open()
                            onDeleteNodeRequested: {
                                window.pendingNodeTarget = ({id: app.scene3d.selectedNodeId,
                                    revision: app.scene3d.revision, root: app.project.projectRoot})
                                window.pendingConfirmation = "delete3dNode"
                                confirmationDialog.open()
                            }
                        }
                        SceneProcessInspector {
                            id: sceneProcessInspector
                            visible: window.has3dScene && !window.surfaceEditing && window.inspectorTab === "process"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            controller: app
                            editable: window.editingEnabled
                            layoutGeometry: window.tableLayout ? canvas.selectionGeometry : ({})
                            onEditRequested: window.inspectorTab = "edit"
                            onExportPlanRequested: engravePlanDialog.open()
                        }
                    }
                }
                Item {
                    id: assistantHost
                    objectName: "assistantHost"
                    visible: secondaryPanel === "ai"
                    Layout.preferredWidth: visible ? assistantDivider.effectiveWidth : 0
                    Layout.minimumWidth: Layout.preferredWidth
                    Layout.maximumWidth: Layout.preferredWidth
                    Layout.fillHeight: true
                }
            }

            AssistantDivider {
                id: assistantDivider
                objectName: "assistantDivider"
                visible: secondaryPanel === "ai"
                x: assistantHost.x - width / 2
                height: parent.height
                z: 25
                preferredWidth: app.assistantWidth
                maximumWidth: Math.max(0, Math.min(560, workspaceView.width - rail.width - inspector.width
                    - (shapePanelSlot.visible ? shapePanelSlot.width : 0) - 320))
                onWidthCommitted: function(value) { app.assistantWidth = value }
                onVisibleChanged: if (!visible) cancelResize()
            }

            Rectangle {
                id: floatingPanel
                objectName: "floatingToolMenu"
                visible: floatingMenu !== ""
                x: rail.width - 1
                y: Math.max(5, Math.min(workspaceView.height - height - 8, floatingMenuY))
                width: 190
                implicitHeight: floatingContent.implicitHeight + 20
                radius: 11
                color: Theme.surface
                border.color: Theme.border
                z: 30

                HoverHandler {
                    id: floatingHover
                    objectName: "floatingMenuHover"
                    onHoveredChanged: hovered ? floatingCloseTimer.stop() : closeFloatingMenuSoon()
                }

                ColumnLayout {
                    id: floatingContent
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 10
                    spacing: 7
                    Text { text: floatingMenu === "image" ? "图片" : "文字"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.DemiBold }
                    ActionButton {
                        objectName: "imageMenuPatternEntry"
                        visible: floatingMenu === "image"
                        text: "添加图案"
                        iconName: "shapes"
                        compact: true
                        Layout.fillWidth: true
                        enabled: window.editingEnabled
                        onClicked: window.openPatternPicker()
                    }
                    ActionButton {
                        visible: floatingMenu === "image"
                        text: "导入图片   " + shortcutLabel("I", true)
                        compact: true
                        Layout.fillWidth: true
                        enabled: window.editingEnabled
                        onClicked: { imageDialog.open(); closeFloatingMenu() }
                    }
                    Text {
                        visible: floatingMenu === "image"
                        text: "支持 PNG、JPEG 或 WebP 图片。"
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
                        enabled: window.editingEnabled
                        onClicked: { app.createText(); closeFloatingMenu() }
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
                Button {
                    id: modelSettingsEntry
                    objectName: "agentSettingsEntry"
                    Layout.fillWidth: true
                    implicitHeight: 48
                    padding: 12
                    Accessible.name: "AI 模型设置"
                    contentItem: RowLayout {
                        spacing: 12
                        Text { text: "AI 模型"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 13 }
                        Item { Layout.fillWidth: true }
                        Text { text: app.agentSettings.configured ? "已配置" : app.agentSettings.connectionConfigured ? "待选模型" : "未配置"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 12 }
                        StudioIcon { name: "chevron-right"; width: 16; height: 16; color: Theme.textMuted }
                    }
                    background: Rectangle { radius: 12; color: modelSettingsEntry.hovered ? Theme.surfaceHover : Theme.surfaceRaised }
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                    onClicked: agentSettingsDialog.begin()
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
