import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import SpudMix

ApplicationWindow {
    id: window
    title: "SpudMix"
    visible: true
    width: 760
    height: 560
    minimumWidth: 480
    minimumHeight: 480
    color: Theme.window

    readonly property var busNames: EngineClient.buses.map(b => b.name)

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
        anchors.fill: parent
        anchors.margins: 16
        visible: EngineClient.connected
        contentWidth: mixer.implicitWidth

        RowLayout {
            id: mixer
            height: Math.max(440, window.height - 48 - 32 - 24)
            spacing: 24

            ColumnLayout {
                Layout.fillHeight: true
                Text { text: qsTr("INPUTS"); color: Theme.textDim; font.pixelSize: 12; font.bold: true }
                Row {
                    Layout.fillHeight: true
                    spacing: 8
                    Repeater {
                        model: EngineClient.strips
                        ChannelStrip {
                            required property var modelData
                            required property int index
                            height: parent.height
                            name: modelData.name
                            subtitle: window.subtitleFor(modelData.name)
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
                        }
                    }
                }
            }

            Rectangle { Layout.fillHeight: true; width: 1; color: Theme.panelBorder }

            ColumnLayout {
                Layout.fillHeight: true
                Text { text: qsTr("BUSES"); color: Theme.textDim; font.pixelSize: 12; font.bold: true }
                Row {
                    Layout.fillHeight: true
                    spacing: 8
                    Repeater {
                        model: EngineClient.buses
                        ChannelStrip {
                            required property var modelData
                            required property int index
                            height: parent.height
                            isBus: true
                            name: modelData.name
                            subtitle: window.subtitleFor(modelData.name)
                            gainDb: modelData.gain_db
                            muted: modelData.mute
                            levels: EngineClient.busMeters[index] ?? [-96, -96]
                            onGainMoved: db => EngineClient.setBusGain(index, db)
                            onMuteToggled: on => EngineClient.setBusMute(index, on)
                        }
                    }
                }
            }
        }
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
