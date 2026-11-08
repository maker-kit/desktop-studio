pragma Singleton
import QtQuick

QtObject {
    property bool dark: false
    readonly property color background: dark ? "#1D2322" : "#F7F4EE"
    readonly property color surface: dark ? "#28302E" : "#FFFEFB"
    readonly property color surfaceRaised: dark ? "#333C39" : "#FFFFFF"
    readonly property color text: dark ? "#F3F1EA" : "#273531"
    readonly property color textMuted: dark ? "#AEBAB5" : "#697771"
    readonly property color border: dark ? "#43504C" : "#DED9CF"
    readonly property color accent: dark ? "#FF986F" : "#C6502E"
    readonly property color onAccent: dark ? "#241A15" : "#FFFEFB"
    readonly property color success: dark ? "#75CBB8" : "#24786E"
    readonly property color warning: dark ? "#EACB73" : "#8D6428"
    readonly property color canvas: dark ? "#202826" : "#F3EEE3"
    readonly property string fontFamily: "Avenir Next"
}
