pragma Singleton
import QtQuick

// Test stand-in for the C++ EngineClient. Like the real engine, every change
// replies with a brand-new list (not an edit in place), so the UI must cope
// with its whole model being replaced while the user is still dragging.
QtObject {
    property bool connected: true
    property var strips: []
    property var buses: []
    property var stripMeters: []
    property var busMeters: []
    property string lastError: ""
    property var inputDevices: [{ name: "mic", description: "Test mic" }]
    property var outputDevices: [{ name: "spk", description: "Test speakers" }]
    property bool denoiseAvailable: false
    property var macros: []
    property var vban: ({})
    property var remote: ({})
    property var midi: ({})
    property var profiles: []
    property var info: ({})
    signal settingsChanged()
    signal stateChanged()
    property var log: []   // every request, for the tests

    function reset() {
        const strip = n => ({ name: n, kind: n[0] === "H" ? "hardware" : "virtual", device: "", gain_db: 0,
                              mute: false, solo: false, routes: { A1: false, B1: true },
                              eq: { low: 0, mid: 0, high: 0 }, fx: {} })
        strips = ["H1", "H2", "V1"].map(strip)
        buses = ["A1", "B1"].map(n => ({ name: n, kind: n[0] === "A" ? "hardware" : "virtual", device: "",
                                         gain_db: 0, mute: false, eq: { low: 0, mid: 0, high: 0 }, limiter: true }))
        macros = [{ id: "m1", label: "Talk", mode: "push", active: false }]
        log = []
    }
    function copy(x) { return JSON.parse(JSON.stringify(x)) }
    function editStrip(i, f) { const s = copy(strips); f(s[i]); strips = s }
    function editBus(i, f) { const b = copy(buses); f(b[i]); buses = b }

    function setStripGain(i, db) { log.push("strip gain " + db); editStrip(i, s => s.gain_db = db) }
    function setStripMute(i, on) { editStrip(i, s => s.mute = on) }
    function setStripSolo(i, on) { editStrip(i, s => s.solo = on) }
    function setRoute(i, bus, on) { editStrip(i, s => s.routes[bus] = on) }
    function setBusGain(i, db) { log.push("bus gain " + db); editBus(i, b => b.gain_db = db) }
    function setBusMute(i, on) { editBus(i, b => b.mute = on) }
    function setStripDevice(i, d) { editStrip(i, s => s.device = d) }
    function setBusDevice(i, d) { editBus(i, b => b.device = d) }
    function setStripEq(i, band, db) { editStrip(i, s => s.eq[band] = db) }
    function setStripFx(i, e, v) { editStrip(i, s => s.fx[e] = v) }
    function setBusEq(i, band, db) { editBus(i, b => b.eq[band] = db) }
    function setBusLimiter(i, on) { editBus(i, b => b.limiter = on) }
    function refreshSettings() {}
    function command(req) {
        log.push(req.cmd + " " + req.id + " " + req.pressed)
        if (req.cmd === "trigger_macro") {
            const m = copy(macros)
            m.forEach(x => { if (x.id === req.id) x.active = req.pressed })
            macros = m
        }
    }
}
