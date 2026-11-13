import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Cavo.Studio

Rectangle {
    id: root
    required property AppController controller
    property bool surfaceMode: false
    required property var geometry
    required property bool editable
    required property bool photoVisible
    required property real availableWidth
    required property bool proportionalScaling
    signal photoVisibilityRequested()
    signal propertiesRequested()
    signal centerRequested()
    signal deleteRequested()
    signal patternRequested()
    signal proportionalScalingRequested()
    readonly property bool expanded: availableWidth >= Math.max(740, dimensionsMetrics.advanceWidth + 360)
    readonly property bool hasSelection: !!controller.selectedObjectId
    implicitWidth: controls.implicitWidth + 12
    implicitHeight: 38
    radius: 10
    color: Theme.surface
    border.color: Theme.border

    function metric(value) { return hasSelection ? Number(value || 0).toFixed(1) : "—" }
    function dimensionsText() {
        return "X " + metric(geometry.objectX) + "   Y " + metric(geometry.objectY)
            + "   W " + metric(geometry.widthMm) + "   H " + metric(geometry.heightMm)
            + " mm   " + metric(geometry.rotation) + "°"
    }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        preventStealing: true
        onWheel: function(event) { event.accepted = true }
    }
    TextMetrics {
        id: dimensionsMetrics
        text: root.dimensionsText()
        font.family: Theme.fontFamily
        font.pixelSize: 10
    }
    RowLayout {
        id: controls
        anchors.centerIn: parent
        height: 30
        spacing: 8
        RowLayout {
            spacing: 2
            ActionButton { text: "选择"; iconName: "mouse-pointer-2"; iconOnly: true; selected: true; hoverTip: "选择" }
            ActionButton { text: "撤销"; iconName: "undo-2"; iconOnly: true; hoverTip: "撤销"; enabled: root.editable && root.controller.project.canUndo; onClicked: root.controller.project.undo() }
            ActionButton { text: "重做"; iconName: "redo-2"; iconOnly: true; hoverTip: "重做"; enabled: root.editable && root.controller.project.canRedo; onClicked: root.controller.project.redo() }
            ActionButton { objectName: "canvasObjectMenuButton"; text: "元素操作"; iconName: "ellipsis-vertical"; iconOnly: true; hoverTip: "元素操作"; onClicked: objectMenu.open() }
        }
        Rectangle { visible: !root.surfaceMode; Layout.preferredWidth: 1; Layout.preferredHeight: 18; color: Theme.border }
        RowLayout {
            visible: !root.surfaceMode
            spacing: 5
            objectName: "canvasCalibrationState"
            Rectangle { width: 5; height: 5; radius: 2.5; color: root.controller.layout.calibrationValid ? Theme.success : Theme.textMuted }
            Text { visible: root.expanded; text: root.controller.layout.calibrationValid ? "已校准" : "未校准"; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 10 }
            HoverHandler { id: calibrationHover }
            ToolTip {
                visible: calibrationHover.hovered
                delay: 420
                text: root.controller.layout.calibrationValid ? "设备照片 · 定位已校准" : "设备照片 · 定位未校准"
                background: Rectangle { color: "#11151B"; radius: 6 }
                contentItem: Text { text: root.controller.layout.calibrationValid ? "设备照片 · 定位已校准" : "设备照片 · 定位未校准"; color: "#FFFFFF"; font.family: Theme.fontFamily; font.pixelSize: 11 }
            }
        }
        Rectangle { Layout.preferredWidth: 1; Layout.preferredHeight: 18; color: Theme.border }
        Text {
            objectName: "canvasObjectMetrics"
            visible: root.expanded
            text: root.dimensionsText()
            color: Theme.textMuted
            font.family: Theme.fontFamily
            font.pixelSize: 10
        }
        ActionButton {
            objectName: "canvasCompactDimensions"
            visible: !root.expanded
            text: "位置 / 尺寸"
            compact: true
            flat: true
            implicitHeight: 30
            font.pixelSize: 11
            hoverTip: root.dimensionsText()
            onClicked: dimensionsPopover.open()
        }
        ActionButton {
            objectName: "canvasProportionLock"
            text: root.proportionalScaling ? "锁定宽高比例" : "自由缩放"
            iconName: "lock-keyhole"
            iconOnly: true
            selected: root.proportionalScaling
            hoverTip: root.proportionalScaling ? "锁定比例" : "自由缩放"
            enabled: root.editable
            checkable: true
            checked: root.proportionalScaling
            onClicked: root.proportionalScalingRequested()
        }
        Rectangle { Layout.preferredWidth: 1; Layout.preferredHeight: 18; color: Theme.border }
        RowLayout {
            spacing: 2
            ActionButton {
                objectName: "canvasPhotoVisibility"
                visible: root.expanded && !root.surfaceMode
                text: root.photoVisible ? "隐藏底图" : "显示底图"
                hoverTip: text
                iconName: "camera"
                iconOnly: true
                selected: root.photoVisible && root.controller.layout.photoAvailable
                enabled: root.controller.layout.photoAvailable
                onClicked: root.photoVisibilityRequested()
            }
            ActionButton {
                objectName: "canvasCenterObject"
                visible: root.expanded
                text: "居中对象"
                iconName: "align-center-horizontal"
                iconOnly: true
                hoverTip: text
                enabled: root.hasSelection && root.editable
                onClicked: root.centerRequested()
            }
            ActionButton { objectName: "canvasToolsMenuButton"; text: "更多画布工具"; iconName: "ellipsis"; iconOnly: true; hoverTip: "更多画布工具"; onClicked: toolsMenu.open() }
        }
    }
    component ToolbarMenu: Menu {
        implicitWidth: 200
        padding: 5
        font.family: Theme.fontFamily
        font.pixelSize: 12
        palette.text: Theme.text
        palette.buttonText: Theme.text
        palette.window: Theme.surface
        palette.highlight: Theme.accentSoft
        palette.highlightedText: Theme.accent
        palette.mid: Theme.border
        background: Rectangle { color: Theme.surface; radius: 8; border.color: Theme.border }
    }
    ToolbarMenu {
        id: objectMenu
        y: root.height + 4
        MenuItem { text: "添加文字"; enabled: root.editable; onTriggered: root.controller.createText() }
        MenuItem { objectName: "toolbarPatternEntry"; text: "添加图案"; enabled: root.editable; onTriggered: root.patternRequested() }
        MenuSeparator {}
        MenuItem { text: "编辑属性"; enabled: root.hasSelection; onTriggered: root.propertiesRequested() }
        MenuItem { text: "删除对象"; enabled: root.hasSelection && root.editable; onTriggered: root.deleteRequested() }
    }
    ToolbarMenu {
        id: toolsMenu
        x: root.width - width
        y: root.height + 4
        MenuItem { objectName: "toolbarPhotoVisibility"; visible: !root.surfaceMode; text: root.photoVisible ? "隐藏参考底图" : "显示参考底图"; enabled: root.controller.layout.photoAvailable; onTriggered: root.photoVisibilityRequested() }
        MenuItem { text: "居中对象"; enabled: root.hasSelection && root.editable; onTriggered: root.centerRequested() }
        MenuSeparator {}
        MenuItem {
            objectName: "toolbarCapturePhoto"
            visible: !root.surfaceMode
            text: "重新获取底板照片"
            enabled: root.editable && root.controller.device.connectionState === "connected"
                && root.controller.device.cameraAvailable && root.controller.assets.configured
            onTriggered: root.controller.capturePhoto()
        }
    }
    Popup {
        id: dimensionsPopover
        objectName: "canvasDimensionsPopover"
        width: 210
        x: (root.width - width) / 2
        y: root.height + 4
        padding: 12
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle { color: Theme.surface; radius: 8; border.color: Theme.border }
        contentItem: ColumnLayout {
            spacing: 8
            Repeater {
                model: [
                    { label: "位置 X", value: root.metric(root.geometry.objectX) + " mm" },
                    { label: "位置 Y", value: root.metric(root.geometry.objectY) + " mm" },
                    { label: "宽度 W", value: root.metric(root.geometry.widthMm) + " mm" },
                    { label: "高度 H", value: root.metric(root.geometry.heightMm) + " mm" },
                    { label: "旋转", value: root.metric(root.geometry.rotation) + "°" }
                ]
                RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    Text { text: parent.modelData.label; color: Theme.textMuted; font.family: Theme.fontFamily; font.pixelSize: 11 }
                    Item { Layout.fillWidth: true }
                    Text { text: parent.modelData.value; color: Theme.text; font.family: Theme.fontFamily; font.pixelSize: 11 }
                }
            }
            ActionButton {
                text: "编辑属性"
                compact: true
                Layout.fillWidth: true
                enabled: root.hasSelection
                onClicked: { dimensionsPopover.close(); root.propertiesRequested() }
            }
        }
    }
}
