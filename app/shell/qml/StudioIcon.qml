import QtQuick
import QtQuick.Effects

Item {
    id: icon
    property string name: ""
    property color color: Theme.text
    implicitWidth: 17
    implicitHeight: 17

    Image {
        id: sourceImage
        anchors.fill: parent
        source: icon.name.length > 0
                ? Qt.resolvedUrl("../assets/icons/" + icon.name + ".svg") : ""
        sourceSize.width: Math.ceil(width * Screen.devicePixelRatio)
        sourceSize.height: Math.ceil(height * Screen.devicePixelRatio)
        fillMode: Image.PreserveAspectFit
        visible: false
    }

    MultiEffect {
        anchors.fill: parent
        source: sourceImage
        colorization: 1
        colorizationColor: icon.color
    }
}
