import QtQuick
import QtQuick.Effects

Item {
    id: icon
    property string name: ""
    property color color: Theme.text

    Image {
        id: sourceImage
        anchors.fill: parent
        source: icon.name.length > 0
                ? Qt.resolvedUrl("../assets/icons/" + icon.name + ".svg") : ""
        sourceSize.width: width
        sourceSize.height: height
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
