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

    signal gainMoved(real db)
    signal deviceChosen(string device)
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

            Slider {
                id: fader
                orientation: Qt.Vertical
                from: Theme.faderMinDb
                to: Theme.faderMaxDb
                stepSize: 0.5
                Layout.fillHeight: true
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
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 6
            MixButton {
                text: "M"
                tip: qsTr("Mute %1").arg(root.name)
                onColor: Theme.muteOn
                checked: root.muted
                implicitWidth: root.isBus ? 80 : 46
                onClicked: root.muteToggled(!checked)
            }
            MixButton {
                visible: !root.isBus
                text: "S"
                tip: qsTr("Solo %1").arg(root.name)
                onColor: Theme.soloOn
                checked: root.soloed
                implicitWidth: 46
                onClicked: root.soloToggled(!checked)
            }
        }
    }
}
