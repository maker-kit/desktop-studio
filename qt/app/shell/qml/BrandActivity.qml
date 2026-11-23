import QtQuick

Item {
    id: root
    property bool active: false
    property bool reduceMotion: Qt.styleHints.accessibility.motionPreference === Qt.MotionPreference.ReducedMotion
    property int pixelSize: 14
    property real pulse: 1
    visible: active
    implicitWidth: pixelSize
    implicitHeight: pixelSize + 2

    Text {
        anchors.centerIn: parent
        text: "V"
        Accessible.ignored: true
        font.family: Theme.fontFamily
        font.pixelSize: root.pixelSize
        font.weight: Font.DemiBold
        scale: root.reduceMotion ? 1 : 0.88 + root.pulse * 0.18
        opacity: root.reduceMotion ? 1 : 0.30 + root.pulse * 0.70
        readonly property real whiteMix: root.reduceMotion ? 0 : (1 - root.pulse) * 0.4
        color: Qt.rgba(Theme.brand.r + (1 - Theme.brand.r) * whiteMix,
                       Theme.brand.g + (1 - Theme.brand.g) * whiteMix,
                       Theme.brand.b + (1 - Theme.brand.b) * whiteMix, 1)
    }
    SequentialAnimation on pulse {
        running: root.active && root.visible && !root.reduceMotion
        loops: Animation.Infinite
        NumberAnimation { from: 0; to: 1; duration: 1000; easing.type: Easing.BezierSpline; easing.bezierCurve: [0.45, 0, 0.55, 1, 1, 1] }
        NumberAnimation { from: 1; to: 0; duration: 1000; easing.type: Easing.BezierSpline; easing.bezierCurve: [0.45, 0, 0.55, 1, 1, 1] }
        onStopped: root.pulse = 1
    }
}
