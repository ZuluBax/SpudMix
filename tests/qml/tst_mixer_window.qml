import QtQuick
import QtQuick.Controls.Basic
import QtTest
import SpudMix

// Drives the real Main.qml with the mouse, against a fake engine that replies
// to every change with a new list (exactly like the real engine does).
TestCase {
    id: tc
    name: "MixerWindow"
    when: windowShown
    property var win: null

    Component { id: mainComponent; Main {} }

    function find(item, pred) {
        if (pred(item)) return item
        const kids = item.children ?? []
        for (let i = 0; i < kids.length; ++i) { const r = find(kids[i], pred); if (r) return r }
        return null
    }
    function stripNamed(n) { return find(win.contentItem, x => x.toString().startsWith("ChannelStrip") && x.name === n) }
    function faderOf(strip) { return find(strip, x => x.toString().startsWith("Slider")) }

    function init() {
        EngineClient.reset()
        win = createTemporaryObject(mainComponent, tc)
        verify(win !== null)
        win.show()
        verify(waitForRendering(win.contentItem))
    }

    function drag(item, fromY, toY) {
        const x = item.width / 2
        mousePress(item, x, item.height * fromY)
        for (let y = fromY; Math.abs(y - toY) > 0.001; y += (toY > fromY ? 0.02 : -0.02))
            mouseMove(item, x, item.height * y, 5)
        mouseMove(item, x, item.height * toY, 5)
        mouseRelease(item, x, item.height * toY)
    }

    function test_strip_fader_drags_all_the_way() {
        const strip = stripNamed("H1")
        const fader = faderOf(strip)
        verify(fader !== null)
        // The whole visible handle must be grabbable, not just a thin strip in its middle.
        verify(fader.width >= fader.handle.width, "fader is " + fader.width + "px wide, handle " + fader.handle.width + "px")
        mousePress(fader, fader.width / 2 + 14, fader.handle.y + 8)  // right edge of the handle
        mouseRelease(fader, fader.width / 2 + 14, fader.handle.y + 8)
        drag(fader, 0.2, 0.8)
        // The same fader object survives the engine's replies...
        compare(faderOf(stripNamed("H1")), fader)
        // ...and the whole drag got through, not just the first step.
        verify(EngineClient.strips[0].gain_db < -30, "gain only reached " + EngineClient.strips[0].gain_db)
        verify(EngineClient.log.length > 10, "only " + EngineClient.log.length + " moves reached the engine")
        compare(fader.value, EngineClient.strips[0].gain_db)
    }

    function test_bus_fader_drags_all_the_way() {
        const fader = faderOf(stripNamed("A1"))
        drag(fader, 0.8, 0.2)
        verify(EngineClient.buses[0].gain_db > 0, "bus gain only reached " + EngineClient.buses[0].gain_db)
    }

    function test_gain_text_follows_engine() {
        EngineClient.setStripGain(0, -6.5)
        verify(find(stripNamed("H1"), x => x.text === "-6.5 dB") !== null)
    }

    function test_level_and_scale_numbers_shown() {
        const strip = stripNamed("H1")
        verify(find(strip, x => x.text === "level: silent") !== null)
        verify(find(strip, x => x.text === "+12") !== null)
        verify(find(strip, x => x.text === "-60") !== null)
        EngineClient.stripMeters = [[-18.2, -20], [-96, -96], [-96, -96]]
        tryVerify(() => find(strip, x => x.text === "level: -18 dB") !== null, 1000, "level number did not show -18 dB")
    }

    function test_fx_panel_stays_open_while_dragging() {
        const strip = stripNamed("H1")
        const fxButton = find(strip, x => x.text === "FX" && x.toString().startsWith("MixButton"))
        mouseClick(fxButton)
        // A Popup is not a visual child, so look in the strip's data list.
        const panel = Array.from(strip.data).find(x => x.toString().startsWith("FxPanel"))
        tryVerify(() => panel && panel.opened, 1000, "FX panel did not open")
        const comp = find(panel.contentItem, x => x.toString().startsWith("Slider") && x.Accessible.name === "H1 Comp")
        verify(comp !== null)
        const y = comp.height / 2
        mousePress(comp, 2, y)
        for (let x = 2; x < comp.width * 0.7; x += 6) mouseMove(comp, x, y, 5)
        mouseRelease(comp, comp.width * 0.7, y)
        verify(panel.opened, "FX panel closed during the drag")
        verify((EngineClient.strips[0].fx.comp ?? 0) > 5, "comp only reached " + EngineClient.strips[0].fx.comp)
    }

    function test_push_macro_releases() {
        const btn = find(win.contentItem, x => x.text === "Talk" && x.toString().startsWith("Button"))
        verify(btn !== null)
        mousePress(btn)
        compare(EngineClient.macros[0].active, true)
        mouseRelease(btn)
        compare(EngineClient.macros[0].active, false, "push macro stuck on after release")
    }
}
