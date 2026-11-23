pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Cavo.Studio

ColumnLayout {
    id: root
    required property AppController controller
    required property bool editable
    readonly property var session: controller.scene3d
    property string arrayId: ""
    property var draft: ({})
    property string sourceRoot: ""
    property string nodeId: ""
    property double sourceRevision: 0
    property string errorMessage: ""
    readonly property bool contextCurrent: sourceRoot === controller.project.projectRoot
        && nodeId === session.selectedNodeId && sourceRevision === controller.project.revision
    readonly property var options: session.frontHoleArrays.map(function(array, index) {
        return {label: "孔阵列 " + (index + 1), id: array.id}
    }).concat([{label: "新孔阵列", id: ""}])
    spacing: 10
    function refresh() {
        const existing = session.frontHoleArrays.find(function(array) { return array.id === arrayId }) || session.frontHoleArrays[0]
        loadArray(existing)
    }
    function loadArray(existing) {
        arrayId = existing ? existing.id : "front-holes-r" + controller.project.revision
        draft = Object.assign({id: arrayId, partRole: "front", rows: 2, columns: 4,
            holeDiameterMm: 5, rowSpacingMm: 20, columnSpacingMm: 20,
            originXMm: 40, originYMm: 40, edgeMarginMm: 10}, existing || {})
        sourceRoot = controller.project.projectRoot
        nodeId = session.selectedNodeId
        sourceRevision = controller.project.revision
        errorMessage = ""
    }
    function apply(remove) {
        const arrays = session.frontHoleArrays.filter(function(array) { return array.id !== arrayId })
        if (!remove) {
            const array = Object.assign({}, draft)
            for (const key of ["rows", "columns", "holeDiameterMm", "rowSpacingMm", "columnSpacingMm", "originXMm", "originYMm", "edgeMarginMm"])
                array[key] = Number(array[key])
            arrays.push(array)
        }
        if (!contextCurrent || !session.setFrontHoleArrays(nodeId, sourceRevision, arrays))
            errorMessage = "参数或选区已变化，请重新选择前板后重试"
    }
    Component.onCompleted: refresh()
    onVisibleChanged: if (visible) refresh()
    Connections {
        target: root.session
        function onSceneChanged() { root.refresh() }
        function onSelectionChanged() { root.arrayId = ""; root.refresh() }
    }
    Text { text: "前板孔阵列 · mm"; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.Medium }
    StudioComboBox {
        objectName: "frontHoleArrayChoice"
        Layout.fillWidth: true
        model: root.options
        textRole: "label"
        currentIndex: Math.max(0, root.options.findIndex(function(option) { return option.id === root.arrayId || (!option.id && !root.session.frontHoleArrays.some(function(array) { return array.id === root.arrayId })) }))
        enabled: root.editable
        onActivated: function(index) { root.loadArray(root.session.frontHoleArrays[index]) }
    }
    Repeater {
        model: [{key: "rows", label: "行数"}, {key: "columns", label: "列数"},
            {key: "holeDiameterMm", label: "孔径"}, {key: "rowSpacingMm", label: "行距"},
            {key: "columnSpacingMm", label: "列距"}, {key: "originXMm", label: "起点 X"},
            {key: "originYMm", label: "起点 Y"}, {key: "edgeMarginMm", label: "边缘留距"}]
        RowLayout {
            id: row
            required property var modelData
            Layout.fillWidth: true
            Text { text: row.modelData.label; Layout.preferredWidth: 54; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
            StudioField {
                objectName: "frontHole-" + row.modelData.key
                contextController: root.controller
                Layout.fillWidth: true
                enabled: root.editable
                text: String(root.draft[row.modelData.key] ?? "")
                validator: DoubleValidator {
                    bottom: row.modelData.key === "rows" || row.modelData.key === "columns" ? 1 : row.modelData.key.startsWith("origin") || row.modelData.key === "edgeMarginMm" ? 0 : 0.01
                    top: row.modelData.key === "rows" || row.modelData.key === "columns" ? 100 : 100000
                    decimals: row.modelData.key === "rows" || row.modelData.key === "columns" ? 0 : 3
                    locale: "C"
                }
                onTextEdited: {
                    const next = Object.assign({}, root.draft)
                    next[row.modelData.key] = text
                    root.draft = next
                    root.errorMessage = acceptableInput ? "" : "请输入有效数值"
                }
            }
        }
    }
    Text { Layout.fillWidth: true; text: "仅修改前板孔阵列；起点为首孔中心，坐标沿板件切割平面。"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
    Text { visible: root.errorMessage.length > 0; Layout.fillWidth: true; text: root.errorMessage; color: Theme.danger; font.family: Theme.fontFamily; font.pixelSize: 11; wrapMode: Text.WordWrap }
    RowLayout {
        Layout.fillWidth: true
        ActionButton { objectName: "applyFrontHoleArray"; Layout.fillWidth: true; text: "应用孔阵列"; accent: true; enabled: root.editable && root.contextCurrent && !root.errorMessage; onClicked: root.apply(false) }
        ActionButton { objectName: "removeFrontHoleArray"; text: "移除"; enabled: root.editable && root.contextCurrent && root.session.frontHoleArrays.some(function(array) { return array.id === root.arrayId }); onClicked: root.apply(true) }
    }
}
