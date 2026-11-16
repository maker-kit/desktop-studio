pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Cavo.Studio

StudioScrollView {
    id: root
    required property AppController controller
    required property bool editable
    signal importModelRequested()
    signal deleteNodeRequested()
    readonly property var session: controller.scene3d
    readonly property var matrix: session.selectedTransform
    readonly property var modelAngles: session.selectedModelRotation
    readonly property var modelCenter: session.selectedModelCenter
    readonly property var position: modelCenter.length === 3 ? modelCenter : matrix.length === 16 ? matrix.slice(12,15) : []
    readonly property bool pointSelected: session.nodes.some(function(node) { return node.id === session.selectedNodeId && node.kind === "pointSet" })
    property bool glassTarget: false
    property real glassScrollY: 0
    property real modelScrollY: 0
    readonly property bool modelTargetShown: !(session.hasPoints || session.canSampleMesh) || !glassTarget
    readonly property bool materialTargetAvailable: pointSelected || session.canSampleMesh || !session.selectedNodeId
    contentWidth: availableWidth
    function selectGlassTarget(value) {
        if (glassTarget === value) return
        if (glassTarget) glassScrollY = contentItem.contentY
        else modelScrollY = contentItem.contentY
        glassTarget = value
        const generation = controller.activationGeneration
        Qt.callLater(function() {
            if (generation === controller.activationGeneration)
                root.contentItem.contentY = root.glassTarget ? root.glassScrollY : root.modelScrollY
        })
    }
    function viewState() {
        return { glassTarget: glassTarget, glassY: glassTarget ? contentItem.contentY : glassScrollY,
            modelY: glassTarget ? modelScrollY : contentItem.contentY }
    }
    function restoreViewState(state) {
        glassTarget = !!state.glassTarget
        glassScrollY = state.glassY || 0
        modelScrollY = state.modelY || 0
        contentItem.contentY = glassTarget ? glassScrollY : modelScrollY
    }
    Connections {
        target: root.session
        function onSelectionChanged() { root.selectGlassTarget(false) }
    }
    function applyPosition(field) {
        if (!field.pendingEdit) return
        field.pendingEdit = false
        if (editable && field.acceptableInput && matrix.length === 16
                && field.editId === session.selectedNodeId && field.editRoot === controller.project.projectRoot) {
            const coordinates = root.position.slice()
            coordinates[field.axis] = Number(field.text)
            if (modelCenter.length === 3)
                session.setModelCenter(field.editId,field.editRevision,coordinates[0],coordinates[1],coordinates[2])
            else session.setNodePosition(field.editId,field.editRevision,coordinates[0],coordinates[1],coordinates[2])
        }
        field.text = Qt.binding(function() { return root.position.length === 3 ? String(root.position[field.axis]) : "" })
    }
    component PositionField: StudioField {
        contextController: root.controller
        id: field
        required property int axis
        property string editId: ""
        property string editRoot: ""
        property double editRevision: 0
        property bool pendingEdit: false
        Layout.fillWidth: true
        enabled: root.editable
        text: root.position.length === 3 ? String(root.position[axis]) : ""
        validator: DoubleValidator { locale: "C" }
        onActiveFocusChanged: if (activeFocus) {
            editId = root.session.selectedNodeId
            editRevision = root.session.revision
            editRoot = root.controller.project.projectRoot
            pendingEdit = false
        }
        onTextEdited: pendingEdit = true
        onEditingFinished: if (editContextCurrent) root.applyPosition(field)
    }
    component RotationField: StudioField {
        contextController: root.controller
        id: field
        required property int axis
        property string editId: ""
        property string editRoot: ""
        property double editRevision: 0
        property bool pendingEdit: false
        Layout.fillWidth: true
        enabled: root.editable
        text: root.modelAngles.length === 3 ? Number(root.modelAngles[axis]).toFixed(2) : ""
        validator: DoubleValidator { bottom: -180; top: 180; locale: "C" }
        onActiveFocusChanged: if (activeFocus) {
            editId = root.session.selectedNodeId
            editRoot = root.controller.project.projectRoot
            editRevision = root.session.revision
            pendingEdit = false
        }
        onTextEdited: pendingEdit = true
        onEditingFinished: {
            if (!editContextCurrent) return
            if (pendingEdit && acceptableInput && enabled && root.modelAngles.length === 3
                    && editId === root.session.selectedNodeId && editRoot === root.controller.project.projectRoot) {
                const angles = root.modelAngles.slice()
                angles[axis] = Number(text)
                root.session.setModelRotation(editId,editRevision,angles[0],angles[1],angles[2])
            }
            pendingEdit = false
            text = Qt.binding(function() { return root.modelAngles.length === 3 ? Number(root.modelAngles[field.axis]).toFixed(2) : "" })
        }
    }
    ColumnLayout {
        width: root.availableWidth - 28
        x: 14
        spacing: 12
        Item { Layout.preferredHeight: 2 }
        FurnitureInspector { visible: root.session.hasFurniture; Layout.fillWidth: true; controller: root.controller; editable: root.editable }
        Button {
            id: glassButton
            objectName: "sceneGlassTarget"
            visible: (root.session.hasPoints || root.session.canSampleMesh)
            Layout.fillWidth: true
            implicitHeight: 42
            padding: 8
            hoverEnabled: true
            text: "玻璃体"
            contentItem: RowLayout {
                spacing: 9
                StudioIcon { name: "box"; color: root.glassTarget ? Theme.accent : Theme.text }
                Text { text: glassButton.text; Layout.fillWidth: true; font.family: Theme.fontFamily; font.pixelSize: 12; color: root.glassTarget ? Theme.accent : Theme.text }
                Text { text: "参考"; font.family: Theme.fontFamily; font.pixelSize: 10; color: Theme.textMuted }
            }
            background: Rectangle { radius: 7; color: root.glassTarget ? Theme.accentSoft : glassButton.hovered ? Theme.surfaceRaised : "transparent"; border.color: glassButton.visualFocus ? Theme.focusRing : "transparent" }
            HoverHandler { cursorShape: Qt.PointingHandCursor }
            Accessible.name: text
            Accessible.checkable: true
            Accessible.checked: root.glassTarget
            onClicked: root.selectGlassTarget(true)
        }
        Repeater {
            model: root.session.nodes
            Button {
                id: nodeButton
                required property var modelData
                objectName: "sceneNode-" + modelData.id
                Layout.fillWidth: true
                implicitHeight: (root.session.hasPoints || root.session.canSampleMesh) ? 42 : 32
                text: modelData.name || modelData.id
                readonly property bool selected: root.modelTargetShown && root.session.selectedNodeId === modelData.id
                leftPadding: 8 + Math.min(8, modelData.depth) * 12
                rightPadding: 8
                hoverEnabled: true
                contentItem: RowLayout {
                    spacing: 9
                    StudioIcon { visible: (root.session.hasPoints || root.session.canSampleMesh); name: nodeButton.modelData.kind === "pointSet" ? "trees" : "box"; color: nodeButton.selected ? Theme.accent : Theme.text }
                    Text {
                        text: nodeButton.text
                        Layout.fillWidth: true
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        font.weight: nodeButton.modelData.depth === 0 ? Font.Medium : Font.Normal
                        color: nodeButton.selected ? Theme.accent : Theme.text
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                    }
                    Text { visible: (root.session.hasPoints || root.session.canSampleMesh); text: "模型"; font.family: Theme.fontFamily; font.pixelSize: 10; color: Theme.textMuted }
                }
                background: Rectangle { radius: 7; color: nodeButton.selected ? Theme.accentSoft : nodeButton.hovered ? Theme.surfaceRaised : "transparent"; border.color: nodeButton.visualFocus ? Theme.focusRing : "transparent" }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                Accessible.name: text
                Accessible.checkable: true
                Accessible.checked: selected
                onClicked: { root.selectGlassTarget(false); root.session.selectNode(modelData.id) }
            }
        }
        BoxPanelInspector { visible: root.session.furnitureKind === "finger-joint-box" && root.session.selectedPanelRole === "front"; Layout.fillWidth: true; controller: root.controller; editable: root.editable }
        ActionButton { objectName: "editTopSurface"; visible: root.modelTargetShown && root.session.canEditSurface; text: root.session.furnitureKind === "finger-joint-box" ? "编辑前板外表面" : "编辑上表面"; iconName: "shapes"; compact: true; Layout.fillWidth: true; enabled: root.editable; onClicked: root.session.beginSurfaceEdit() }
        ActionButton { objectName: "importSceneModel"; text: "导入模型"; iconName: "plus"; compact: true; Layout.fillWidth: true; enabled: root.editable && !!root.controller.project.scene3dCapabilities.gltfImport; onClicked: root.importModelRequested() }
        Text {
            objectName: "modelImportWarnings"
            Layout.fillWidth: true
            visible: root.controller.project.gltfImportWarnings.length > 0
            text: "上次模型导入省略了部分外观信息：\n" + root.controller.project.gltfImportWarnings.map(function(warning) {
                const labels = {
                    "gltf-materials-omitted": "材质", "gltf-textures-omitted": "纹理",
                    "gltf-images-omitted": "图片", "gltf-normals-omitted": "原始法线",
                    "gltf-texture-coordinates-omitted": "纹理坐标",
                    "gltf-primitive-partitions-omitted": "图元分组",
                    "gltf-appearance-extensions-omitted": "外观扩展"
                }
                return (labels[warning.code] || "其他外观信息")
                    + (warning.count ? "（" + warning.count + "）" : "")
                    + (warning.extensionIds?.length ? "：" + warning.extensionIds.join("、") : "")
            }).join("\n")
            color: Theme.warning
            font.family: Theme.fontFamily
            font.pixelSize: 11
            wrapMode: Text.WrapAnywhere
        }
        ActionButton {
            objectName: "deleteSceneNode"
            text: "删除所选模型"
            compact: true
            Layout.fillWidth: true
            visible: !!root.controller.project.scene3dCapabilities.subtreeDeletion?.checkpointed
            enabled: root.editable && root.modelTargetShown && !!root.session.selectedNodeId && !root.session.previewLocked
            onClicked: root.deleteNodeRequested()
        }
        Text { visible: root.modelTargetShown && root.matrix.length === 16; text: root.modelCenter.length === 3 ? "中心位置 · mm" : "局部位置 · mm"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.Medium }
        GridLayout {
            visible: root.modelTargetShown && root.matrix.length === 16
            columns: 2
            Layout.fillWidth: true
            Text { text: "X"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
            PositionField { objectName: "nodePositionX"; axis: 0 }
            Text { text: "Y"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
            PositionField { objectName: "nodePositionY"; axis: 1 }
            Text { text: "Z"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
            PositionField { objectName: "nodePositionZ"; axis: 2 }
        }
        Text { visible: root.modelTargetShown && root.matrix.length === 16; Layout.fillWidth: true; text: root.modelCenter.length === 3 ? root.pointSelected ? "原点在玻璃底面中心，Z 向上。" : "工程坐标，Z 向上。" : "相对父级原点，Z 向上。"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
        Text { visible: root.modelTargetShown && root.session.selectedModelSize.length === 3; text: "尺寸 · mm"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.Medium }
        GridLayout {
            visible: root.modelTargetShown && root.session.selectedModelSize.length === 3
            columns: 2
            Layout.fillWidth: true
            Text { text: "宽 X"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
            StudioField {
                contextController: root.controller
                id: modelWidth
                objectName: "nodeModelWidth"
                property string editId: ""
                property string editRoot: ""
                property double editRevision: 0
                property bool pendingEdit: false
                Layout.fillWidth: true
                enabled: root.editable && root.session.selectedModelSize.length === 3 && root.session.selectedModelSize[0] > 0
                text: root.session.selectedModelSize.length === 3 ? String(root.session.selectedModelSize[0]) : ""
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
                    if (pendingEdit && acceptableInput && enabled && editId === root.session.selectedNodeId
                            && editRoot === root.controller.project.projectRoot)
                        root.session.setModelWidth(editId,editRevision,Number(text))
                    pendingEdit = false
                    text = Qt.binding(function() { return root.session.selectedModelSize.length === 3 ? String(root.session.selectedModelSize[0]) : "" })
                }
                Accessible.name: "模型宽度，按比例缩放"
            }
            Text { text: "深 Y"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
            StudioField {
                contextController: root.controller; objectName: "nodeModelDepth"; Layout.fillWidth: true; readOnly: true; text: root.session.selectedModelSize.length === 3 ? String(root.session.selectedModelSize[1]) : ""; Accessible.name: "模型深度" }
            Text { text: "高 Z"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
            StudioField {
                contextController: root.controller; objectName: "nodeModelHeight"; Layout.fillWidth: true; readOnly: true; text: root.session.selectedModelSize.length === 3 ? String(root.session.selectedModelSize[2]) : ""; Accessible.name: "模型高度" }
        }
        Text { visible: root.modelTargetShown && root.session.selectedModelSize.length === 3; text: "按比例缩放"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
        Text { visible: root.modelTargetShown && root.modelAngles.length === 3; text: "局部旋转 · °"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.Medium }
        GridLayout {
            visible: root.modelTargetShown && root.modelAngles.length === 3
            columns: 2
            Layout.fillWidth: true
            Text { text: "X"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
            RotationField { objectName: "nodeRotationX"; axis: 0 }
            Text { text: "Y"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
            RotationField { objectName: "nodeRotationY"; axis: 1 }
            Text { text: "Z"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
            RotationField { objectName: "nodeRotationZ"; axis: 2 }
        }
        ActionButton { objectName: "centerGlassModel"; visible: root.modelTargetShown && (root.session.hasPoints || root.session.canSampleMesh) && root.matrix.length === 16; text: "放到玻璃中心"; iconName: "align-center-horizontal"; compact: true; Layout.fillWidth: true; enabled: root.editable && (root.pointSelected || root.session.canSampleMesh); onClicked: root.session.centerSelectedInMaterial(root.session.revision) }
        Text { visible: (root.session.hasPoints || root.session.canSampleMesh) && root.glassTarget; text: "透明玻璃 · 长方体"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.Medium }
        Text { visible: (root.session.hasPoints || root.session.canSampleMesh) && root.glassTarget; Layout.fillWidth: true; text: !root.materialTargetAvailable ? "当前模型没有内雕材料设置，请选择点模型。" : root.session.canSampleMesh ? "材料尺寸为采样草稿，生成候选点后随工程保存。" : root.session.canPersistPointSetup ? root.session.pointSetupPersistent ? "尺寸与留距随工程保存，可撤销修改。" : "修改尺寸或生成预览后，材料设置将随工程保存。" : "当前 SDK 不支持保存材料设置，请更新 SDK。"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
        GridLayout {
            visible: (root.session.hasPoints || root.session.canSampleMesh) && root.glassTarget
            columns: 2
            Layout.fillWidth: true
            Repeater {
                model: ["宽 X", "深 Y", "高 Z"]
                RowLayout {
                    id: materialRow
                    required property int index
                    required property string modelData
                    Layout.columnSpan: 2
                    Layout.fillWidth: true
                    Text { text: materialRow.modelData; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; Layout.preferredWidth: 35 }
                    StudioField {
                        contextController: root.controller
                        id: materialField
                        property string editId: ""
                        property string editRoot: ""
                        property double editRevision: 0
                        property bool pendingEdit: false
                        objectName: "glassSize" + materialRow.index
                        Layout.fillWidth: true
                        enabled: root.editable && root.materialTargetAvailable && !root.session.previewLocked && (root.session.canPersistPointSetup || root.session.canSampleMesh)
                        text: root.materialTargetAvailable ? String(root.session.materialSize[materialRow.index]) : ""
                        validator: DoubleValidator { bottom: 0.01; top: 100000; locale: "C" }
                        onActiveFocusChanged: if (activeFocus) {
                            editId = root.session.selectedNodeId
                            editRoot = root.controller.project.projectRoot
                            editRevision = root.session.revision
                            pendingEdit = false
                        }
                        onTextEdited: pendingEdit = true
                        onEditingFinished: {
                            if (!editContextCurrent) return
                            if (pendingEdit && acceptableInput && enabled && editId === root.session.selectedNodeId && editRoot === root.controller.project.projectRoot && editRevision === root.session.revision) {
                                const sizes = root.session.materialSize.slice()
                                sizes[materialRow.index] = Number(text)
                                root.session.setMaterialSize(sizes[0], sizes[1], sizes[2])
                            }
                            pendingEdit = false
                            text = Qt.binding(function() { return root.materialTargetAvailable ? String(root.session.materialSize[materialRow.index]) : "" })
                        }
                    }
                }
            }
        }
        Text { visible: root.session.previewLocked; Layout.fillWidth: true; text: "预览中，返回编辑后修改。"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
        Text { Layout.fillWidth: true; visible: !!root.session.error; text: root.session.error; color: Theme.danger; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
    }
}
