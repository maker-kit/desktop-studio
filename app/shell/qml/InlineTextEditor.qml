import QtQuick
import QtQuick.Controls
import Cavo.Studio

Item {
    id: root
    required property AppController controller
    required property BatchCanvas canvas
    required property bool editable
    property string objectId: ""
    property string originalContent: ""
    readonly property bool editing: objectId.length > 0
    readonly property var object: {
        for (const entry of controller.project.sceneObjects)
            if (entry.id === objectId)
                return entry
        return null
    }
    readonly property var geometry: canvas.selectionGeometry
    visible: editing && !!object
    x: canvas.x + (geometry.x || 0)
    y: canvas.y + (geometry.y || 0)
    width: Math.max(160, geometry.width || 0)
    height: Math.max(44, input.implicitHeight)
    rotation: geometry.rotation || 0
    transformOrigin: Item.TopLeft

    function begin(id) {
        if (!editable)
            return
        controller.selectSceneObject(id)
        objectId = id
        if (!object || object.kind !== "text") {
            cancel()
            return
        }
        originalContent = object.content || ""
        input.text = originalContent
        input.forceActiveFocus()
        input.selectAll()
    }

    function finish() {
        if (!editing || input.inputMethodComposing)
            return
        const id = objectId
        const value = input.text
        const changed = value.trim().length > 0 && value !== originalContent
        objectId = ""
        if (changed && editable)
            controller.updateText(id, value)
        canvas.forceActiveFocus()
    }

    function cancel() {
        objectId = ""
        canvas.forceActiveFocus()
    }

    onEditableChanged: if (!editable && editing && !controller.project.busy) cancel()
    onObjectChanged: {
        if (editing && !object)
            cancel()
        if (object && object.fontSource)
            projectFont.source = object.fontSource
    }

    FontLoader { id: projectFont }

    TextField {
        id: input
        objectName: "inlineTextInput"
        width: parent.width
        padding: 5
        color: Theme.text
        selectionColor: Theme.accent
        selectedTextColor: Theme.accentForeground
        font.family: projectFont.status === FontLoader.Ready ? projectFont.name : Theme.fontFamily
        font.pixelSize: Math.max(12, Math.min(96, (root.object ? root.object.sizeMm : 12) * (root.geometry.scale || 1)))
        selectByMouse: true
        background: Rectangle { color: Theme.surface; border.color: Theme.accent; radius: 3 }
        onActiveFocusChanged: if (!activeFocus && root.editing) Qt.callLater(function() {
            if (!input.activeFocus && root.editing)
                root.finish()
        })
        Keys.onPressed: function(event) {
            if (inputMethodComposing) {
                if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                    event.accepted = true
                return
            }
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                root.finish()
                event.accepted = true
            } else if (event.key === Qt.Key_Escape) {
                root.cancel()
                event.accepted = true
            }
        }
    }
}
