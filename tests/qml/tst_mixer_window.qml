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
        drag(fader, 0.8, 0.06)
        verify(EngineClient.buses[0].gain_db > 5, "bus gain only reached " + EngineClient.buses[0].gain_db)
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
        const fxButton = find(strip, x => x.text === "Effects" && x.toString().startsWith("MixButton"))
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

    function openFx(stripName) {
        const strip = stripNamed(stripName)
        mouseClick(find(strip, x => x.text === "Effects" && x.toString().startsWith("MixButton")))
        const panel = Array.from(strip.data).find(x => x.toString().startsWith("FxPanel"))
        tryVerify(() => panel && panel.opened, 1000, "FX panel did not open")
        return panel
    }
    function sliderNamed(panel, name) {
        return find(panel.contentItem, x => x.toString().startsWith("Slider") && x.Accessible.name === name && x.visible)
    }
    function dragAcross(s, toFraction) {
        const y = s.height / 2
        mousePress(s, 2, y)
        for (let x = 2; x < s.width * toFraction; x += 6) mouseMove(s, x, y, 5)
        mouseRelease(s, s.width * toFraction, y)
    }

    function test_new_mic_filters_and_limiter() {
        const panel = openFx("H1")
        const lowcut = sliderNamed(panel, "H1 Low cut")
        const deess = sliderNamed(panel, "H1 De-esser")
        verify(lowcut !== null && deess !== null, "new filter knobs missing")
        dragAcross(lowcut, 0.5)
        verify(EngineClient.strips[0].fx.lowcut > 3, "low cut only reached " + EngineClient.strips[0].fx.lowcut)
        dragAcross(deess, 0.8)
        verify(EngineClient.strips[0].fx.deess > 6)
        const lim = find(panel.contentItem, x => x.toString().startsWith("Switch") && x.Accessible.name === "H1 mic limiter")
        verify(lim !== null)
        mouseClick(lim)
        compare(EngineClient.strips[0].limiter, true)
        compare(lim.checked, true)
        // Advanced settings are hidden until asked for.
        compare(sliderNamed(panel, "H1 Ratio"), null)
    }

    function test_advanced_custom_and_auto() {
        const panel = openFx("H1")
        const adv = find(panel.contentItem, x => x.toString().startsWith("Switch") && x.Accessible.name === "H1 advanced settings")
        mouseClick(adv)
        tryVerify(() => sliderNamed(panel, "H1 Ratio") !== null, 1000, "advanced ratio slider did not appear")
        const ratio = sliderNamed(panel, "H1 Ratio")
        const threshold = sliderNamed(panel, "H1 Threshold")
        // Layout positions settle after the next polish, so wait for them.
        tryVerify(() => threshold.mapToItem(panel.contentItem, 0, 0).y < ratio.mapToItem(panel.contentItem, 0, 0).y, 1000,
                  "settings not in the engine's order (threshold should come before ratio)")
        dragAcross(ratio, 0.6)
        const r = EngineClient.strips[0].fx_params.comp.ratio
        verify(r > 8 && r < 15, "ratio was " + r)
        compare(r, Math.round(r * 2) / 2)  // tidy 0.5 steps reach the engine
        verify(EngineClient.strips[0].fx_custom.indexOf("comp") >= 0)
        const auto = find(panel.contentItem, x => x.toString().startsWith("Button") && x.Accessible.name === "H1 Comp back to automatic")
        tryVerify(() => auto !== null && auto.visible, 1000, "Auto button not shown for custom settings")
        mouseClick(auto)
        compare(EngineClient.strips[0].fx_custom.indexOf("comp"), -1)
        compare(EngineClient.strips[0].fx_params.comp.ratio, 1.5)
        // A frequency slider uses a log scale: halfway is the geometric middle (~89 Hz for 20-400 Hz).
        const freq = sliderNamed(panel, "H1 Cut below")
        dragAcross(freq, 0.5)
        const f = EngineClient.strips[0].fx_params.lowcut.freq
        verify(f > 60 && f < 130, "log-scale midpoint gave " + f + " Hz")
        verify(panel.opened, "panel closed while editing")
    }

    function test_bus_six_band_eq() {
        const panel = openFx("A1")
        const bands = []
        for (let b = 1; b <= 6; ++b) {
            const s = find(panel.contentItem, x => x.toString().startsWith("Slider") && x.visible &&
                                                   x.Accessible.name.startsWith("A1 " + b + "  "))
            verify(s !== null, "band " + b + " slider missing")
            bands.push(s)
        }
        dragAcross(bands[3], 0.9)  // band 4 up
        verify(EngineClient.buses[0].eq["4"].gain > 6, "band 4 gain " + EngineClient.buses[0].eq["4"].gain)
        compare(EngineClient.buses[0].eq["3"].gain, 0)
        mouseClick(find(panel.contentItem, x => x.toString().startsWith("Switch") && x.Accessible.name === "A1 advanced settings"))
        const type6 = find(panel.contentItem, x => x.toString().startsWith("ComboBox") && x.Accessible.name === "A1 band 6 type")
        tryVerify(() => type6 !== null && type6.visible, 1000, "band type picker not shown")
        type6.activated(4)  // "High cut"
        compare(EngineClient.buses[0].eq["6"].type, "high_cut")
        compare(type6.currentIndex, 4)
        // A cut band has no gain: its gain slider is disabled.
        tryVerify(() => !bands[5].parent.enabled, 1000, "gain slider still enabled for a cut band")
    }

    function test_unused_strips_hidden_and_add_reveals() {
        // H1 has a device, H2 does not: H2 starts hidden.
        verify(stripNamed("H1").visible)
        verify(!stripNamed("H2").visible, "a strip with no device should be hidden")
        const add = find(win.contentItem, x => x.toString().startsWith("Button") && x.visible &&
                                              x.Accessible.name === "Add another mics & instruments")
        verify(add !== null, "+ Add button missing in the hardware inputs section")
        mouseClick(add)
        tryVerify(() => stripNamed("H2").visible, 1000, "+ Add did not show H2")
        verify(!add.visible, "+ Add should disappear when nothing is left to add")
    }

    function test_rename_by_double_click() {
        const strip = stripNamed("H1")
        const nameText = find(strip, x => x.toString().startsWith("QQuickText") && x.text === "H1" && x.font.pixelSize === 15)
        verify(nameText !== null)
        mouseDoubleClickSequence(nameText)
        const findEdit = () => find(strip, x => x.toString().startsWith("TextField") && x.visible)
        tryVerify(() => findEdit() !== null && findEdit().activeFocus, 1000, "rename box did not open")
        const edit = findEdit()
        keyClick(Qt.Key_A, Qt.ControlModifier)
        keyClick("M")
        keyClick("i")
        keyClick("c")
        keyClick(Qt.Key_Return)
        compare(EngineClient.strips[0].label, "Mic")
        tryVerify(() => nameText.text === "Mic", 1000, "strip still shows the code, not the new name")
        verify(!edit.visible)
    }

    function test_hide_from_menu() {
        const strip = stripNamed("V1")
        const menuBtn = find(strip, x => x.toString().startsWith("Button") && x.Accessible.name === "V1 options")
        mouseClick(menuBtn)
        const hide = find(win.Overlay.overlay, x => x.toString().startsWith("MenuItem") && x.text.startsWith("Hide"))
        tryVerify(() => hide !== null && hide.visible, 1000, "menu did not open")
        mouseClick(hide)
        compare(EngineClient.strips[2].hidden, true)
        tryVerify(() => !stripNamed("V1").visible, 1000, "hidden strip still shown")
    }

    function test_sends_to_uses_names_and_routes() {
        EngineClient.editBus(0, b => b.label = "Headset")
        const strip = stripNamed("H1")
        const send = find(strip, x => x.toString().startsWith("Button") && x.Accessible.name === "Send H1 to Headset")
        verify(send !== null, "Sends to list does not use the bus name")
        verify(!send.on)
        mouseClick(send)
        compare(EngineClient.strips[0].routes.A1, true)
        tryVerify(() => send.on, 1000)
        // B1 (virtual, purple) is listed too, by code until it is named.
        verify(find(strip, x => x.toString().startsWith("Button") && x.Accessible.name === "Send H1 to B1") !== null)
    }

    function test_status_bar() {
        verify(find(win.header, x => x.text === "48 kHz") !== null, "sample rate chip missing")
        verify(find(win.header, x => x.text === "21.3 ms delay") !== null)
        verify(find(win.header, x => x.text === "CPU 2%") !== null)
    }

    function test_output_max_level() {
        const panel = openFx("A1")
        const max = sliderNamed(panel, "A1 Max level")
        verify(max !== null && max.visible, "Max level slider must be visible without Advanced")
        dragAcross(max, 0.5)  // halfway between -30 and 0
        const c = EngineClient.buses[0].limiter_ceiling
        verify(c > -20 && c < -10, "max level was " + c)
        compare(c, Math.round(c * 2) / 2)
    }

    function test_start_at_login_setting() {
        win.openSettingsDialog()
        const box = find(win.Overlay.overlay, x => x.toString().startsWith("CheckBox") && x.text === "Open the SpudMix window when I log in")
        tryVerify(() => box !== null && box.visible, 1000, "start-at-login checkbox not shown")
        const minBox = find(win.Overlay.overlay, x => x.toString().startsWith("CheckBox") && x.text.startsWith("Start minimised"))
        verify(!minBox.enabled, "minimised option should wait until start-at-login is on")
        mouseClick(box)
        compare(Autostart.windowAtLogin, true)
        tryVerify(() => minBox.enabled, 1000)
        mouseClick(minBox)
        compare(Autostart.startMinimised, true)
        compare(Autostart.log[Autostart.log.length - 1], "window true true")
        mouseClick(box)  // off again
        compare(Autostart.windowAtLogin, false)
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
