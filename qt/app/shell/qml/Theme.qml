pragma Singleton
import QtQuick

QtObject {
    property bool dark: false
    property string accentName: "laser"
    readonly property Gradient laserFill: Gradient {
        orientation: Gradient.Horizontal
        GradientStop { position: 0; color: "#6C8CFF" }
        GradientStop { position: 1; color: "#B18CFF" }
    }
    readonly property Gradient spectrumFill: Gradient {
        orientation: Gradient.Horizontal
        GradientStop { position: 0; color: "#6C8CFF" }
        GradientStop { position: 0.55; color: "#B18CFF" }
        GradientStop { position: 1; color: "#FB7185" }
    }
    // Semantic colors from the shared design input; Desktop keeps its own neutral surfaces.
    readonly property var palettes: ({
        laser: {label: "蓝紫激光渐变 · 默认", light: "#4E57BD", dark: "#9CAFFF", brand: "#6C8CFF", button: "#6C8CFF", fill: laserFill, ink: "#141827", softLight: "#EFF0FF", softDark: "#293249"},
        gradient: {label: "蓝紫红激光渐变", light: "#4E57BD", dark: "#9CAFFF", brand: "#6C8CFF", button: "#6C8CFF", fill: spectrumFill, ink: "#141827", softLight: "#EFF0FF", softDark: "#293249"},
        lavender: {label: "柔紫", light: "#7250B2", dark: "#B18CFF", brand: "#B18CFF", button: "#B18CFF", ink: "#241735", softLight: "#F3EEFC", softDark: "#322B43"},
        tiffany: {label: "蒂芙尼蓝", light: "#146E69", dark: "#91E1D9", brand: "#81D8D0", button: "#81D8D0", ink: "#173F3C", softLight: "#E5F7F4", softDark: "#203E3C"},
        orange: {label: "亮暖橙", light: "#A8431B", dark: "#FFB58F", brand: "#F28B61", button: "#F28B61", ink: "#252A26", softLight: "#FFF0E8", softDark: "#483126"},
        apricot: {label: "透亮杏橙", light: "#994216", dark: "#FFD0B6", brand: "#F4A078", button: "#F4A078", ink: "#252A26", softLight: "#FFF3E9", softDark: "#443129"},
        yellow: {label: "琥珀黄", light: "#786008", dark: "#EBD16C", brand: "#E5BE3A", button: "#E5BE3A", ink: "#252A26", softLight: "#FBF3D8", softDark: "#38321D"},
        cabernet: {label: "赤霞珠红", light: "#75313E", dark: "#E6ABB6", button: "#7A3B42", ink: "#FFFFFF", buttonDark: "#D28D9A", inkDark: "#2A171D", softLight: "#F6ECEE", softDark: "#3E2B30"},
        glacier: {label: "冰川蓝 · V1", light: "#276678", dark: "#72D7FF", button: "#4A9DB0", ink: "#04212A", buttonDark: "#72D7FF", inkDark: "#061016", softLight: Qt.rgba(74/255,157/255,176/255,.14), softDark: Qt.rgba(114/255,215/255,1,.14)},
        blue: {label: "清蓝", light: "#3366EE", dark: "#8BAAFF", button: "#3366EE", ink: "#FFFFFF", softLight: "#EDF2FF", softDark: "#2A3758"},
        teal: {label: "湖青", light: "#087E8B", dark: "#61C9D2", button: "#087E8B", ink: "#FFFFFF", softLight: "#E7F4F5", softDark: "#213F46"},
        green: {label: "松绿", light: "#16784B", dark: "#72CDA1", button: "#16784B", ink: "#FFFFFF", softLight: "#EAF5EE", softDark: "#263E32"},
        coral: {label: "莓红", light: "#C44458", dark: "#FF95A6", button: "#C44458", ink: "#FFFFFF", softLight: "#FCEEF1", softDark: "#492E38"}
    })
    readonly property var themeNames: ["laser", "gradient", "lavender", "tiffany", "orange", "apricot", "yellow", "cabernet", "glacier", "blue", "teal", "green", "coral"]
    readonly property var palette: palettes[accentName] || palettes.laser

    readonly property color background: dark ? "#17191E" : "#F1F3F6"
    readonly property color surface: dark ? "#23262D" : "#FFFFFF"
    readonly property color surfaceRaised: dark ? "#2E333C" : "#F4F6F9"
    readonly property color surfaceHover: dark ? "#343A44" : "#EEF1F5"
    readonly property color text: dark ? "#EDF1F8" : "#202733"
    readonly property color textMuted: dark ? "#A0AABA" : "#687283"
    readonly property color border: dark ? "#383D47" : "#E5E9EF"
    readonly property color accent: dark ? palette.dark : palette.light
    readonly property color accentSoft: dark ? palette.softDark : palette.softLight
    readonly property color primaryButton: dark && palette.buttonDark ? palette.buttonDark : palette.button
    readonly property Gradient primaryFill: palette.fill || null
    readonly property color accentForeground: dark && palette.inkDark ? palette.inkDark : palette.ink
    readonly property color brand: palette.brand || accent
    readonly property color selection: primaryButton
    readonly property color selectionText: accentForeground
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
