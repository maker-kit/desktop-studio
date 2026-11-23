import QtQuick

Item {
    id: ruler
    property bool vertical: false
    property bool trailing: false
    property real workspaceScale: 1
    property real workspaceOrigin: 0
    property real workspaceLengthMm: 0
    property real workspaceMinMm: 0
    readonly property real stepMm: Math.pow(10, Math.ceil(Math.log10(16 / Math.max(0.000001, workspaceScale))))
    readonly property int tickCount: Math.floor(workspaceLengthMm / stepMm) + 1
    clip: true

    Repeater {
        model: ruler.tickCount
        delegate: Item {
            required property int index
            readonly property real valueMm: ruler.workspaceMinMm + index * ruler.stepMm
            x: ruler.vertical ? 0 : ruler.workspaceOrigin + valueMm * ruler.workspaceScale
            y: ruler.vertical ? ruler.workspaceOrigin + valueMm * ruler.workspaceScale : 0
            width: ruler.vertical ? ruler.width : 1
            height: ruler.vertical ? 1 : ruler.height

            Rectangle {
                x: ruler.vertical
                   ? (ruler.trailing ? 0 : parent.width - width)
                   : 0
                y: ruler.vertical
                   ? 0
                   : (ruler.trailing ? 0 : parent.height - height)
                width: ruler.vertical ? (index % 4 === 0 ? 8 : 4) : 1
                height: ruler.vertical ? 1 : (index % 4 === 0 ? 8 : 4)
                color: Theme.ruler
                opacity: index % 4 === 0 ? 0.9 : 0.55
            }

            Text {
                visible: index % 4 === 0
                text: valueMm
                color: Theme.ruler
                font.family: Theme.fontFamily
                font.pixelSize: 8
                x: ruler.vertical
                   ? (ruler.trailing ? 4 : 2)
                   : 3
                y: ruler.vertical
                   ? 2
                   : (ruler.trailing ? 9 : parent.height - height - 9)
            }
        }
    }
}
