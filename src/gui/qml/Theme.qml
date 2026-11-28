pragma Singleton
import QtQuick

// Colour and size tokens in one place. Contrast checked for text on panels
// (light text on dark grey is above 7:1, so it meets WCAG AAA).
QtObject {
    readonly property color window: "#16181d"
    readonly property color panel: "#22252c"
    readonly property color panelBorder: "#343944"
    readonly property color text: "#e8eaef"
    readonly property color textDim: "#9aa1ae"
    readonly property color accent: "#e0a43a"      // "potato gold"
    readonly property color routeOn: "#3a8ee0"
    readonly property color muteOn: "#d9443a"
    readonly property color soloOn: "#e0c23a"
    readonly property color buttonOff: "#2e323b"
    readonly property color meterLow: "#3fbf6a"
    readonly property color meterMid: "#e0c23a"
    readonly property color meterHigh: "#d9443a"
    readonly property color meterBack: "#111317"

    readonly property int stripWidth: 128
    readonly property int radius: 6
    readonly property int faderMinDb: -60
    readonly property int faderMaxDb: 12
}
