import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: root
    property bool geometryOnlyAvailable: false
    property bool targetValid: true
    property string targetInvalidMessage: "工程或选区已变化，请重新选择模型。"
    readonly property string importMode: mode.currentIndex === 1 ? "geometryOnly" : "strict"
    signal importRequested(string mode)
    modal: true
    title: "导入三维模型"
    width: Math.min(420, parent.width - 48)
    anchors.centerIn: parent
    padding: 20
    font.family: Theme.fontFamily
    font.pixelSize: 12
    onOpened: mode.currentIndex = 0
    background: Rectangle { color: Theme.surface; border.color: Theme.border; radius: 14 }
    header: Label {
        text: root.title
        padding: 20
        bottomPadding: 0
        color: Theme.text
        font.family: Theme.fontFamily
        font.pixelSize: 15
        font.weight: Font.DemiBold
    }
    contentItem: ColumnLayout {
        spacing: 12
        StudioComboBox {
            id: mode
            objectName: "modelImportMode"
            Layout.fillWidth: true
            model: root.geometryOnlyAvailable ? ["严格导入", "仅导入几何"] : ["严格导入"]
            Accessible.name: "模型导入方式"
        }
        Text {
            objectName: "modelImportModeDescription"
            Layout.fillWidth: true
            text: root.importMode === "geometryOnly"
                  ? "保留模型几何、层级和原始文件；材质、纹理等外观信息不会导入，显示效果可能与原模型不同。动画、骨骼及不支持的扩展仍无法导入。"
                  : "按支持的模型格式严格检查；遇到不支持的内容时停止导入。"
            color: root.importMode === "geometryOnly" ? Theme.warning : Theme.textMuted
            font.family: Theme.fontFamily
            font.pixelSize: 12
            wrapMode: Text.WordWrap
        }
        Text {
            visible: !root.targetValid
            Layout.fillWidth: true
            text: root.targetInvalidMessage
            color: Theme.danger
            font.family: Theme.fontFamily
            font.pixelSize: 12
            wrapMode: Text.WordWrap
        }
        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            ActionButton { text: "取消"; compact: true; onClicked: root.reject() }
            ActionButton {
                objectName: "confirmModelImport"
                text: "导入"
                compact: true
                accent: true
                enabled: root.targetValid
                onClicked: { root.importRequested(root.importMode); root.accept() }
            }
        }
    }
}
