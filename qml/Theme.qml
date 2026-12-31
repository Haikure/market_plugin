import QtQuick 2.12

QtObject {
    property bool wide: false
    readonly property int textSize: wide ? 15 : 12
    readonly property int smallSize: wide ? 12 : 10
    readonly property int titleSize: wide ? 17 : 13
    readonly property int headingSize: wide ? 21 : 16
    readonly property int captionSize: wide ? 11 : 9
    readonly property int controlHeight: wide ? 36 : 30
    readonly property int toolSize: wide ? 42 : 34
    readonly property int margin: wide ? 14 : 8
    readonly property int gap: wide ? 12 : 7
    readonly property int navigationWidth: wide ? 70 : 46
    readonly property int headerHeight: wide ? 54 : 37
    readonly property int radius: wide ? 14 : 11
    readonly property int fast: 130
    readonly property int normal: 220
    readonly property int pageShift: wide ? 18 : 12
    readonly property color background: "#0D0E14"
    readonly property color surface: "#1A1B21"
    readonly property color raised: "#23252C"
    readonly property color border: "#2C2D34"
    readonly property color progressIndicator: "#DADCE2"
    readonly property color progressTrack: "#4B4E59"
    readonly property color muted: "#90929A"
    readonly property color subtle: "#666B78"
    readonly property color text: "#D2D4DC"
    readonly property color bright: "#EBECF2"
    readonly property color accent: "#3676B3"
    readonly property color accentText: "#8BB0D6"
    readonly property color accentTint: "#25303C"
    readonly property color accentLine: "#335C84"
    readonly property color danger: "#FF9F9F"
    readonly property color dangerTint: "#35232B"
    readonly property color success: "#98BBA9"
    readonly property color successTint: "#202E2A"
    readonly property string fontFamily: typeof qmlGlobal !== "undefined" && qmlGlobal.fontFamily
                                         ? qmlGlobal.fontFamily : "sans-serif"
}
