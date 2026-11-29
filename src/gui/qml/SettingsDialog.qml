import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import SpudMix

// Settings for network audio (VBAN), remote control, MIDI and hotkeys.
Dialog {
    id: root
    title: qsTr("SpudMix settings")
    modal: true
    width: 720
    height: 680
    standardButtons: Dialog.Close
    background: Rectangle { color: Theme.panel; radius: Theme.radius; border.color: Theme.accent }
    onOpened: EngineClient.refreshSettings()

    readonly property var stripNames: EngineClient.strips.map(s => s.name)
    readonly property var busNames: EngineClient.buses.map(b => b.name)
    property var vbanDraft: ({})
    function loadVban() { vbanDraft = JSON.parse(JSON.stringify(EngineClient.vban.config ?? { port: 6980, outputs: [], inputs: [], text: { enabled: false, stream: "Command1", from: "" } })) }
    Connections { target: EngineClient; function onSettingsChanged() { if (!vbanEdited) root.loadVban() } }
    property bool vbanEdited: false
    function touch() { vbanEdited = true; vbanDraft = vbanDraft }

    component Hint: Text { color: Theme.textDim; font.pixelSize: 11; wrapMode: Text.WordWrap; Layout.fillWidth: true }

    ColumnLayout {
        anchors.fill: parent
        TabBar {
            id: tabs
            Layout.fillWidth: true
            TabButton { text: qsTr("General") }
            TabButton { text: qsTr("Network audio (VBAN)") }
            TabButton { text: qsTr("Remote control") }
            TabButton { text: qsTr("MIDI") }
            TabButton { text: qsTr("Hotkeys") }
        }
        Text { text: EngineClient.lastError; color: Theme.muteOn; visible: text !== ""; wrapMode: Text.WordWrap; Layout.fillWidth: true }
        StackLayout {
            currentIndex: tabs.currentIndex
            Layout.fillWidth: true
            Layout.fillHeight: true

            // ---- General: profiles, engine ----
            ColumnLayout {
                Label { text: qsTr("Profiles"); color: Theme.accent; font.bold: true }
                Hint { text: qsTr("Your current setup is saved automatically. Profiles let you keep several setups (e.g. Streaming, Gaming) and switch in one click.") }
                RowLayout {
                    TextField { id: profileName; placeholderText: qsTr("Profile name"); maximumLength: 40; Layout.fillWidth: true }
                    Button {
                        text: qsTr("Save current setup")
                        enabled: profileName.text.trim() !== ""
                        onClicked: { EngineClient.command({ cmd: "save_profile", name: profileName.text.trim() }); profileName.text = "" }
                    }
                }
                ListView {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 200
                    clip: true
                    model: EngineClient.profiles
                    delegate: RowLayout {
                        required property string modelData
                        width: ListView.view.width
                        Text { text: modelData; color: Theme.text; Layout.fillWidth: true; elide: Text.ElideRight }
                        Button { text: qsTr("Load"); onClicked: EngineClient.command({ cmd: "load_profile", name: modelData }) }
                        Button { text: qsTr("Delete"); onClicked: EngineClient.command({ cmd: "delete_profile", name: modelData }) }
                    }
                }
                Label { text: qsTr("Start when I log in"); color: Theme.accent; font.bold: true; Layout.topMargin: 12 }
                CheckBox {
                    id: windowAtLogin
                    text: qsTr("Open the SpudMix window when I log in")
                    checked: Autostart.windowAtLogin
                    onToggled: { Autostart.setWindowAtLogin(checked, startMin.checked); checked = Qt.binding(() => Autostart.windowAtLogin) }
                }
                CheckBox {
                    id: startMin
                    Layout.leftMargin: 28
                    enabled: Autostart.windowAtLogin
                    text: qsTr("Start minimised (just an icon in the taskbar)")
                    checked: Autostart.startMinimised
                    onToggled: { Autostart.setWindowAtLogin(true, checked); checked = Qt.binding(() => Autostart.startMinimised) }
                }
                CheckBox {
                    text: qsTr("Start the audio engine when I log in (recommended)")
                    enabled: Autostart.engineServiceInstalled
                    checked: Autostart.engineAtLogin
                    onToggled: { Autostart.setEngineAtLogin(checked); checked = Qt.binding(() => Autostart.engineAtLogin) }
                }
                Hint {
                    text: !Autostart.engineServiceInstalled
                          ? qsTr("The engine is not installed as a service yet, so it can't start by itself. Install SpudMix with scripts/install.sh --autostart.")
                          : Autostart.engineAtLogin
                            ? qsTr("The engine does the actual mixing. It runs in the background even when this window is closed.")
                            : qsTr("Warning: with this off, SpudMix's sound stops after you restart the PC until you start the engine yourself.")
                    color: Autostart.engineServiceInstalled && !Autostart.engineAtLogin ? Theme.muteOn : Theme.textDim
                }
                Text { text: Autostart.lastError; color: Theme.muteOn; visible: text !== ""; wrapMode: Text.WordWrap; Layout.fillWidth: true }

                Label { text: qsTr("Audio engine"); color: Theme.accent; font.bold: true; Layout.topMargin: 12 }
                Hint {
                    text: qsTr("Version %1 · %2 · settings in %3")
                          .arg(EngineClient.info.version ?? "?")
                          .arg(EngineClient.info.service ? qsTr("running as a service (restarts itself if it crashes)") : qsTr("started by hand"))
                          .arg(EngineClient.info.config_dir ?? "?")
                }
                Button {
                    text: qsTr("Restart audio engine")
                    enabled: EngineClient.info.service ?? false
                    ToolTip.visible: hovered; ToolTip.text: qsTr("Like VoiceMeeter's 'Restart Audio Engine'. Sound stops for about 2 seconds.")
                    onClicked: EngineClient.command({ cmd: "restart_engine" })
                }
                Item { Layout.fillHeight: true }
            }

            // ---- VBAN ----
            ScrollView {
                ColumnLayout {
                    width: root.availableWidth - 20
                    Hint { text: qsTr("Send buses to, and receive streams from, other PCs running VBAN (e.g. VoiceMeeter). Use on trusted home networks only: VBAN is not encrypted.") }
                    RowLayout {
                        Label { text: qsTr("UDP port"); color: Theme.text }
                        SpinBox { from: 1024; to: 65535; editable: true; value: root.vbanDraft.port ?? 6980; onValueModified: { root.vbanDraft.port = value; root.touch() } }
                    }
                    Label { text: qsTr("Outgoing streams"); color: Theme.accent; font.bold: true }
                    Repeater {
                        model: root.vbanDraft.outputs ?? []
                        RowLayout {
                            required property var modelData
                            required property int index
                            ComboBox { model: root.busNames; currentIndex: root.busNames.indexOf(modelData.bus); onActivated: { root.vbanDraft.outputs[index].bus = currentText; root.touch() } }
                            TextField { placeholderText: qsTr("PC address, e.g. 192.168.1.20"); text: modelData.host ?? ""; Layout.fillWidth: true; onEditingFinished: { root.vbanDraft.outputs[index].host = text; root.touch() } }
                            TextField { placeholderText: qsTr("Stream name"); text: modelData.stream ?? ""; maximumLength: 16; onEditingFinished: { root.vbanDraft.outputs[index].stream = text; root.touch() } }
                            Button { text: "✕"; Accessible.name: qsTr("Remove stream"); onClicked: { root.vbanDraft.outputs.splice(index, 1); root.touch() } }
                        }
                    }
                    Button { text: qsTr("Add outgoing stream"); onClicked: { (root.vbanDraft.outputs = root.vbanDraft.outputs ?? []).push({ bus: "B1", host: "", stream: "Stream1" }); root.touch() } }
                    Label { text: qsTr("Incoming streams"); color: Theme.accent; font.bold: true }
                    Repeater {
                        model: root.vbanDraft.inputs ?? []
                        RowLayout {
                            required property var modelData
                            required property int index
                            ComboBox { model: root.stripNames; currentIndex: root.stripNames.indexOf(modelData.strip); onActivated: { root.vbanDraft.inputs[index].strip = currentText; root.touch() } }
                            TextField { placeholderText: qsTr("Stream name"); text: modelData.stream ?? ""; maximumLength: 16; onEditingFinished: { root.vbanDraft.inputs[index].stream = text; root.touch() } }
                            TextField { placeholderText: qsTr("From address (optional)"); text: modelData.from ?? ""; Layout.fillWidth: true; onEditingFinished: { root.vbanDraft.inputs[index].from = text; root.touch() } }
                            Button { text: "✕"; Accessible.name: qsTr("Remove stream"); onClicked: { root.vbanDraft.inputs.splice(index, 1); root.touch() } }
                        }
                    }
                    Button { text: qsTr("Add incoming stream"); onClicked: { (root.vbanDraft.inputs = root.vbanDraft.inputs ?? []).push({ strip: "V3", stream: "Stream1", from: "" }); root.touch() } }
                    Label { text: qsTr("Text commands (VBAN-TEXT)"); color: Theme.accent; font.bold: true }
                    RowLayout {
                        CheckBox { text: qsTr("Accept"); checked: root.vbanDraft.text?.enabled ?? false; onToggled: { root.vbanDraft.text.enabled = checked; root.touch() } }
                        TextField { placeholderText: qsTr("Stream"); text: root.vbanDraft.text?.stream ?? "Command1"; onEditingFinished: { root.vbanDraft.text.stream = text; root.touch() } }
                        TextField { placeholderText: qsTr("Only from address (required)"); text: root.vbanDraft.text?.from ?? ""; Layout.fillWidth: true; onEditingFinished: { root.vbanDraft.text.from = text; root.touch() } }
                    }
                    Hint {
                        readonly property var st: EngineClient.vban.status ?? {}
                        text: (st.listening ? qsTr("Listening on UDP port %1.").arg(st.port) : qsTr("Not receiving."))
                              + (st.outputs ?? []).map((o, i) => qsTr(" Out %1: %2 packets sent, %3 errors.").arg(i + 1).arg(o.packets).arg(o.errors)).join("")
                              + (st.inputs ?? []).map((o, i) => qsTr(" In %1: %2 packets received, %3 rejected, %4 gaps.").arg(i + 1).arg(o.packets).arg(o.rejected).arg(o.underruns)).join("")
                    }
                    RowLayout {
                        Button { text: qsTr("Undo changes"); enabled: root.vbanEdited; onClicked: { root.vbanEdited = false; root.loadVban() } }
                        Button { text: qsTr("Apply"); enabled: root.vbanEdited; onClicked: { EngineClient.command({ cmd: "set_vban", config: root.vbanDraft }); root.vbanEdited = false } }
                    }
                }
            }

            // ---- Remote ----
            ColumnLayout {
                Hint { text: qsTr("Lets other apps or devices control SpudMix over the network with a secret token. Off by default. Not encrypted: trusted networks only.") }
                Switch {
                    text: qsTr("Enable remote control")
                    checked: EngineClient.remote.listening ?? false
                    onToggled: EngineClient.command({ cmd: "set_remote", enabled: checked })
                }
                RowLayout {
                    Label { text: qsTr("Who can connect"); color: Theme.text }
                    ComboBox {
                        model: [qsTr("This PC only"), qsTr("Devices on my home network")]
                        currentIndex: (EngineClient.remote.config?.bind ?? "127.0.0.1") === "0.0.0.0" ? 1 : 0
                        onActivated: EngineClient.command({ cmd: "set_remote", bind: currentIndex === 1 ? "0.0.0.0" : "127.0.0.1" })
                    }
                }
                Label { text: qsTr("Port: %1").arg(EngineClient.remote.config?.port ?? 7980); color: Theme.text }
                RowLayout {
                    Label { text: qsTr("Token"); color: Theme.text }
                    TextField { readOnly: true; text: EngineClient.remote.config?.token ?? ""; Layout.fillWidth: true; font.family: "monospace"; echoMode: showToken.checked ? TextInput.Normal : TextInput.Password }
                    CheckBox { id: showToken; text: qsTr("Show") }
                    Button { text: qsTr("New token"); onClicked: EngineClient.command({ cmd: "set_remote", new_token: true }) }
                }
                Hint { text: qsTr("Clients connect with TCP and first send: {\"cmd\":\"auth\",\"token\":\"<token>\"}. See docs/CONTROL_PROTOCOL.md.") }
                Item { Layout.fillHeight: true }
            }

            // ---- MIDI ----
            ColumnLayout {
                Hint { text: EngineClient.midi.connected ? qsTr("MIDI ready. Controllers are connected automatically.") : qsTr("MIDI is not available on this system.") }
                Label { text: qsTr("Learn a new control"); color: Theme.accent; font.bold: true }
                RowLayout {
                    ComboBox {
                        id: learnTarget
                        Layout.fillWidth: true
                        model: root.stripNames.map(n => "Strip[" + n + "].Gain = @midi").concat(
                               root.busNames.map(n => "Bus[" + n + "].Gain = @midi"),
                               root.stripNames.map(n => "Strip[" + n + "].Mute = toggle"),
                               EngineClient.macros.map(m => "Macro: " + m.label))
                    }
                    Button {
                        text: EngineClient.midi.learning ? qsTr("Move a control now…") : qsTr("Learn")
                        onClicked: {
                            const t = learnTarget.currentText
                            if (t.startsWith("Macro: ")) {
                                const m = EngineClient.macros[learnTarget.currentIndex - (learnTarget.count - EngineClient.macros.length)]
                                EngineClient.command({ cmd: "midi_learn", macro: m.id })
                            } else {
                                EngineClient.command({ cmd: "midi_learn", script: t })
                            }
                            EngineClient.command({ cmd: "get_midi" })
                        }
                    }
                    Button { text: qsTr("Cancel"); visible: EngineClient.midi.learning ?? false; onClicked: { EngineClient.command({ cmd: "midi_learn_cancel" }); EngineClient.command({ cmd: "get_midi" }) } }
                }
                Label { text: qsTr("Mappings"); color: Theme.accent; font.bold: true }
                ListView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: EngineClient.midi.mappings ?? []
                    delegate: RowLayout {
                        required property var modelData
                        width: ListView.view.width
                        Text { text: (modelData.type === "cc" ? "CC " : "Note ") + modelData.number + " (ch " + modelData.channel + ")"; color: Theme.text; Layout.preferredWidth: 140 }
                        Text { text: modelData.script ?? ("Macro " + modelData.macro); color: Theme.textDim; elide: Text.ElideRight; Layout.fillWidth: true }
                        Button { text: "✕"; Accessible.name: qsTr("Delete mapping"); onClicked: EngineClient.command({ cmd: "delete_midi_mapping", id: modelData.id }) }
                    }
                }
            }

            // ---- Hotkeys ----
            ColumnLayout {
                Hint { text: qsTr("Give your macro buttons keyboard shortcuts that work in any app, even in games. Your desktop will ask which keys to use.") }
                Button {
                    text: qsTr("Set up shortcuts for my macros")
                    enabled: Hotkeys.available && EngineClient.macros.length > 0
                    onClicked: Hotkeys.bindMacros(EngineClient.macros)
                }
                Text { text: Hotkeys.status; color: Theme.text; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                Item { Layout.fillHeight: true }
            }
        }
    }
}
