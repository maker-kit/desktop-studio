pragma Singleton
import QtQuick

QtObject {
    property bool dark: false
    property string accentName: "teal"

    readonly property color background: dark ? "#17191E" : "#F1F3F6"
    readonly property color surface: dark ? "#23262D" : "#FFFFFF"
    readonly property color surfaceRaised: dark ? "#2E333C" : "#F4F6F9"
    readonly property color surfaceHover: dark ? "#343A44" : "#EEF1F5"
    readonly property color text: dark ? "#EDF1F8" : "#202733"
    readonly property color textMuted: dark ? "#A0AABA" : "#687283"
    readonly property color border: dark ? "#383D47" : "#E5E9EF"
    readonly property color accent: accentName === "teal" ? (dark ? "#61C9D2" : "#087E8B")
                                  : accentName === "green" ? (dark ? "#72CDA1" : "#16784B")
                                  : accentName === "coral" ? (dark ? "#FF95A6" : "#C44458")
                                  : (dark ? "#8BAAFF" : "#3366EE")
    readonly property color accentSoft: accentName === "teal" ? (dark ? "#213F46" : "#E7F4F5")
                                      : accentName === "green" ? (dark ? "#263E32" : "#EAF5EE")
                                      : accentName === "coral" ? (dark ? "#492E38" : "#FCEEF1")
                                      : (dark ? "#2A3758" : "#EDF2FF")
    readonly property color primaryButton: accentName === "teal" ? "#087E8B"
                                          : accentName === "green" ? "#16784B"
                                          : accentName === "coral" ? "#C44458" : "#3366EE"
    readonly property color accentForeground: "#FFFFFF"
    readonly property color success: dark ? "#6ED6AF" : "#16805C"
    readonly property color warning: dark ? "#F2C66D" : "#94651F"
    readonly property color danger: dark ? "#FF9A9A" : "#B93A3A"
    readonly property color canvas: dark ? "#1C1F25" : "#E9EDF2"
    readonly property color grid: dark ? "#FFFFFF18" : "#27364A18"
    readonly property color ruler: dark ? "#8D98A8" : "#697586"
    readonly property color focusRing: accent
    readonly property color shadow: dark ? "#660D1118" : "#20101C30"
    readonly property string fontFamily: "Avenir Next"
    readonly property string greetingFontFamily: "Bradley Hand"
}
