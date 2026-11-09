pragma Singleton
import QtQuick

QtObject {
    property bool dark: false
    property string accentName: "teal"

    readonly property color background: dark ? "#15171B" : "#F2F4F7"
    readonly property color surface: dark ? "#1E2127" : "#FFFFFF"
    readonly property color surfaceRaised: dark ? "#282C34" : "#F8F9FB"
    readonly property color surfaceHover: dark ? "#303540" : "#EEF1F5"
    readonly property color text: dark ? "#F1F4F8" : "#202733"
    readonly property color textMuted: dark ? "#9EA8B7" : "#687283"
    readonly property color border: dark ? "#373C46" : "#E1E6ED"
    readonly property color accent: accentName === "teal" ? (dark ? "#61C9D2" : "#087E8B")
                                  : accentName === "green" ? (dark ? "#72CDA1" : "#16784B")
                                  : accentName === "coral" ? (dark ? "#FF95A6" : "#C44458")
                                  : (dark ? "#8BAAFF" : "#3366EE")
    readonly property color accentSoft: accentName === "teal" ? (dark ? "#213F46" : "#E7F4F5")
                                      : accentName === "green" ? (dark ? "#263E32" : "#EAF5EE")
                                      : accentName === "coral" ? (dark ? "#492E38" : "#FCEEF1")
                                      : (dark ? "#2A3758" : "#EDF2FF")
    readonly property color onAccent: dark && accentName !== "blue" ? "#11171A" : "#FFFFFF"
    readonly property color success: dark ? "#6ED6AF" : "#16805C"
    readonly property color warning: dark ? "#F2C66D" : "#94651F"
    readonly property color danger: dark ? "#FF9A9A" : "#B93A3A"
    readonly property color canvas: dark ? "#181B20" : "#E9EDF2"
    readonly property color grid: dark ? "#FFFFFF18" : "#27364A18"
    readonly property color ruler: dark ? "#8D98A8" : "#697586"
    readonly property string fontFamily: "Avenir Next"
}
