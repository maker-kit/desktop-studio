pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Cavo.Studio

ColumnLayout {
    id: root
    required property AppController controller
    required property bool editable
    property var layoutGeometry: ({})
    readonly property var session: controller.scene3d
    readonly property var layoutAudit: !controller.project.busy && session.revision === controller.project.revision ? session.furnitureLayoutAudit : ({})
    readonly property var layoutIssues: (layoutAudit.diagnostics || []).filter(function(issue) { return issue.severity !== "info" })
    function layoutIssueText(issue) {
        const names = (issue.partIds || []).map(function(id) {
            const part = (layoutAudit.parts || []).find(function(value) { return value.partId === id })
            const object = controller.project.sceneObjects.find(function(value) { return part && value.id === part.layoutObjectId })
            return object ? object.name : "板件"
        }).join("、")
        if (issue.code === "layout-sheet-overflow") return names + "超出板材边界"
        if (issue.code === "layout-part-overlap") return names + "发生重叠"
        if (issue.code === "layout-gap-below-requested") return names + "的间距不足（" + Number(issue.valueMm).toFixed(1) + " mm）"
        return "排版检查未通过，请检查板件位置"
    }
    readonly property var layoutObject: controller.project.sceneObjects.find(function(object) { return object.id === session.selectedLayoutObjectId }) || ({})
    readonly property var layoutPosition: {
        const t = layoutObject.transform
        if (!t || t.length !== 6 || layoutGeometry.objectId !== layoutObject.id) return []
        return [t[0] * layoutGeometry.localX + t[2] * layoutGeometry.localY + t[4],
                t[1] * layoutGeometry.localX + t[3] * layoutGeometry.localY + t[5]]
    }
    readonly property bool ready: session.previewState === "ready"
    readonly property bool box: session.furnitureKind === "finger-joint-box"
    readonly property bool panelReady: box && controller.process.state === "ready" && !!controller.process.plan.panelProcess
    readonly property bool routerReady: session.hasFurniture && controller.process.state === "ready" && controller.process.plan.process === "router2.5d"
    readonly property bool routerGenerating: session.furnitureKind === "single-sheet-table" && controller.process.state === "generating"
    readonly property bool panelGenerating: box && controller.process.state === "generating"
    readonly property bool generating: session.previewState === "generating" || routerGenerating || panelGenerating
    property bool routerAttempted: false
    property real routerTool: 6
    property real routerStep: 3
    function viewState() { return {tool: routerTool, step: routerStep, attempted: routerAttempted} }
    function restoreViewState(state) { routerTool = state.tool || 6; routerStep = state.step || 3; routerAttempted = !!state.attempted }
    signal editRequested()
    signal exportPlanRequested()
    signal restartPreparationRequested()
    spacing: 0

    StudioScrollView {
        id: scroll
        Layout.fillWidth: true
        Layout.fillHeight: true
        contentWidth: availableWidth
        ColumnLayout {
            width: scroll.availableWidth - 28
            x: 14
            spacing: 14
            Item { Layout.preferredHeight: 2 }
            RowLayout {
                StudioIcon { name: "box"; color: Theme.accent; width: 24; height: 24 }
                ColumnLayout {
                    Text { text: root.session.hasPoints ? "玻璃内雕" : root.box ? "指接板式盒" : root.session.hasFurniture ? "单板榫卯桌" : "三维模型"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.Medium }
                    Text {
                        objectName: "sceneDeviceConnection"
                        text: root.controller.device.connectionState === "connected"
                            ? "设备已连接" + (root.controller.device.simulated ? " · 模拟设备" : "")
                            : root.controller.device.statusLabel
                        color: root.controller.device.connectionState === "connected" ? Theme.success : Theme.textMuted
                        font.family: Theme.fontFamily; font.pixelSize: 11
                        Layout.fillWidth: true; wrapMode: Text.WordWrap
                    }
                }
            }
            Text { visible: root.session.hasPoints || root.session.canSampleMesh; text: "透明玻璃 · " + root.session.materialSize.join(" × ") + " mm"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; Layout.fillWidth: true; wrapMode: Text.WordWrap }
            Text { visible: root.session.hasPoints || root.session.canSampleMesh; Layout.fillWidth: true; text: root.session.canSampleMesh ? "材料参数为采样草稿，生成候选点后随工程保存。" : root.session.canPersistPointSetup ? root.session.pointSetupPersistent ? "尺寸与留距随工程保存，可撤销修改。" : "修改留距或生成预览后，材料设置将随工程保存。" : "尺寸与留距仅用于本次预览；当前 SDK 不支持保存。"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
            Rectangle { Layout.fillWidth: true; height: 1; color: Theme.border }
            Text { objectName: "sceneDispatchAvailability"; visible: root.session.hasFurniture; Layout.fillWidth: true; text: root.box ? "孔槽 → 板件外轮廓 · 支持模拟设备切割，准备完成后确认启动。" : "孔槽 → 零件外轮廓 · 先内部，后外部。整板刀路仅供软件几何预览，尚无可下发的设备作业。"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
            ColumnLayout {
                visible: root.session.hasFurniture && root.session.viewMode === "layout"
                Layout.fillWidth: true
                spacing: 10
                Text { Layout.fillWidth: true; text: (root.layoutObject.name || "选择板件") + " · 位置 mm"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; wrapMode: Text.WordWrap }
                Repeater {
                    model: ["X", "Y"]
                    RowLayout {
                        id: placement
                        required property int index
                        required property string modelData
                        Layout.fillWidth: true
                        Text { text: placement.modelData; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; Layout.preferredWidth: 20 }
                        StudioField {
                            id: positionField
                            objectName: "furnitureLayout" + placement.modelData
                            contextController: root.controller
                            property string editId: ""
                            property string editRoot: ""
                            property double editRevision: 0
                            property bool pendingEdit: false
                            Layout.fillWidth: true
                            enabled: root.editable && root.layoutPosition.length === 2
                            text: root.layoutPosition.length === 2 ? String(root.layoutPosition[placement.index]) : ""
                            validator: DoubleValidator { locale: "C" }
                            onActiveFocusChanged: if (activeFocus) {
                                editId = root.layoutObject.id || ""
                                editRoot = root.controller.project.projectRoot
                                editRevision = root.controller.project.revision
                                pendingEdit = false
                            }
                            onTextEdited: pendingEdit = true
                            onEditingFinished: {
                                if (!editContextCurrent) return
                                if (pendingEdit && enabled && acceptableInput && editId === root.layoutObject.id
                                        && editRoot === root.controller.project.projectRoot && editRevision === root.controller.project.revision) {
                                    const delta = Number(text) - root.layoutPosition[placement.index]
                                    if (delta !== 0) root.controller.moveSceneObject(editId, placement.index === 0 ? delta : 0, placement.index === 1 ? delta : 0)
                                }
                                pendingEdit = false
                                text = Qt.binding(function() { return root.layoutPosition.length === 2 ? String(root.layoutPosition[placement.index]) : "" })
                            }
                        }
                    }
                }
                Text { Layout.fillWidth: true; text: "板材左上角原点 · mm。可点选并拖动板件。"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
                ColumnLayout {
                    visible: root.session.furnitureKind === "single-sheet-table" && root.session.viewMode === "layout"
                    Layout.fillWidth: true
                    spacing: 10
                    Text { text: "加工参数"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.Medium }
                    Text { Layout.fillWidth: true; text: (root.layoutAudit.sheetBoundsMm ? "板材 · " + (root.layoutAudit.sheetBoundsMm.max[0] - root.layoutAudit.sheetBoundsMm.min[0]) + " × " + (root.layoutAudit.sheetBoundsMm.max[1] - root.layoutAudit.sheetBoundsMm.min[1]) + " × " : "板厚 ") + root.session.furnitureParams.materialThicknessMm + " mm"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 10
                        Repeater {
                            model: ["铣刀直径 · mm", "每层深度 · mm"]
                            ColumnLayout {
                                id: routerFieldRow
                                required property int index
                                required property string modelData
                                Layout.fillWidth: true
                                Text { text: routerFieldRow.modelData; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                                StudioField {
                                    objectName: routerFieldRow.index === 0 ? "routerToolDiameter" : "routerStepDown"
                                    contextController: root.controller
                                    property string editRoot: ""
                                    property double editRevision: 0
                                    property bool pendingEdit: false
                                    Layout.fillWidth: true
                                    enabled: root.editable && !root.routerReady && !root.routerGenerating
                                    text: String(routerFieldRow.index === 0 ? root.routerTool : root.routerStep)
                                    validator: DoubleValidator { bottom: 1; top: routerFieldRow.index === 0 ? 8 : 5; locale: "C" }
                                    onActiveFocusChanged: if (activeFocus) {
                                        editRoot = root.controller.project.projectRoot
                                        editRevision = root.session.revision
                                        pendingEdit = false
                                    }
                                    onTextEdited: pendingEdit = true
                                    onEditingFinished: {
                                        if (!editContextCurrent) return
                                        if (pendingEdit && acceptableInput && enabled && editRoot === root.controller.project.projectRoot && editRevision === root.session.revision) {
                                            if (routerFieldRow.index === 0) root.routerTool = Number(text)
                                            else root.routerStep = Number(text)
                                        }
                                        pendingEdit = false
                                        text = Qt.binding(function() { return String(routerFieldRow.index === 0 ? root.routerTool : root.routerStep) })
                                    }
                                }
                            }
                        }
                    }
                    Text { objectName: "routerPreviewStatus"; visible: root.routerAttempted || root.routerReady || root.routerGenerating || root.controller.process.stale; Layout.fillWidth: true; text: root.routerReady ? "整板软件几何预览 · 尚无可下发的设备作业" : root.routerGenerating ? "正在生成整板刀路…" : root.controller.process.statusLabel; color: root.routerReady ? Theme.success : Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    StudioIcon { name: root.layoutIssues.length ? "x" : root.layoutAudit.schemaVersion ? "check" : "info"; color: layoutCheck.color; implicitWidth: 14; implicitHeight: 14; Layout.alignment: Qt.AlignTop }
                    Text {
                        id: layoutCheck
                        objectName: "furnitureLayoutCheck"
                        Layout.fillWidth: true
                        text: root.controller.project.busy ? "正在更新排版检查…"
                            : !root.layoutAudit.schemaVersion ? "重新生成板件后可检查排版。"
                            : root.layoutIssues.length ? root.layoutIssues.map(root.layoutIssueText).join("\n")
                            : (root.layoutAudit.parts || []).length + " 件均在板材内，未重叠且留有加工间距"
                        color: root.layoutIssues.length ? Theme.danger : root.layoutAudit.schemaVersion ? Theme.success : Theme.textMuted
                        font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap
                        Accessible.role: Accessible.StaticText
                    }
                }
                Text {
                    visible: !!root.layoutAudit.schemaVersion
                    Layout.fillWidth: true
                    text: "最小板件间距 " + Number(root.layoutAudit.minimumObservedGapMm).toFixed(1) + " mm · 距板材边缘 " + Number(root.layoutAudit.minimumSheetEdgeGapMm).toFixed(1) + " mm"
                    color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap
                }
            }
            Text { visible: root.session.hasPoints || root.session.canSampleMesh; text: "内雕预览设置"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.Medium }
            Text { visible: root.session.hasPoints || root.session.canSampleMesh; text: "边缘留距 · mm"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
            StudioField {
                id: marginField
                contextController: root.controller
                property string editId: ""
                property string editRoot: ""
                property double editRevision: 0
                property bool pendingEdit: false
                objectName: "engraveMargin"
                visible: root.session.hasPoints || root.session.canSampleMesh
                Layout.fillWidth: true
                enabled: !root.session.previewLocked && !root.controller.project.busy && (root.session.canPersistPointSetup || root.session.canSampleMesh)
                text: String(root.session.margin)
                validator: DoubleValidator { bottom: 0; locale: "C" }
                onActiveFocusChanged: if (activeFocus) {
                    editId = root.session.selectedNodeId
                    editRoot = root.controller.project.projectRoot
                    editRevision = root.session.revision
                    pendingEdit = false
                }
                onTextEdited: pendingEdit = true
                onEditingFinished: {
                    if (!editContextCurrent) return
                    if (pendingEdit && acceptableInput && enabled && editId === root.session.selectedNodeId && editRoot === root.controller.project.projectRoot && editRevision === root.session.revision)
                        root.session.margin = Number(text)
                    pendingEdit = false
                    text = Qt.binding(function() { return String(root.session.margin) })
                }
            }
            Text { visible: root.session.canSampleMesh; text: "点间距示意 · mm"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
            StudioField {
                objectName: "engraveSpacing"
                contextController: root.controller
                property string editId: ""
                property string editRoot: ""
                property double editRevision: 0
                property bool pendingEdit: false
                visible: root.session.canSampleMesh
                Layout.fillWidth: true
                enabled: !root.session.previewLocked && !root.controller.project.busy
                text: String(root.session.targetSpacing)
                validator: DoubleValidator { bottom: 0.2; top: 2; locale: "C" }
                onActiveFocusChanged: if (activeFocus) {
                    editId = root.session.selectedNodeId
                    editRoot = root.controller.project.projectRoot
                    editRevision = root.session.revision
                    pendingEdit = false
                }
                onTextEdited: pendingEdit = true
                onEditingFinished: {
                    if (!editContextCurrent) return
                    if (pendingEdit && acceptableInput && enabled && editId === root.session.selectedNodeId
                            && editRoot === root.controller.project.projectRoot && editRevision === root.session.revision)
                        root.session.targetSpacing = Number(text)
                    pendingEdit = false
                    text = Qt.binding(function() { return String(root.session.targetSpacing) })
                }
            }
            Text {
                objectName: "pointPreviewAvailability"
                visible: !root.session.hasFurniture || root.session.hasPoints
                Layout.fillWidth: true
                text: root.session.hasPoints ? root.ready ? "全部点已通过材料边界检查" : "生成预览时检查全部点与材料留距。"
                    : root.session.canSampleMesh ? "仅生成模型表面的候选点，不填充内部体积；越过材料留距时整项失败。" : "请选择一个网格模型或内雕点集。"
                color: root.ready ? Theme.success : Theme.textMuted
                font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap
            }
            GridLayout {
                visible: root.ready
                columns: 2
                Layout.fillWidth: true
                rowSpacing: 12
                Text { text: "预览点数"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                Text { text: root.session.pointPlan.pointCount || ""; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 11; Layout.alignment: Qt.AlignRight }
                Text { text: "点序"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                Text { text: "源文件顺序"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 11; Layout.alignment: Qt.AlignRight }
                Text { text: "来源版本"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                Text { text: "r" + (root.session.pointPlan.sourceRevision || ""); color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 11; Layout.alignment: Qt.AlignRight }
            }
            RowLayout {
                visible: root.ready
                Layout.fillWidth: true
                ActionButton { text: "显示剖切"; selected: root.session.sliceEnabled; compact: true; onClicked: root.session.sliceEnabled = !root.session.sliceEnabled }
                Item { Layout.fillWidth: true }
                Text { text: root.session.sliceHeight.toFixed(1) + " mm"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
            }
            Slider { objectName: "engraveSlice"; visible: root.ready && root.session.sliceEnabled; Layout.fillWidth: true; from: root.session.materialBounds.min[2]; to: root.session.materialBounds.max[2]; value: root.session.sliceHeight; onMoved: root.session.sliceHeight = value; Accessible.name: "剖切高度" }
            Text { visible: root.ready; Layout.fillWidth: true; text: "软件点序预览 · 当前场景暂不支持设备加工"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
            Text { visible: !!root.session.error; Layout.fillWidth: true; text: root.session.error; color: Theme.danger; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
            JobProgressCard {
                controller: root.controller
                Layout.fillWidth: true
                visible: root.box && (root.controller.jobPreparationSteps.length > 0 || !["none", "empty", "unknown"].includes(root.controller.device.jobPhase))
            }
        }
    }
    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.border }
    ColumnLayout {
        Layout.fillWidth: true
        Layout.margins: 14
        ActionButton {
            objectName: "engraveReturnEdit"
            visible: !root.session.hasFurniture && root.session.previewLocked
            text: root.generating ? "取消生成" : "返回编辑"
            iconName: "arrow-left"
            Layout.fillWidth: true
            onClicked: { root.session.returnToPointEditing(); root.editRequested() }
        }
        ActionButton {
            objectName: "generateEngravePreview"
            visible: !root.session.hasFurniture && !root.session.previewLocked
            text: "生成内雕预览"
            iconName: "scan-line"
            accent: true
            Layout.fillWidth: true
            enabled: (root.session.hasPoints || root.session.canSampleMesh) && !root.controller.project.busy
            onClicked: root.session.generatePointPreview()
        }
        ActionButton {
            objectName: "routerReturnEdit"
            enabled: !root.controller.workflowBusy
            visible: root.session.hasFurniture && (root.routerReady || root.routerGenerating || root.panelReady || root.panelGenerating)
            text: root.routerGenerating || root.panelGenerating ? "取消生成" : "返回编辑"
            iconName: "arrow-left"
            Layout.fillWidth: true
            onClicked: root.controller.cancelFurniturePreview()
        }
        ActionButton {
            objectName: "exportEngravePlan"
            visible: root.ready || root.routerReady
            text: "导出预览计划"
            iconName: "scan-line"
            hoverTip: root.routerReady ? "导出整板软件几何计划，不能下发设备。" : "计划引用源工程的点资产，仅供软件预览。"
            accent: true
            Layout.fillWidth: true
            enabled: !root.controller.project.busy
            onClicked: root.exportPlanRequested()
        }
        ActionButton {
            objectName: "generateRouterPreview"
            visible: root.session.furnitureKind === "single-sheet-table" && root.session.viewMode === "layout" && !root.routerReady && !root.routerGenerating
            text: "生成切割预览"
            iconName: "scan-line"
            accent: true
            Layout.fillWidth: true
            enabled: root.editable && !!root.layoutAudit.schemaVersion && root.layoutIssues.length === 0
            onClicked: { root.routerAttempted = true; root.controller.generateFurniturePreview(root.routerTool, root.routerStep) }
        }
        Text {
            objectName: "panelJobStatus"
            visible: root.box && (root.panelReady || root.panelGenerating || root.controller.process.stale)
            Layout.fillWidth: true
            text: root.panelReady ? "虚拟切割作业已生成" : root.controller.process.statusLabel
            color: root.panelReady ? Theme.success : Theme.textMuted
            font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap
        }
        ActionButton {
            objectName: "generatePanelJob"
            visible: root.box && root.session.viewMode === "layout" && !root.panelReady && !root.panelGenerating
            text: "生成虚拟切割作业"
            iconName: "scan-line"
            accent: true
            Layout.fillWidth: true
            enabled: root.editable && !root.controller.workflowBusy && !!root.session.furnitureParams.virtualLaserCut && !!root.layoutAudit.schemaVersion && root.layoutIssues.length === 0
            onClicked: root.controller.generatePanelPreview()
        }
        JobExecutionActions {
            controller: root.controller
            visible: root.box
            Layout.fillWidth: true
            canPrepare: root.box && !!root.session.furnitureParams.virtualLaserCut && !!root.layoutAudit.schemaVersion && root.layoutIssues.length === 0
            onRestartPreparationRequested: root.restartPreparationRequested()
        }
        BusyIndicator { visible: root.generating; running: visible; Layout.alignment: Qt.AlignHCenter; implicitWidth: 28; implicitHeight: 28 }
    }
}
