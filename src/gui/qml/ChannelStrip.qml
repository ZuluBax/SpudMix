import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// One mixer channel: input strip (with routing + solo) or output bus.
// It only displays engine state and reports user actions through signals;
// the engine's reply is what actually updates the controls.
Rectangle {
    id: root
    property string name: ""
    property string subtitle: ""
    property real gainDb: 0
    property bool muted: false
    property bool soloed: false
    property bool isBus: false
    property var routes: ({})        // {"A1": true, "B1": false}
    property var busNames: []
    property var levels: [-96, -96]
    property string kind: "hardware"   // "hardware" (device picker) or "virtual" (fixed)
    property string device: ""
    property var deviceOptions: []
    property var eq: ({ low: 0, mid: 0, high: 0 })
    property var fx: ({})
    property var fxParams: ({})
    property var fxCustom: []
    property var caps: ({})
    property bool limiter: true
    property bool denoiseAvailable: false
    // FX button lights up when any effect is in use. (The bus limiter is on by
    // default, so it does not count; the mic limiter does.)
    readonly property bool fxInUse: isBus
        ? Object.values(eq).some(b => b && (b.gain !== 0 || b.type === "low_cut" || b.type === "high_cut"))
        : (eq.low ?? 0) !== 0 || (eq.mid ?? 0) !== 0 || (eq.high ?? 0) !== 0 ||
          Object.values(fx).some(v => v > 0) || limiter

    signal gainMoved(real db)
    signal deviceChosen(string device)
    signal eqMoved(string band, real db)
    signal fxMoved(string effect, real amount)
    signal fxParamMoved(string effect, string key, real value)
    signal fxReset(string effect)
    signal limiterToggled(bool on)
    signal busEqMoved(int band, string field, var value)

    Component.onCompleted: if (Window.window && Window.window.openFxFor === name) {
        fxPanel.advanced = Window.window.openFxAdvanced
        fxPanel.open()
    }

    FxPanel {
        id: fxPanel
        parent: Overlay.overlay
        x: Math.round((parent.width - width) / 2)
        y: Math.round((parent.height - height) / 2)
        title: root.name
        isBus: root.isBus
        eq: root.eq
        fx: root.fx
        fxParams: root.fxParams
        fxCustom: root.fxCustom
        caps: root.caps
        limiter: root.limiter
        denoiseAvailable: root.denoiseAvailable
        onEqMoved: (band, db) => root.eqMoved(band, db)
        onFxMoved: (e, v) => root.fxMoved(e, v)
        onFxParamMoved: (e, k, v) => root.fxParamMoved(e, k, v)
        onFxReset: e => root.fxReset(e)
        onLimiterToggled: on => root.limiterToggled(on)
        onBusEqMoved: (band, field, value) => root.busEqMoved(band, field, value)
    }
    signal muteToggled(bool on)
    signal soloToggled(bool on)
    signal routeToggled(string bus, bool on)

    width: Theme.stripWidth
    implicitHeight: 460
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.panelBorder

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 8

        Text {
            text: root.name
            color: root.isBus ? Theme.accent : Theme.text
            font.pixelSize: 17
            font.bold: true
            Layout.alignment: Qt.AlignHCenter
        }
        Text {
            text: root.subtitle
            color: Theme.textDim
            font.pixelSize: 11
            Layout.alignment: Qt.AlignHCenter
        }

        DevicePicker {
            visible: root.kind === "hardware"
            Layout.fillWidth: true
            channelName: root.name
            devices: root.deviceOptions
            current: root.device
            onChosen: d => root.deviceChosen(d)
        }
        Text {
            visible: root.kind === "virtual"
            text: "SpudMix " + root.name
            color: Theme.textDim
            font.pixelSize: 11
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            Layout.fillWidth: true
            Layout.preferredHeight: 28
        }

        // Routing buttons: where this strip is sent (inputs only).
        Flow {
            visible: !root.isBus
            Layout.fillWidth: true
            Layout.preferredHeight: childrenRect.height
            spacing: 4
            Repeater {
                // 8 buses -> 3 compact rows of buttons
                model: root.busNames
                MixButton {
                    required property string modelData
                    text: modelData
                    tip: qsTr("Send %1 to bus %2").arg(root.name).arg(modelData)
                    checked: root.routes[modelData] === true
                    onClicked: root.routeToggled(modelData, !checked)
                }
            }
        }

        RowLayout {
            Layout.fillHeight: true
            Layout.alignment: Qt.AlignHCenter
            spacing: 10

            LevelMeter {
                levels: root.levels
                Layout.fillHeight: true
            }

            // dB scale, lined up with the centre of the fader handle.
            Item {
                id: scale
                Layout.fillHeight: true
                implicitWidth: 22
                Repeater {
                    model: [12, 0, -12, -24, -36, -48, -60]
                    Text {
                        required property int modelData
                        readonly property real pos: (modelData - Theme.faderMinDb) / (Theme.faderMaxDb - Theme.faderMinDb)
                        text: modelData > 0 ? "+" + modelData : modelData
                        color: modelData === 0 ? Theme.text : Theme.textDim
                        font.pixelSize: 9
                        font.family: "monospace"
                        anchors.right: parent.right
                        y: fader.topPadding + (1 - pos) * (fader.availableHeight - 16) + 8 - height / 2
                    }
                }
            }

            Slider {
                id: fader
                orientation: Qt.Vertical
                from: Theme.faderMinDb
                to: Theme.faderMaxDb
                stepSize: 0.5
                Layout.fillHeight: true
                // As wide as the handle, so the whole handle can be grabbed.
                Layout.preferredWidth: 38
                Accessible.name: qsTr("%1 gain").arg(root.name)
                onMoved: root.gainMoved(value)

                // Follow the engine, except while the user is dragging.
                Binding on value { value: root.gainDb; when: !fader.pressed }

                // Double-click resets to 0 dB, like VoiceMeeter.
                TapHandler {
                    acceptedButtons: Qt.LeftButton
                    onDoubleTapped: root.gainMoved(0)
                }

                background: Rectangle {
                    x: fader.leftPadding + fader.availableWidth / 2 - width / 2
                    y: fader.topPadding
                    width: 6
                    height: fader.availableHeight
                    radius: 3
                    color: Theme.meterBack
                    // 0 dB mark
                    Rectangle {
                        width: 18; height: 2
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: parent.height * (Theme.faderMaxDb / (Theme.faderMaxDb - Theme.faderMinDb))
                        color: Theme.textDim
                    }
                }
                handle: Rectangle {
                    x: fader.leftPadding + fader.availableWidth / 2 - width / 2
                    y: fader.topPadding + fader.visualPosition * (fader.availableHeight - height)
                    width: 34; height: 16
                    radius: 3
                    color: fader.pressed ? Theme.accent : Theme.text
                    border.color: fader.activeFocus ? Theme.accent : Theme.panelBorder
                    border.width: 2
                }
            }
        }

        Text {
            text: (root.gainDb > 0 ? "+" : "") + root.gainDb.toFixed(1) + " dB"
            color: Theme.text
            font.pixelSize: 13
            font.family: "monospace"
            Layout.alignment: Qt.AlignHCenter
            Accessible.name: qsTr("%1 fader %2 dB").arg(root.name).arg(root.gainDb.toFixed(1))
        }
        // Live signal level. The peak is held and falls slowly so the number is readable.
        Text {
            id: levelText
            property real held: -96
            readonly property real now: Math.max(root.levels[0] ?? -96, root.levels[1] ?? -96)
            onNowChanged: held = now > held ? now : Math.max(now, held - 0.5)
            text: held <= Theme.faderMinDb ? qsTr("level: silent")
                                           : qsTr("level: %1 dB").arg(Math.round(held))
            color: held > 0 ? Theme.meterHigh : Theme.textDim
            font.pixelSize: 11
            font.family: "monospace"
            Layout.alignment: Qt.AlignHCenter
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 6
            MixButton {
                text: "M"
                tip: qsTr("Mute %1").arg(root.name)
                onColor: Theme.muteOn
                checked: root.muted
                implicitWidth: root.isBus ? 46 : 32
                onClicked: root.muteToggled(!checked)
            }
            MixButton {
                text: "FX"
                tip: qsTr("Effects for %1").arg(root.name)
                onColor: Theme.accent
                checked: root.fxInUse
                implicitWidth: root.isBus ? 46 : 32
                onClicked: fxPanel.open()
            }
            MixButton {
                visible: !root.isBus
                text: "S"
                tip: qsTr("Solo %1").arg(root.name)
                onColor: Theme.soloOn
                checked: root.soloed
                implicitWidth: 32
                onClicked: root.soloToggled(!checked)
            }
        }
    }
}
