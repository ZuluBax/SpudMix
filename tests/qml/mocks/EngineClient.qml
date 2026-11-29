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
    // Same shape as the real engine's capabilities (a subset of settings).
    property var capabilities: ({
        denoise: false,
        fx_params: {
            lowcut: { freq: { label: "Cut below", unit: "Hz", min: 20, max: 400 } },
            gate: { threshold: { label: "Opens above", unit: "dB", min: -90, max: 0 } },
            comp: { ratio: { label: "Ratio", unit: ":1", min: 1, max: 20, order: 4 },
                    threshold: { label: "Threshold", unit: "dB", min: -60, max: 0, order: 3 } },
            deess: { freq: { label: "Above", unit: "Hz", min: 2000, max: 12000 } },
            delay: { time: { label: "Echo time", unit: "ms", min: 20, max: 500 } },
            reverb: { size: { label: "Room size", unit: "%", min: 0, max: 100 } },
            limiter: { ceiling: { label: "Ceiling", unit: "dB", min: -20, max: 0 } }
        },
        eq_types: ["peak", "low_shelf", "high_shelf", "low_cut", "high_cut"],
        eq_freq: [20, 20000], eq_q: [0.3, 10], eq_gain: [-12, 12], bus_ceiling: [-30, 0]
    })
    property var macros: []
    property var vban: ({})
    property var remote: ({})
    property var midi: ({})
    property var profiles: []
    property var info: ({})
    property var audioStatus: ({ rate: 48000, quantum: 1024, latency_ms: 21.3, cpu_percent: 2 })
    signal settingsChanged()
    signal stateChanged()
    property var log: []   // every request, for the tests

    function reset() {
        // H1 has a device (shown); H2 has none (hidden until "+ Add").
        const strip = n => ({ name: n, label: "", hidden: false, kind: n[0] === "H" ? "hardware" : "virtual",
                              device: n === "H1" ? "mic" : "", gain_db: 0,
                              mute: false, solo: false, routes: { A1: false, B1: true },
                              eq: { low: 0, mid: 0, high: 0 },
                              fx: { lowcut: 0, denoise: 0, gate: 0, comp: 0, deess: 0, delay: 0, reverb: 0 },
                              fx_params: autoParams(), fx_custom: [], limiter: false })
        strips = ["H1", "H2", "V1"].map(strip)
        const bands = () => ({ "1": { type: "low_shelf", freq: 80, gain: 0, q: 0.71 },
                               "2": { type: "peak", freq: 200, gain: 0, q: 1 },
                               "3": { type: "peak", freq: 500, gain: 0, q: 1 },
                               "4": { type: "peak", freq: 1200, gain: 0, q: 1 },
                               "5": { type: "peak", freq: 3000, gain: 0, q: 1 },
                               "6": { type: "high_shelf", freq: 8000, gain: 0, q: 0.71 } })
        buses = ["A1", "B1"].map(n => ({ name: n, label: "", hidden: false, kind: n[0] === "A" ? "hardware" : "virtual",
                                         device: n === "A1" ? "spk" : "",
                                         gain_db: 0, mute: false, eq: bands(), limiter: true, limiter_ceiling: -1 }))
        macros = [{ id: "m1", label: "Talk", mode: "push", active: false }]
        log = []
    }
    function copy(x) { return JSON.parse(JSON.stringify(x)) }
    function autoParams() {
        return { lowcut: { freq: 50 }, gate: { threshold: -75 }, comp: { threshold: -3, ratio: 1.5 },
                 deess: { freq: 6000 }, delay: { time: 300 }, reverb: { size: 75 }, limiter: { ceiling: -1 } }
    }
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
    function setStripFx(i, e, v) {
        log.push("fx " + e + " " + v)
        editStrip(i, s => {
            s.fx[e] = v
            // Like the engine: moving a knob-mapped effect's knob returns it to automatic.
            if (["lowcut", "gate", "comp", "deess"].indexOf(e) >= 0) {
                s.fx_custom = s.fx_custom.filter(x => x !== e)
                s.fx_params[e] = autoParams()[e]
            }
        })
    }
    function setStripLimiter(i, on) { log.push("limiter " + on); editStrip(i, s => s.limiter = on) }
    function setStripFxParam(i, e, k, v) {
        log.push("adv " + e + "." + k + " " + v)
        editStrip(i, s => { s.fx_params[e][k] = v; if (s.fx_custom.indexOf(e) < 0) s.fx_custom.push(e) })
    }
    function resetStripFx(i, e) {
        log.push("auto " + e)
        editStrip(i, s => { s.fx_custom = s.fx_custom.filter(x => x !== e); s.fx_params[e] = autoParams()[e] })
    }
    function setBusEqBand(i, band, field, value) {
        log.push("band " + band + " " + field + " " + value)
        editBus(i, b => b.eq[String(band)][field] = value)
    }
    function setBusEq(i, band, db) { editBus(i, b => b.eq[band] = db) }
    function setBusLimiter(i, on) { editBus(i, b => b.limiter = on) }
    function refreshSettings() {}
    function command(req) {
        log.push(req.cmd + " " + req.id + " " + req.pressed)
        if (req.cmd === "set_strip" || req.cmd === "set_bus") {
            const isStrip = req.cmd === "set_strip"
            const i = isStrip ? req.strip : req.bus
            const edit = isStrip ? editStrip : editBus
            edit(i, c => {
                if (req.label !== undefined) c.label = req.label
                if (req.hidden !== undefined) c.hidden = req.hidden
                if (req.limiter_ceiling !== undefined) c.limiter_ceiling = req.limiter_ceiling
            })
            return
        }
        if (req.cmd === "trigger_macro") {
            const m = copy(macros)
            m.forEach(x => { if (x.id === req.id) x.active = req.pressed })
            macros = m
        }
    }
}
