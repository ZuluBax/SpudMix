import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import SpudMix

ApplicationWindow {
    id: window
    title: "SpudMix"
    visible: true
    width: 1170
    height: 1000
    minimumWidth: 480
    minimumHeight: 480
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

    readonly property var busNames: EngineClient.buses.map(b => b.name)
    property string openFxFor: ""  // set by --open-fx (screenshots / QA)
    property bool openFxAdvanced: false  // set by --fx-advanced

    function subtitleFor(name) {
        if (name.startsWith("H")) return qsTr("Hardware in")
        if (name.startsWith("V")) return qsTr("Virtual in")
        if (name.startsWith("A")) return qsTr("Hardware out")
        if (name.startsWith("B")) return qsTr("Virtual out")
        return ""
    }

    header: Rectangle {
        height: 48
        color: Theme.panel
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 16
            Text {
                text: "SpudMix"
                color: Theme.accent
                font.pixelSize: 20
                font.bold: true
            }
            Item { Layout.fillWidth: true }
            Button {
                text: qsTr("Settings")
                visible: EngineClient.connected
                onClicked: settings.open()
            }
            Rectangle {
                width: 10; height: 10; radius: 5
                color: EngineClient.connected ? Theme.meterLow : Theme.muteOn
            }
            Text {
                text: EngineClient.connected ? qsTr("Engine connected") : qsTr("Engine not running")
                color: Theme.textDim
                font.pixelSize: 13
            }
        }
    }

    ScrollView {
        id: scroller
        anchors.fill: parent
        anchors.margins: 16
        visible: EngineClient.connected
        contentWidth: mixer.implicitWidth
        contentHeight: mixer.implicitHeight

        // Inputs on top, buses underneath (8 + 8 strips do not fit side by side).
        ColumnLayout {
            id: mixer
            spacing: 14

            MacroBar { onEditRequested: m => macroEditor.openFor(m) }

            Text { text: qsTr("INPUTS"); color: Theme.textDim; font.pixelSize: 12; font.bold: true }
            Row {
                spacing: 8
                Repeater {
                    // Model is the COUNT, not the list: a new list from the engine
                    // would make the Repeater destroy and rebuild every strip, which
                    // kills a fader mid-drag and closes an open FX panel.
                    model: EngineClient.strips.length
                    ChannelStrip {
                        required property int index
                        readonly property var modelData: EngineClient.strips[index] ?? ({})
                        height: 430
                        name: modelData.name
                        subtitle: window.subtitleFor(modelData.name)
                        kind: modelData.kind
                        device: modelData.device
                        deviceOptions: EngineClient.inputDevices
                        gainDb: modelData.gain_db
                        muted: modelData.mute
                        soloed: modelData.solo
                        routes: modelData.routes
                        busNames: window.busNames
                        levels: EngineClient.stripMeters[index] ?? [-96, -96]
                        onGainMoved: db => EngineClient.setStripGain(index, db)
                        onMuteToggled: on => EngineClient.setStripMute(index, on)
                        onSoloToggled: on => EngineClient.setStripSolo(index, on)
                        onRouteToggled: (bus, on) => EngineClient.setRoute(index, bus, on)
                        onDeviceChosen: d => EngineClient.setStripDevice(index, d)
                        eq: modelData.eq
                        fx: modelData.fx
                        fxParams: modelData.fx_params ?? ({})
                        fxCustom: modelData.fx_custom ?? []
                        caps: EngineClient.capabilities
                        limiter: modelData.limiter ?? false
                        denoiseAvailable: EngineClient.denoiseAvailable
                        onEqMoved: (band, db) => EngineClient.setStripEq(index, band, db)
                        onFxMoved: (e, v) => EngineClient.setStripFx(index, e, v)
                        onFxParamMoved: (e, k, v) => EngineClient.setStripFxParam(index, e, k, v)
                        onFxReset: e => EngineClient.resetStripFx(index, e)
                        onLimiterToggled: on => EngineClient.setStripLimiter(index, on)
                    }
                }
            }

            Text { text: qsTr("BUSES"); color: Theme.textDim; font.pixelSize: 12; font.bold: true }
            Row {
                spacing: 8
                Repeater {
                    // Model is the COUNT, not the list: a new list from the engine
                    // would make the Repeater destroy and rebuild every strip, which
                    // kills a fader mid-drag and closes an open FX panel.
                    model: EngineClient.buses.length
                    ChannelStrip {
                        required property int index
                        readonly property var modelData: EngineClient.buses[index] ?? ({})
                        height: 330
                        isBus: true
                        name: modelData.name
                        subtitle: window.subtitleFor(modelData.name)
                        kind: modelData.kind
                        device: modelData.device
                        deviceOptions: EngineClient.outputDevices
                        gainDb: modelData.gain_db
                        muted: modelData.mute
                        levels: EngineClient.busMeters[index] ?? [-96, -96]
                        onGainMoved: db => EngineClient.setBusGain(index, db)
                        onMuteToggled: on => EngineClient.setBusMute(index, on)
                        onDeviceChosen: d => EngineClient.setBusDevice(index, d)
                        eq: modelData.eq
                        caps: EngineClient.capabilities
                        limiter: modelData.limiter
                        onBusEqMoved: (band, field, value) => EngineClient.setBusEqBand(index, band, field, value)
                        onLimiterToggled: on => EngineClient.setBusLimiter(index, on)
                    }
                }
            }
        }
    }

    MacroEditor { id: macroEditor; anchors.centerIn: parent }
    SettingsDialog { id: settings; anchors.centerIn: parent }
    Component.onCompleted: if (openSettings) settings.open()
    property bool openSettings: false  // --open-settings (screenshots / QA)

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
