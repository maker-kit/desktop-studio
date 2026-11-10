import QtQuick
import Cavo.Studio

InlineTextInput {
    id: root
    objectName: "inlineTextInput"
    required property AppController controller
    project: controller.project
    x: canvas ? canvas.x : 0
    y: canvas ? canvas.y : 0
    width: canvas ? canvas.width : 0
    height: canvas ? canvas.height : 0
    visible: editing
    caretColor: Theme.accent
    selectionColor: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.25)

    Text {
        visible: root.errorMessage.length > 0
        x: Math.max(8, Math.min(root.width - implicitWidth - 8, root.cursorRectangle.x))
        y: root.cursorRectangle.y + root.cursorRectangle.height + 8
        text: root.errorMessage
        color: Theme.danger
        font.family: Theme.fontFamily
        font.pixelSize: 11
    }
}
