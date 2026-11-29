import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Effects panel for one strip or bus, opened from its "FX" button.
// Every control shows the engine's value and sends changes as you drag.
//
// Strips: one simple 0-10 knob per effect (0 = off). "Advanced" shows the exact
// settings behind each knob; changing one makes that effect "custom" until you
// press "Auto" (or, for most effects, move the knob again).
// Buses: a 6-band EQ (simple = gain per band; advanced = type, frequency, width).
Popup {
    id: root
    property string title: ""
    property bool isBus: false
    property var eq: ({})            // strip: {low, mid, high}; bus: {"1": {type, freq, gain, q}, ...}
    property var fx: ({})            // strip knobs
    property var fxParams: ({})      // strip: effective advanced settings
    property var fxCustom: []        // strip: effects with custom settings
    property var caps: ({})          // engine limits (capabilities)
    property bool limiter: true
    property real limiterCeiling: -1   // buses: the "max level"
    property bool denoiseAvailable: false
    property bool advanced: false

    signal eqMoved(string band, real db)
    signal fxMoved(string effect, real amount)
    signal fxParamMoved(string effect, string key, real value)
    signal fxReset(string effect)
    signal limiterToggled(bool on)
    signal busEqMoved(int band, string field, var value)
    signal ceilingMoved(real db)

    modal: true
    focus: true
    padding: 16
    width: 400
    height: Math.min(implicitHeight, (parent ? parent.height : 800) - 40)
    background: Rectangle { color: Theme.panel; radius: Theme.radius; border.color: Theme.accent }

    function fmt(v, unit) {
        if (v === undefined || v === null) return ""
        if (unit === "Hz") return v >= 1000 ? (v / 1000).toFixed(v >= 10000 ? 1 : 2) + " kHz" : Math.round(v) + " Hz"
        if (unit === "ms") return (v < 10 ? v.toFixed(1) : Math.round(v)) + " ms"
        if (unit === "%") return Math.round(v) + " %"
        if (unit === ":1") return v.toFixed(1) + ":1"
        if (unit === "Q") return v.toFixed(1)
        if (unit === "dB") return (v > 0 ? "+" : "") + v.toFixed(1) + " dB"
        return v.toFixed(1)
    }
    // Sensible steps, so values sent to the engine stay tidy.
    function tidy(v, unit) {
        if (unit === "Hz" || unit === "%") return Math.round(v)
        if (unit === "ms") return v < 10 ? Math.round(v * 10) / 10 : Math.round(v)
        if (unit === "Q") return Math.round(v * 10) / 10
        return Math.round(v * 2) / 2  // dB, ratio, knobs: 0.5 steps
    }
    // Friendly names for the engine's EQ band types.
    function bandTypeName(t) {
        return ({ peak: qsTr("Bell (boost/cut)"), low_shelf: qsTr("Low shelf"), high_shelf: qsTr("High shelf"),
                  low_cut: qsTr("Low cut"), high_cut: qsTr("High cut") })[t] ?? t
    }
    function isCustom(effect) { return (root.fxCustom ?? []).indexOf(effect) >= 0 }

    // One labelled slider. Frequencies and times use a log scale, so the
    // useful low end is not squashed into the first few pixels.
    component FxSlider: RowLayout {
        id: row
        property string label
        property string hint: ""
        property real value
        property real from
        property real to
        property string unit: ""
        property bool logScale: unit === "Hz" || unit === "ms" || unit === "Q"
        property bool resetsToZero: false  // double-click = off / flat
        property int indent: 0
        signal moved(real v)
        spacing: 8
        opacity: enabled ? 1.0 : 0.4  // make "not available" obvious
        Layout.fillWidth: true
        Text {
            text: row.label; color: row.indent > 0 ? Theme.textDim : Theme.text; font.pixelSize: 12
            Layout.preferredWidth: 84; Layout.leftMargin: row.indent; elide: Text.ElideRight
        }
        Slider {
            id: s
            readonly property real ratio: row.to / Math.max(row.from, 1e-6)
            from: row.logScale ? 0 : row.from
            to: row.logScale ? 1 : row.to
            Layout.fillWidth: true
            Accessible.name: root.title + " " + row.label
            ToolTip.visible: hovered && row.hint !== ""
            ToolTip.text: row.hint
            ToolTip.delay: 500
            function toPos(v) { return row.logScale ? Math.log(Math.max(v, row.from) / row.from) / Math.log(ratio) : v }
            function toValue(p) { return row.logScale ? row.from * Math.pow(ratio, p) : p }
            Binding on value { value: s.toPos(row.value); when: !s.pressed }
            onMoved: row.moved(root.tidy(toValue(value), row.unit))
            TapHandler { enabled: row.resetsToZero; onDoubleTapped: row.moved(0) }
        }
        Text {
            text: root.fmt(row.value, row.unit)
            color: Theme.textDim; font.pixelSize: 11; font.family: "monospace"
            Layout.preferredWidth: 70; horizontalAlignment: Text.AlignRight
        }
    }

    component SectionTitle: Text {
        color: Theme.textDim; font.pixelSize: 11; font.bold: true; Layout.topMargin: 8
    }

    // A strip effect: its knob, plus its advanced settings when "Advanced" is on.
    component Effect: ColumnLayout {
        id: eff
        property string name
        property string label
        property string hint
        spacing: 2
        Layout.fillWidth: true
        readonly property var specs: (root.caps.fx_params ?? {})[name] ?? {}
        readonly property var keys: Object.keys(specs).sort((a, b) => (specs[a].order ?? 0) - (specs[b].order ?? 0))
        FxSlider {
            label: eff.label; hint: eff.hint; from: 0; to: 10; resetsToZero: true
            value: root.fx[eff.name] ?? 0
            onMoved: v => root.fxMoved(eff.name, v)
        }
        Repeater {
            model: root.advanced ? eff.keys.length : 0
            FxSlider {
                required property int index
                readonly property string key: eff.keys[index]
                readonly property var spec: eff.specs[key]
                indent: 14
                label: spec.label; unit: spec.unit; from: spec.min; to: spec.max
                value: ((root.fxParams ?? {})[eff.name] ?? {})[key] ?? spec.min
                onMoved: v => root.fxParamMoved(eff.name, key, v)
            }
        }
        RowLayout {
            visible: root.advanced && eff.keys.length > 0 && root.isCustom(eff.name)
            Layout.leftMargin: 14
            Text { text: qsTr("custom settings"); color: Theme.accent; font.pixelSize: 11; Layout.fillWidth: true }
            Button {
                text: qsTr("Auto"); implicitHeight: 24; font.pixelSize: 11
                Accessible.name: qsTr("%1 %2 back to automatic").arg(root.title).arg(eff.label)
                ToolTip.visible: hovered; ToolTip.text: qsTr("Go back to settings that follow the knob")
                onClicked: root.fxReset(eff.name)
            }
        }
    }

    contentItem: ScrollView {
        id: scroller
        clip: true
        contentWidth: availableWidth
        implicitHeight: body.implicitHeight

        ColumnLayout {
            id: body
            width: scroller.availableWidth
            spacing: 6

            RowLayout {
                Layout.fillWidth: true
                Text { text: qsTr("%1 effects").arg(root.title); color: Theme.accent; font.pixelSize: 15; font.bold: true; Layout.fillWidth: true }
                Switch {
                    id: advSwitch
                    text: qsTr("Advanced")
                    checked: root.advanced
                    Accessible.name: qsTr("%1 advanced settings").arg(root.title)
                    onToggled: root.advanced = checked
                }
            }

            // ---------------- input strips ----------------
            SectionTitle { visible: !root.isBus; text: qsTr("CLEAN-UP (0 = off)") }
            Effect { visible: !root.isBus; name: "lowcut"; label: qsTr("Low cut"); hint: qsTr("Removes rumble, desk bumps and hum") }
            FxSlider {
                visible: !root.isBus
                enabled: root.denoiseAvailable
                label: qsTr("Denoise"); from: 0; to: 10; resetsToZero: true
                hint: root.denoiseAvailable ? qsTr("Removes background noise from voice (adds 10 ms delay)")
                                            : qsTr("Not available: install the RNNoise library")
                value: root.fx.denoise ?? 0
                onMoved: v => root.fxMoved("denoise", v)
            }
            Effect { visible: !root.isBus; name: "gate"; label: qsTr("Gate"); hint: qsTr("Silences the mic between words") }

            SectionTitle { visible: !root.isBus; text: qsTr("TONE") }
            FxSlider { visible: !root.isBus; label: qsTr("Bass"); hint: qsTr("Low shelf, 120 Hz"); unit: "dB"; from: -12; to: 12; resetsToZero: true; value: root.eq.low ?? 0; onMoved: v => root.eqMoved("low", v) }
            FxSlider { visible: !root.isBus; label: qsTr("Mid"); hint: qsTr("Bell, 1.2 kHz"); unit: "dB"; from: -12; to: 12; resetsToZero: true; value: root.eq.mid ?? 0; onMoved: v => root.eqMoved("mid", v) }
            FxSlider { visible: !root.isBus; label: qsTr("Treble"); hint: qsTr("High shelf, 6 kHz"); unit: "dB"; from: -12; to: 12; resetsToZero: true; value: root.eq.high ?? 0; onMoved: v => root.eqMoved("high", v) }

            SectionTitle { visible: !root.isBus; text: qsTr("DYNAMICS") }
            Effect { visible: !root.isBus; name: "comp"; label: qsTr("Comp"); hint: qsTr("Evens out loud and quiet parts") }
            Effect { visible: !root.isBus; name: "deess"; label: qsTr("De-esser"); hint: qsTr("Softens harsh 'sss' and 'sh' sounds") }

            SectionTitle { visible: !root.isBus; text: qsTr("SPACE") }
            Effect { visible: !root.isBus; name: "delay"; label: qsTr("Delay"); hint: qsTr("Echo") }
            Effect { visible: !root.isBus; name: "reverb"; label: qsTr("Reverb"); hint: qsTr("Room ambience") }

            SectionTitle { visible: !root.isBus; text: qsTr("SAFETY") }
            RowLayout {
                visible: !root.isBus
                Switch {
                    checked: root.limiter
                    Accessible.name: qsTr("%1 mic limiter").arg(root.title)
                    onToggled: { root.limiterToggled(checked); checked = Qt.binding(() => root.limiter) }
                }
                Text {
                    text: qsTr("Limiter: never louder than %1, so a shout or cough can't clip")
                          .arg(root.fmt((root.fxParams.limiter ?? {}).ceiling ?? -1, "dB"))
                    color: Theme.text; font.pixelSize: 12; wrapMode: Text.WordWrap; Layout.fillWidth: true
                }
            }
            Repeater {
                model: (!root.isBus && root.advanced) ? 1 : 0
                ColumnLayout {
                    Layout.fillWidth: true
                    readonly property var spec: ((root.caps.fx_params ?? {}).limiter ?? {}).ceiling ?? { label: "Ceiling", unit: "dB", min: -20, max: 0 }
                    FxSlider {
                        indent: 14; label: parent.spec.label; unit: parent.spec.unit; from: parent.spec.min; to: parent.spec.max
                        value: (root.fxParams.limiter ?? {}).ceiling ?? -1
                        onMoved: v => root.fxParamMoved("limiter", "ceiling", v)
                    }
                    Button {
                        visible: root.isCustom("limiter")
                        text: qsTr("Auto"); implicitHeight: 24; font.pixelSize: 11; Layout.alignment: Qt.AlignRight
                        Accessible.name: qsTr("%1 limiter back to automatic").arg(root.title)
                        onClicked: root.fxReset("limiter")
                    }
                }
            }

            // ---------------- output buses ----------------
            SectionTitle { visible: root.isBus; text: qsTr("EQUALISER (6 bands, double-click = flat)") }
            Repeater {
                model: root.isBus ? 6 : 0
                ColumnLayout {
                    id: band
                    required property int index
                    readonly property string key: String(index + 1)
                    readonly property var b: root.eq[key] ?? { type: "peak", freq: 1000, gain: 0, q: 1 }
                    readonly property bool isCut: b.type === "low_cut" || b.type === "high_cut"
                    Layout.fillWidth: true
                    spacing: 2
                    FxSlider {
                        label: qsTr("%1  %2").arg(band.key).arg(root.fmt(band.b.freq, "Hz"))
                        hint: band.isCut ? qsTr("Band %1: %2 (no boost/cut; change it under Advanced)").arg(band.key).arg(root.bandTypeName(band.b.type))
                                         : qsTr("Band %1: %2").arg(band.key).arg(root.bandTypeName(band.b.type))
                        unit: "dB"; from: -12; to: 12; resetsToZero: true
                        enabled: !band.isCut  // cut filters have no gain
                        value: band.b.gain
                        onMoved: v => root.busEqMoved(band.index + 1, "gain", v)
                    }
                    RowLayout {
                        visible: root.advanced
                        Layout.leftMargin: 14
                        Text { text: qsTr("Type"); color: Theme.textDim; font.pixelSize: 12; Layout.preferredWidth: 70 }
                        ComboBox {
                            id: typeBox
                            // Fixed list (the engine's names), so the drop-down is not rebuilt on every update.
                            readonly property var types: ["peak", "low_shelf", "high_shelf", "low_cut", "high_cut"]
                            model: types.map(t => root.bandTypeName(t))
                            currentIndex: types.indexOf(band.b.type)
                            implicitHeight: 26; font.pixelSize: 11; Layout.fillWidth: true
                            Accessible.name: qsTr("%1 band %2 type").arg(root.title).arg(band.key)
                            onActivated: i => root.busEqMoved(band.index + 1, "type", types[i])
                        }
                    }
                    FxSlider {
                        visible: root.advanced; indent: 14
                        label: qsTr("Frequency"); unit: "Hz"
                        from: (root.caps.eq_freq ?? [20, 20000])[0]; to: (root.caps.eq_freq ?? [20, 20000])[1]
                        value: band.b.freq
                        onMoved: v => root.busEqMoved(band.index + 1, "freq", v)
                    }
                    FxSlider {
                        visible: root.advanced; indent: 14
                        label: qsTr("Width (Q)"); hint: qsTr("Higher = narrower band"); unit: "Q"
                        from: (root.caps.eq_q ?? [0.3, 10])[0]; to: (root.caps.eq_q ?? [0.3, 10])[1]
                        value: band.b.q
                        onMoved: v => root.busEqMoved(band.index + 1, "q", v)
                    }
                }
            }

            // Ear protection: shown always (not under Advanced), because it matters.
            SectionTitle { visible: root.isBus; text: qsTr("EAR PROTECTION") }
            RowLayout {
                visible: root.isBus
                Switch {
                    id: lim
                    checked: root.limiter
                    Accessible.name: qsTr("%1 limiter").arg(root.title)
                    onToggled: { root.limiterToggled(checked); checked = Qt.binding(() => root.limiter) }
                }
                Text {
                    text: root.limiter ? qsTr("Limiter on: nothing gets louder than the max level below")
                                       : qsTr("Limiter OFF: sudden loud sounds are not stopped")
                    color: root.limiter ? Theme.text : Theme.muteOn
                    font.pixelSize: 12; wrapMode: Text.WordWrap; Layout.fillWidth: true
                }
            }
            FxSlider {
                visible: root.isBus
                enabled: root.limiter
                label: qsTr("Max level")
                hint: qsTr("The loudest this output can ever get. Lower it (e.g. -12 dB) to protect your ears from sudden loud noises.")
                unit: "dB"
                from: (root.caps.bus_ceiling ?? [-30, 0])[0]
                to: (root.caps.bus_ceiling ?? [-30, 0])[1]
                value: root.limiterCeiling
                onMoved: v => root.ceilingMoved(v)
            }
            Button { text: qsTr("Close"); Layout.alignment: Qt.AlignRight; onClicked: root.close() }
        }
    }
}
