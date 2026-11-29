pragma Singleton
import QtQuick

// Colour and size tokens in one place (look "D": colour-coded console).
// Text contrast: #eceef1 on #1b1e25 is about 14:1; #aeb4be on #1b1e25 about 8:1;
// #9aa0aa on #111318 about 7:1. All meet WCAG AA, most AAA.
QtObject {
    readonly property color window: "#111318"
    readonly property color header: "#171a20"
    readonly property color headerBorder: "#252932"
    readonly property color section: "#15171c"
    readonly property color sectionBorder: "#22252c"
    readonly property color panel: "#1b1e25"        // strip cards, dialogs
    readonly property color panelBorder: "#2c313b"
    readonly property color text: "#eceef1"
    readonly property color textDim: "#aeb4be"
    readonly property color textFaint: "#9aa0aa"
    readonly property color accent: "#f2a541"       // "potato gold"
    readonly property color chip: "#21252d"

    // One colour per section, used for its strips' top bar, code tag and
    // the "Sends to" dots that point at it.
    readonly property color hardwareIn: "#f2a541"
    readonly property color virtualIn: "#4cc3b5"
    readonly property color hardwareOut: "#6aa8ff"
    readonly property color virtualOut: "#b58cff"

    readonly property color routeOn: "#6aa8ff"
    readonly property color muteOn: "#e5484d"
    readonly property color soloOn: "#f5c451"
    readonly property color buttonOff: "#21252d"
    readonly property color meterLow: "#46c46a"
    readonly property color meterMid: "#f5c451"
    readonly property color meterHigh: "#e5484d"
    readonly property color meterBack: "#0a0b0e"

    readonly property int stripWidth: 136
    readonly property int radius: 12
    readonly property int faderMinDb: -60
    readonly property int faderMaxDb: 12

    // Section colour from a strip/bus code ("H1", "V2", "A1", "B3").
    function colorFor(code) {
        switch ((code ?? "").charAt(0)) {
        case "H": return hardwareIn
        case "V": return virtualIn
        case "A": return hardwareOut
        case "B": return virtualOut
        }
        return accent
    }
}
