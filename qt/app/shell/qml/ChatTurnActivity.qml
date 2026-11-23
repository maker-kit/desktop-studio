pragma ComponentBehavior: Bound
import QtQuick
import Cavo.Studio

Item {
    id: root
    property bool reduceMotion: Qt.styleHints.accessibility.motionPreference === Qt.MotionPreference.ReducedMotion
    readonly property bool animating: visible && !reduceMotion
    implicitHeight: 10
    Accessible.role: Accessible.StaticText
    Accessible.name: "Agent 正在处理"
    Row {
        x: (root.width - width) / 2
        y: (root.height - height) / 2
        spacing: 4
        Repeater {
            model: 3
            Rectangle {
                id: dot
                objectName: "agentTurnDot"
                required property int index
                width: 5; height: 5; radius: 2.5
                color: Theme.textMuted
                opacity: root.reduceMotion ? 0.7 : 0
                SequentialAnimation on opacity {
                    objectName: "agentTurnAnimation"
                    running: root.animating
                    loops: Animation.Infinite
                    PauseAnimation { duration: dot.index * 225 }
                    NumberAnimation { from: 0; to: 0.5; duration: 225 }
                    NumberAnimation { from: 0.5; to: 1; duration: 225 }
                    NumberAnimation { from: 1; to: 0; duration: 525 }
                    PauseAnimation { duration: 525 - dot.index * 225 }
                }
            }
        }
    }
}
