import QtQuick
import Cavo.Studio

Item {
    id: root
    required property var project
    x: -10000
    y: -10000

    Component {
        id: artworkView
        Rectangle {
            id: capture
            required property var objects
            required property var captureId
            required property string outputPath
            color: "#F1F3F6"
            readonly property real aspect: Math.max(0.01, art.artworkBounds.width) / Math.max(0.01, art.artworkBounds.height)
            width: aspect >= 1 ? 960 : Math.max(64, Math.round(960 * aspect))
            height: aspect >= 1 ? Math.max(64, Math.round(960 / aspect)) : 960
            BatchCanvas {
                id: art
                anchors.fill: parent
                artworkOnly: true
                editingEnabled: false
                sceneObjects: capture.objects
            }
            function render() {
                const accepted = grabToImage(function(result) {
                    root.project.completeCoverCapture(capture.captureId, result.saveToFile(capture.outputPath))
                    capture.destroy()
                }, Qt.size(width, height))
                if (!accepted) {
                    root.project.completeCoverCapture(capture.captureId, false)
                    destroy()
                }
            }
        }
    }

    Connections {
        target: root.project
        function onCoverCaptureRequested(captureId, objects, outputPath) {
            const item = artworkView.createObject(root, { captureId: captureId, objects: objects, outputPath: outputPath })
            if (!item) {
                root.project.completeCoverCapture(captureId, false)
                return
            }
            Qt.callLater(function() { item.render() })
        }
    }
}
