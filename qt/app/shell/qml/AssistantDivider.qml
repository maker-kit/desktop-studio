import QtQuick
import Cavo.Studio

Item {
    id: divider
    property real preferredWidth: 320
    property real maximumWidth: 560
    readonly property real minimumWidth: Math.min(280, maximumWidth)
    readonly property real effectiveWidth: Math.max(minimumWidth, Math.min(maximumWidth, resizing ? previewWidth : preferredWidth))
    property bool resizing: false
    property real previewWidth: 320
    property real startWidth: 320
    property real startX: 0
    signal widthCommitted(real value)
    width: 7
    activeFocusOnTab: true
    Accessible.role: Accessible.Separator
    Accessible.name: "调整 AI 助手宽度"
    Accessible.description: "当前 " + Math.round(effectiveWidth) + " 像素；左右键调整，双击恢复默认"

    function bounded(value) { return Math.max(minimumWidth, Math.min(maximumWidth, value)) }
    function beginResize(sceneX) {
        startWidth = effectiveWidth
        startX = sceneX
        previewWidth = startWidth
        resizing = true
    }
    function updateResize(sceneX) { if (resizing) previewWidth = bounded(startWidth + startX - sceneX) }
    function finishResize() {
        if (!resizing) return
        widthCommitted(effectiveWidth)
        resizing = false
    }
    function cancelResize() { resizing = false }
    function resetWidth() { resizing = false; widthCommitted(bounded(320)) }
    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_Escape && resizing) { cancelResize(); event.accepted = true; return }
        if (resizing) return
        const values = {}
        values[Qt.Key_Left] = effectiveWidth + 16
        values[Qt.Key_Right] = effectiveWidth - 16
        values[Qt.Key_Home] = minimumWidth
        values[Qt.Key_End] = maximumWidth
        if (values[event.key] !== undefined) { widthCommitted(bounded(values[event.key])); event.accepted = true }
    }
    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        height: parent.height; width: 2
        color: Theme.accent
        opacity: pointer.containsMouse || divider.activeFocus || divider.resizing ? 0.65 : 0
    }
    MouseArea {
        id: pointer
        objectName: "assistantDividerPointer"
        anchors.fill: parent
        hoverEnabled: true
        preventStealing: true
        cursorShape: Qt.SplitHCursor
        acceptedButtons: Qt.LeftButton
        onPressed: function(mouse) { divider.forceActiveFocus(); divider.beginResize(mapToItem(null, mouse.x, mouse.y).x) }
        onPositionChanged: function(mouse) { if (pressed) divider.updateResize(mapToItem(null, mouse.x, mouse.y).x) }
        onReleased: divider.finishResize()
        onCanceled: divider.cancelResize()
        onDoubleClicked: divider.resetWidth()
    }
}
