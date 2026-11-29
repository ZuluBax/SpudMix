import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// One mixer channel: an input strip (with "Sends to" routing and solo) or an
// output bus. It only displays engine state and reports user actions through
// signals; the engine's reply is what actually updates the controls.
Rectangle {
    id: root
    property string name: ""          // code: "H1", "V1", "A1", "B1" (never changes)
    property string label: ""         // the user's name for it ("" = none)
    readonly property string displayName: label !== "" ? label : name
    property real gainDb: 0
    property bool muted: false
    property bool soloed: false
    property bool isBus: false
    property var routes: ({})         // {"A1": true, "B1": false}
    property var sendTargets: []      // [{name, label}] buses shown in "Sends to"
    property var levels: [-96, -96]
    property string kind: "hardware"  // "hardware" (device picker) or "virtual" (fixed)
    property string device: ""
    property var deviceOptions: []
    property var eq: ({ low: 0, mid: 0, high: 0 })
    property var fx: ({})
    property var fxParams: ({})
    property var fxCustom: []
    property var caps: ({})
    property bool limiter: true
    property real limiterCeiling: -1
    property bool denoiseAvailable: false
    readonly property color sectionColor: Theme.colorFor(name)
    // Effects button lights up when any effect is in use. (The bus limiter is on by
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
    signal ceilingMoved(real db)
    signal muteToggled(bool on)
    signal soloToggled(bool on)
    signal routeToggled(string bus, bool on)
    signal renamed(string label)
    signal hideRequested()

    function startRename() { nameEdit.text = root.label; nameEdit.visible = true; nameEdit.forceActiveFocus(); nameEdit.selectAll() }

    Component.onCompleted: if (Window.window && Window.window.openFxFor === name) {
        fxPanel.advanced = Window.window.openFxAdvanced
        fxPanel.open()
    }

    FxPanel {
        id: fxPanel
        parent: Overlay.overlay
        x: Math.round((parent.width - width) / 2)
        y: Math.round((parent.height - height) / 2)
        title: root.displayName
        isBus: root.isBus
        eq: root.eq
        fx: root.fx
        fxParams: root.fxParams
        fxCustom: root.fxCustom
        caps: root.caps
        limiter: root.limiter
        limiterCeiling: root.limiterCeiling
        denoiseAvailable: root.denoiseAvailable
        onEqMoved: (band, db) => root.eqMoved(band, db)
        onFxMoved: (e, v) => root.fxMoved(e, v)
        onFxParamMoved: (e, k, v) => root.fxParamMoved(e, k, v)
        onFxReset: e => root.fxReset(e)
        onLimiterToggled: on => root.limiterToggled(on)
        onBusEqMoved: (band, field, value) => root.busEqMoved(band, field, value)
        onCeilingMoved: db => root.ceilingMoved(db)
    }

    implicitWidth: Theme.stripWidth
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.panelBorder

    // Coloured bar on top: which section this strip belongs to.
    Rectangle {
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: 3
        radius: 2
        color: root.sectionColor
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        anchors.topMargin: 12
        spacing: 7

        // Name (double-click to rename), code tag and the strip menu.
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Item {
                Layout.fillWidth: true
                implicitHeight: 24
                Text {
                    id: nameText
                    anchors.fill: parent
                    visible: !nameEdit.visible
                    text: root.displayName
                    color: Theme.text
                    font.pixelSize: 15
                    font.bold: true
                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignVCenter
                    Accessible.name: qsTr("%1 (%2). Double-click to rename").arg(root.displayName).arg(root.name)
                    // MouseArea (not TapHandler): inside the scrolling mixer a
                    // TapHandler never saw the double-click (found by a window test).
                    MouseArea { anchors.fill: parent; onDoubleClicked: root.startRename() }
                }
                TextField {
                    id: nameEdit
                    anchors.fill: parent
                    visible: false
                    maximumLength: 32
                    font.pixelSize: 13
                    placeholderText: root.name
                    Accessible.name: qsTr("New name for %1").arg(root.name)
                    onAccepted: { root.renamed(text.trim()); visible = false }
                    onActiveFocusChanged: if (!activeFocus) visible = false   // click away = cancel
                    Keys.onEscapePressed: visible = false
                }
            }
            Rectangle {
                implicitWidth: codeText.implicitWidth + 10
                implicitHeight: 18
                radius: 4
                color: root.sectionColor
                Text {
                    id: codeText
                    anchors.centerIn: parent
                    text: root.name
                    color: "#111318"
                    font.pixelSize: 10
                    font.bold: true
                }
            }
            Button {
                id: menuButton
                implicitWidth: 20
                implicitHeight: 22
                text: "⋯"
                Accessible.name: qsTr("%1 options").arg(root.displayName)
                contentItem: Text { text: "⋯"; color: Theme.textDim; font.pixelSize: 15; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                background: Rectangle { radius: 5; color: menuButton.hovered || menuButton.activeFocus ? Theme.chip : "transparent" }
                onClicked: stripMenu.popup(menuButton, 0, menuButton.height)
            }
            Menu {
                id: stripMenu
                MenuItem { text: qsTr("Rename…"); onTriggered: root.startRename() }
                MenuItem { text: qsTr("Hide (keeps working)"); onTriggered: root.hideRequested() }
            }
        }

        // Which device: a picker for hardware, a hint for virtual ones.
        DevicePicker {
            visible: root.kind === "hardware"
            Layout.fillWidth: true
            channelName: root.displayName
            devices: root.deviceOptions
            current: root.device
            onChosen: d => root.deviceChosen(d)
        }
        Text {
            visible: root.kind === "virtual"
            text: root.isBus ? qsTr("Mic “SpudMix %1” for apps").arg(root.name)
                             : qsTr("Apps on “SpudMix %1”").arg(root.name)
            color: Theme.textDim
            font.pixelSize: 11
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            elide: Text.ElideRight
            Layout.fillWidth: true
            Layout.preferredHeight: 28
            verticalAlignment: Text.AlignVCenter
        }

        // Meters (left/right), dB scale and the fader.
        RowLayout {
            Layout.fillHeight: true
            Layout.alignment: Qt.AlignHCenter
            spacing: 6

            LevelMeter {
                levels: root.levels
                Layout.fillHeight: true
                // Same travel as the fader handle's centre, so meter and scale agree.
                Layout.topMargin: fader.topPadding + 9
                Layout.bottomMargin: fader.bottomPadding + 9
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
                        color: modelData === 0 ? Theme.text : Theme.textFaint
                        font.pixelSize: 9
                        font.family: "monospace"
                        anchors.right: parent.right
                        y: fader.topPadding + (1 - pos) * (fader.availableHeight - 18) + 9 - height / 2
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
                Accessible.name: qsTr("%1 gain").arg(root.displayName)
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
                    width: 4
                    height: fader.availableHeight
                    radius: 2
                    color: Theme.meterBack
                    // 0 dB mark
                    Rectangle {
                        width: 26; height: 2
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 9 + (parent.height - 18) * (Theme.faderMaxDb / (Theme.faderMaxDb - Theme.faderMinDb))
                        color: "#5a606b"
                    }
                }
                handle: Rectangle {
                    x: fader.leftPadding + fader.availableWidth / 2 - width / 2
                    y: fader.topPadding + fader.visualPosition * (fader.availableHeight - height)
                    width: 34; height: 18
                    radius: 4
                    color: fader.pressed ? Theme.accent : Theme.text
                    border.color: fader.activeFocus ? Theme.accent : "transparent"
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
            Accessible.name: qsTr("%1 fader %2 dB").arg(root.displayName).arg(root.gainDb.toFixed(1))
        }
        // Live signal level. The peak is held and falls slowly so the number is readable.
        Text {
            id: levelText
            property real held: -96
            readonly property real now: Math.max(root.levels[0] ?? -96, root.levels[1] ?? -96)
            onNowChanged: held = now > held ? now : Math.max(now, held - 0.5)
            text: held <= Theme.faderMinDb ? qsTr("level: silent")
                                           : qsTr("level: %1 dB").arg(Math.round(held))
            color: held > 0 ? Theme.meterHigh : Theme.textFaint
            font.pixelSize: 11
            font.family: "monospace"
            Layout.alignment: Qt.AlignHCenter
        }

        // Where this input goes, by name. The dot has the colour of the
        // section it points at (blue = you hear, purple = apps hear).
        ColumnLayout {
            visible: !root.isBus
            Layout.fillWidth: true
            spacing: 3
            Text { text: qsTr("SENDS TO"); color: Theme.textFaint; font.pixelSize: 10; font.letterSpacing: 0.6 }
            Repeater {
                // Count, not the list: see Main.qml (delegates must survive updates).
                model: root.sendTargets.length
                Button {
                    id: send
                    required property int index
                    readonly property var target: root.sendTargets[index] ?? ({ name: "", label: "" })
                    readonly property bool on: root.routes[target.name] === true
                    readonly property color targetColor: Theme.colorFor(target.name)
                    Layout.fillWidth: true
                    implicitHeight: 24
                    Accessible.name: qsTr("Send %1 to %2").arg(root.displayName).arg(target.label || target.name)
                    Accessible.checkable: true
                    Accessible.checked: on
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("%1 → %2 (%3)").arg(root.displayName).arg(target.label || target.name).arg(target.name)
                    ToolTip.delay: 600
                    onClicked: root.routeToggled(target.name, !on)
                    contentItem: RowLayout {
                        spacing: 7
                        Rectangle { implicitWidth: 8; implicitHeight: 8; radius: 4; color: send.on ? send.targetColor : "#383d46" }
                        Text {
                            text: send.target.label || send.target.name
                            color: send.on ? Theme.text : Theme.textFaint
                            font.pixelSize: 12
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }
                    background: Rectangle {
                        radius: 7
                        color: send.on ? "#20242c" : (send.hovered ? "#181b21" : "transparent")
                        border.color: send.activeFocus ? Theme.accent : (send.on ? send.targetColor : "#252932")
                        border.width: send.activeFocus ? 2 : 1
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            MixButton {
                text: qsTr("Mute")
                tip: qsTr("Mute %1").arg(root.displayName)
                onColor: Theme.muteOn
                onTextColor: "#ffffff"
                checked: root.muted
                Layout.fillWidth: true
                onClicked: root.muteToggled(!checked)
            }
            MixButton {
                visible: !root.isBus
                text: qsTr("Solo")
                tip: qsTr("Solo %1 (hear only this input)").arg(root.displayName)
                onColor: Theme.soloOn
                checked: root.soloed
                Layout.fillWidth: true
                onClicked: root.soloToggled(!checked)
            }
        }
        MixButton {
            text: qsTr("Effects")
            tip: qsTr("Effects for %1").arg(root.displayName)
            onColor: "#33270f"
            onTextColor: Theme.accent
            onBorderColor: Theme.accent
            checked: root.fxInUse
            Layout.fillWidth: true
            onClicked: fxPanel.open()
        }
    }
}
