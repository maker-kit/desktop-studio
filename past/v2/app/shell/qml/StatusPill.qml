import QtQuick

Rectangle {
    id: root
    property string text: ""
    property color tone: Theme.textMuted
    implicitWidth: label.implicitWidth + 22
    implicitHeight: 28
    radius: 14
    color: Qt.rgba(tone.r, tone.g, tone.b, 0.12)
    border.color: Qt.rgba(tone.r, tone.g, tone.b, 0.35)

    Text {
        id: label
        anchors.centerIn: parent
        text: root.text
        color: root.tone
        font.family: Theme.fontFamily
        font.pixelSize: 12
        font.weight: Font.DemiBold
    }
}
