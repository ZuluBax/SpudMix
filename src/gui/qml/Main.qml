import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import SpudMix

// The mixer window (look "D"): one row of colour-coded sections,
//   MICS & INSTRUMENTS (H1-H5) | APPS (V1-V3) | YOU HEAR (A1-A5) | APPS HEAR (B1-B3).
// Strips the user does not use are hidden; "+ Add" in a section shows the next one.
ApplicationWindow {
    id: window
    title: "SpudMix"
    visible: true
    width: 1600
    height: 900
    minimumWidth: 800
    minimumHeight: 600
    color: Theme.window
    // Dark palette for all standard controls (text fields, check boxes, dialogs),
    // so nothing ends up as dark text on a dark background.
    palette.window: Theme.panel
    palette.windowText: Theme.text
    palette.base: "#2b2f37"
    palette.alternateBase: Theme.panel
    palette.text: Theme.text
    palette.button: Theme.buttonOff
    palette.buttonText: Theme.text
    palette.highlight: Theme.accent
    palette.highlightedText: "#101114"
    palette.placeholderText: Theme.textDim
    palette.mid: Theme.panelBorder
    palette.light: "#3a3f4a"
    palette.dark: Theme.meterBack

    property string openFxFor: ""        // set by --open-fx (screenshots / QA)
    property bool openFxAdvanced: false  // set by --fx-advanced
    property bool openSettings: false    // --open-settings (screenshots / QA)

    // Hardware strips/buses without a device are hidden until "+ Add" reveals
    // them in this window (until a device is chosen, which keeps them shown).
    property var revealed: ({})

    function isShown(ch) {
        if (!ch || ch.hidden) return false
        return ch.kind === "virtual" || ch.device !== "" || revealed[ch.name] === true
    }
    function reveal(name) { const r = Object.assign({}, revealed); r[name] = true; revealed = r }
    function forget(name) { const r = Object.assign({}, revealed); delete r[name]; revealed = r }
    // Buses an input can send to, as shown in its "Sends to" list.
    readonly property var sendTargets: EngineClient.buses.filter(b => isShown(b)).map(b => ({ name: b.name, label: b.label ?? "" }))

    header: Rectangle {
        height: 60
        color: Theme.header
        Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: Theme.headerBorder }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 22
            anchors.rightMargin: 22
            spacing: 8
            Text { text: "SpudMix"; color: Theme.accent; font.pixelSize: 20; font.bold: true; Layout.rightMargin: 10 }
            Repeater {
                model: {
                    const a = EngineClient.audioStatus
                    if (!EngineClient.connected || !a.rate) return []
                    return [(a.rate / 1000) + " kHz", qsTr("%1 ms delay").arg(a.latency_ms), qsTr("CPU %1%").arg(Math.round(a.cpu_percent))]
                }
                Rectangle {
                    required property string modelData
                    implicitWidth: chipText.implicitWidth + 18
                    implicitHeight: 26
                    radius: 6
                    color: Theme.chip
                    Text { id: chipText; anchors.centerIn: parent; text: parent.modelData; color: Theme.textDim; font.pixelSize: 12 }
                }
            }
            Item { Layout.fillWidth: true }
            Rectangle { width: 9; height: 9; radius: 5; color: EngineClient.connected ? Theme.meterLow : Theme.muteOn }
            Text {
                text: EngineClient.connected ? qsTr("Engine running") : qsTr("Engine not running")
                color: Theme.textFaint; font.pixelSize: 12; Layout.rightMargin: 8
            }
            Button {
                text: qsTr("Settings")
                visible: EngineClient.connected
                onClicked: settings.open()
            }
            Button {
                id: helpButton
                text: "?"
                implicitWidth: 38
                Accessible.name: qsTr("Help: explain the mixer")
                contentItem: Text { text: "?"; color: "#111318"; font.pixelSize: 15; font.bold: true; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                background: Rectangle { radius: 19; implicitHeight: 38; color: helpButton.down ? "#d48a2a" : Theme.accent; border.color: helpButton.activeFocus ? Theme.text : "transparent"; border.width: 2 }
                onClicked: help.open()
            }
        }
    }

    footer: Rectangle {
        height: 36
        color: Theme.window
        visible: EngineClient.connected
        Rectangle { anchors { left: parent.left; right: parent.right; top: parent.top } height: 1; color: Theme.headerBorder }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 22
            spacing: 24
            Text { textFormat: Text.StyledText; color: Theme.textFaint; font.pixelSize: 12; text: qsTr("<b><font color=\"%1\">Blue</font></b> = what you hear (speakers, headset)").arg(Theme.hardwareOut) }
            Text { textFormat: Text.StyledText; color: Theme.textFaint; font.pixelSize: 12; text: qsTr("<b><font color=\"%1\">Purple</font></b> = what apps hear (pick “SpudMix B1” as the mic in Discord or OBS)").arg(Theme.virtualOut) }
            Text { color: Theme.textFaint; font.pixelSize: 12; text: qsTr("Double-click a name to rename it") }
            Item { Layout.fillWidth: true }
        }
    }

    // One colour-coded section: its title, its shown strips and "+ Add".
    component MixerSection: Rectangle {
        id: sec
        property string title
        property string hint
        property string prefix          // "H", "V", "A" or "B"
        property bool isBus: prefix === "A" || prefix === "B"
        readonly property var source: isBus ? EngineClient.buses : EngineClient.strips
        // Engine indexes of this section's channels (fixed: H1-H5 are always 0-4, ...).
        readonly property var indexes: source.map((c, i) => c.name.startsWith(prefix) ? i : -1).filter(i => i >= 0)
        readonly property var hiddenOnes: indexes.filter(i => !window.isShown(source[i]))
        readonly property color sectionColor: Theme.colorFor(prefix)

        radius: 14
        color: Theme.section
        border.color: Theme.sectionBorder
        implicitWidth: Math.max(row.implicitWidth, 170) + 20
        Layout.fillHeight: true

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 10
            spacing: 10
            RowLayout {
                spacing: 8
                Layout.fillWidth: true
                Layout.maximumWidth: row.implicitWidth
                Rectangle { width: 10; height: 10; radius: 5; color: sec.sectionColor }
                Text { text: sec.title; color: Theme.text; font.pixelSize: 12; font.bold: true; font.letterSpacing: 1 }
                Text {
                    text: sec.hint; color: Theme.textFaint; font.pixelSize: 11
                    elide: Text.ElideRight; Layout.fillWidth: true
                    ToolTip.visible: hintHover.hovered && truncated; ToolTip.text: sec.hint
                    HoverHandler { id: hintHover }
                }
            }
            RowLayout {
                id: row
                Layout.fillHeight: true
                spacing: 8
                Repeater {
                    // Count, not the list: a new list from the engine would make the
                    // Repeater destroy and rebuild every strip, which kills a fader
                    // mid-drag and closes an open effects panel.
                    model: sec.indexes.length
                    ChannelStrip {
                        id: strip
                        required property int index
                        readonly property int engineIndex: sec.indexes[index] ?? 0
                        readonly property var modelData: sec.source[engineIndex] ?? ({})
                        visible: window.isShown(modelData)
                        Layout.fillHeight: true
                        isBus: sec.isBus
                        name: modelData.name ?? ""
                        label: modelData.label ?? ""
                        kind: modelData.kind ?? "virtual"
                        device: modelData.device ?? ""
                        deviceOptions: sec.isBus ? EngineClient.outputDevices : EngineClient.inputDevices
                        gainDb: modelData.gain_db ?? 0
                        muted: modelData.mute ?? false
                        soloed: modelData.solo ?? false
                        routes: modelData.routes ?? ({})
                        sendTargets: window.sendTargets
                        levels: (sec.isBus ? EngineClient.busMeters : EngineClient.stripMeters)[engineIndex] ?? [-96, -96]
                        eq: modelData.eq ?? ({})
                        fx: modelData.fx ?? ({})
                        fxParams: modelData.fx_params ?? ({})
                        fxCustom: modelData.fx_custom ?? []
                        caps: EngineClient.capabilities
                        limiter: modelData.limiter ?? false
                        limiterCeiling: modelData.limiter_ceiling ?? -1
                        denoiseAvailable: EngineClient.denoiseAvailable
                        onGainMoved: db => sec.isBus ? EngineClient.setBusGain(engineIndex, db) : EngineClient.setStripGain(engineIndex, db)
                        onMuteToggled: on => sec.isBus ? EngineClient.setBusMute(engineIndex, on) : EngineClient.setStripMute(engineIndex, on)
                        onSoloToggled: on => EngineClient.setStripSolo(engineIndex, on)
                        onRouteToggled: (bus, on) => EngineClient.setRoute(engineIndex, bus, on)
                        onDeviceChosen: d => sec.isBus ? EngineClient.setBusDevice(engineIndex, d) : EngineClient.setStripDevice(engineIndex, d)
                        onEqMoved: (band, db) => EngineClient.setStripEq(engineIndex, band, db)
                        onFxMoved: (e, v) => EngineClient.setStripFx(engineIndex, e, v)
                        onFxParamMoved: (e, k, v) => EngineClient.setStripFxParam(engineIndex, e, k, v)
                        onFxReset: e => EngineClient.resetStripFx(engineIndex, e)
                        onLimiterToggled: on => sec.isBus ? EngineClient.setBusLimiter(engineIndex, on) : EngineClient.setStripLimiter(engineIndex, on)
                        onBusEqMoved: (band, field, value) => EngineClient.setBusEqBand(engineIndex, band, field, value)
                        onCeilingMoved: db => EngineClient.command({ cmd: "set_bus", bus: engineIndex, limiter_ceiling: db })
                        onRenamed: text => EngineClient.command({ cmd: sec.isBus ? "set_bus" : "set_strip",
                                                                  [sec.isBus ? "bus" : "strip"]: engineIndex, label: text })
                        onHideRequested: {
                            window.forget(name)
                            EngineClient.command({ cmd: sec.isBus ? "set_bus" : "set_strip",
                                                   [sec.isBus ? "bus" : "strip"]: engineIndex, hidden: true })
                        }
                    }
                }
                Button {
                    id: addButton
                    visible: sec.hiddenOnes.length > 0
                    Layout.fillHeight: true
                    implicitWidth: 46
                    Accessible.name: qsTr("Add another %1").arg(sec.title.toLowerCase())
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Show another strip in %1").arg(sec.title.toLowerCase())
                    ToolTip.delay: 500
                    contentItem: Column {
                        spacing: 4
                        Text { text: "+"; color: Theme.textFaint; font.pixelSize: 20; anchors.horizontalCenter: parent.horizontalCenter }
                        Text { text: qsTr("Add"); color: Theme.textFaint; font.pixelSize: 11; anchors.horizontalCenter: parent.horizontalCenter }
                    }
                    background: Rectangle {
                        radius: 12
                        color: addButton.hovered ? "#1a1d23" : "transparent"
                        border.color: addButton.activeFocus ? Theme.accent : "#343944"
                        border.width: addButton.activeFocus ? 2 : 1
                        // dashed look: a second, inset border
                        Rectangle { anchors.fill: parent; anchors.margins: 3; radius: 9; color: "transparent"; border.color: "#22252c" }
                    }
                    onClicked: {
                        const i = sec.hiddenOnes[0]
                        const ch = sec.source[i]
                        if (ch.hidden) EngineClient.command({ cmd: sec.isBus ? "set_bus" : "set_strip",
                                                              [sec.isBus ? "bus" : "strip"]: i, hidden: false })
                        if (ch.kind === "hardware" && ch.device === "") window.reveal(ch.name)
                    }
                }
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        visible: EngineClient.connected
        spacing: 10

        MacroBar { onEditRequested: m => macroEditor.openFor(m) }

        ScrollView {
            id: scroller
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: sections.implicitWidth
            contentHeight: Math.max(availableHeight, 640)
            RowLayout {
                id: sections
                height: scroller.contentHeight
                spacing: 12
                MixerSection { title: qsTr("MICS & INSTRUMENTS"); hint: qsTr("hardware inputs"); prefix: "H" }
                MixerSection { title: qsTr("APPS"); hint: qsTr("set an app’s speaker to “SpudMix V1–V3”"); prefix: "V" }
                MixerSection { title: qsTr("YOU HEAR"); hint: qsTr("speakers & headphones"); prefix: "A" }
                MixerSection { title: qsTr("APPS HEAR"); hint: qsTr("mics for Discord / OBS"); prefix: "B" }
            }
        }
    }

    // "?" help: what each part of the window is for, in plain words.
    Popup {
        id: help
        anchors.centerIn: parent
        width: 560
        modal: true
        focus: true
        padding: 22
        background: Rectangle { color: Theme.panel; radius: Theme.radius; border.color: Theme.accent }
        ColumnLayout {
            anchors.fill: parent
            spacing: 12
            Text { text: qsTr("How SpudMix works"); color: Theme.accent; font.pixelSize: 17; font.bold: true }
            Repeater {
                model: [
                    [Theme.hardwareIn, qsTr("Mics & instruments"), qsTr("Your real microphones and inputs. Pick the device at the top of a strip.")],
                    [Theme.virtualIn, qsTr("Apps"), qsTr("In an app's sound settings, choose “SpudMix V1” (or V2, V3) as its speaker. Its sound then gets its own strip here.")],
                    [Theme.hardwareOut, qsTr("You hear"), qsTr("Your speakers and headphones. Each input's “Sends to” list chooses what plays where.")],
                    [Theme.virtualOut, qsTr("Apps hear"), qsTr("Virtual mics for other apps. In Discord or OBS choose “SpudMix B1” as the microphone to send them this mix.")]
                ]
                RowLayout {
                    required property var modelData
                    spacing: 12
                    Rectangle { Layout.alignment: Qt.AlignTop; Layout.topMargin: 4; width: 12; height: 12; radius: 6; color: modelData[0] }
                    ColumnLayout {
                        spacing: 2
                        Text { text: modelData[1]; color: Theme.text; font.pixelSize: 14; font.bold: true }
                        Text { text: modelData[2]; color: Theme.textDim; font.pixelSize: 13; wrapMode: Text.WordWrap; Layout.preferredWidth: 480 }
                    }
                }
            }
            Text {
                text: qsTr("Tips: double-click a fader to reset it to 0 dB. Double-click a name (or use ⋯) to rename or hide a strip. “+ Add” shows a hidden one again. Effects opens noise removal, EQ and more.")
                color: Theme.textFaint; font.pixelSize: 12; wrapMode: Text.WordWrap; Layout.preferredWidth: 510
            }
            Button { text: qsTr("Close"); Layout.alignment: Qt.AlignRight; onClicked: help.close() }
        }
    }

    MacroEditor { id: macroEditor; anchors.centerIn: parent }
    SettingsDialog { id: settings; anchors.centerIn: parent }
    function openSettingsDialog() { settings.open() }
    Component.onCompleted: if (openSettings) settings.open()

    // Hotkey presses arrive from the desktop portal; run the macro in the engine.
    Connections {
        target: Hotkeys
        function onTriggered(id, pressed) { EngineClient.command({ cmd: "trigger_macro", id: id, pressed: pressed }) }
    }

    // Shown when the engine is not running. The GUI retries every second.
    ColumnLayout {
        anchors.centerIn: parent
        visible: !EngineClient.connected
        spacing: 10
        Text {
            text: qsTr("Waiting for the SpudMix engine…")
            color: Theme.text
            font.pixelSize: 18
            Layout.alignment: Qt.AlignHCenter
        }
        Text {
            text: qsTr("Start it with:  spudmix-engine")
            color: Theme.textDim
            font.pixelSize: 14
            font.family: "monospace"
            Layout.alignment: Qt.AlignHCenter
        }
    }
}
