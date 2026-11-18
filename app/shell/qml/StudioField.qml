import QtQuick
import QtQuick.Controls

TextField {
    id: control
    property var contextController: null
    property double editGeneration: -1
    readonly property bool editContextCurrent: !contextController || editGeneration === contextController.activationGeneration
    Connections {
        target: control
        function onActiveFocusChanged() {
            if (control.activeFocus && control.contextController)
                control.editGeneration = control.contextController.activationGeneration
        }
    }
    implicitHeight: 34
    leftPadding: 10
    rightPadding: 10
    color: Theme.text
    placeholderTextColor: Theme.textMuted
    selectionColor: Theme.selection
    selectedTextColor: Theme.selectionText
    font.family: Theme.fontFamily
    font.pixelSize: 12

    background: Rectangle {
        radius: 7
        color: control.enabled ? Theme.surfaceRaised : Qt.rgba(Theme.surfaceRaised.r, Theme.surfaceRaised.g, Theme.surfaceRaised.b, 0.55)
        border.color: control.activeFocus ? Theme.focusRing : Theme.border
        border.width: control.activeFocus ? 2 : 1
    }
}
