import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Effects panel for one strip or bus, opened from its "FX" button.
// Every slider shows the engine's value and sends changes as you drag.
Popup {
    id: root
    property string title: ""
    property bool isBus: false
    property var eq: ({ low: 0, mid: 0, high: 0 })
    property var fx: ({})
    property bool limiter: true
    property bool denoiseAvailable: false
    signal eqMoved(string band, real db)
    signal fxMoved(string effect, real amount)
    signal limiterToggled(bool on)

    modal: true
    focus: true
    padding: 16
    width: 300
    background: Rectangle { color: Theme.panel; radius: Theme.radius; border.color: Theme.accent }

    component FxSlider: RowLayout {
        id: row
        property string label
        property string hint: ""
        property real value
        property real from
        property real to
        property string unit: ""
        signal moved(real v)
        spacing: 8
        opacity: enabled ? 1.0 : 0.4  // make "not available" obvious
        Text { text: row.label; color: Theme.text; font.pixelSize: 12; Layout.preferredWidth: 64 }
        Slider {
            id: s
            from: row.from; to: row.to; stepSize: row.unit === "dB" ? 0.5 : 0.5
            Layout.fillWidth: true
            Accessible.name: root.title + " " + row.label
            ToolTip.visible: hovered && row.hint !== ""
            ToolTip.text: row.hint
            ToolTip.delay: 500
            Binding on value { value: row.value; when: !s.pressed }
            onMoved: row.moved(value)
            TapHandler { onDoubleTapped: row.moved(0) }  // double-click = off / flat
        }
        Text {
            text: (row.unit === "dB" && row.value > 0 ? "+" : "") + row.value.toFixed(1) + (row.unit ? " " + row.unit : "")
            color: Theme.textDim; font.pixelSize: 11; font.family: "monospace"
            Layout.preferredWidth: 56; horizontalAlignment: Text.AlignRight
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 6
        Text { text: qsTr("%1 effects").arg(root.title); color: Theme.accent; font.pixelSize: 15; font.bold: true }

        Text { text: qsTr("EQUALISER"); color: Theme.textDim; font.pixelSize: 11; font.bold: true; Layout.topMargin: 6 }
        FxSlider { label: qsTr("Bass"); hint: qsTr("Low shelf, 120 Hz"); unit: "dB"; from: -12; to: 12; value: root.eq.low ?? 0; onMoved: v => root.eqMoved("low", v) }
        FxSlider { label: qsTr("Mid"); hint: qsTr("Bell, 1.2 kHz"); unit: "dB"; from: -12; to: 12; value: root.eq.mid ?? 0; onMoved: v => root.eqMoved("mid", v) }
        FxSlider { label: qsTr("Treble"); hint: qsTr("High shelf, 6 kHz"); unit: "dB"; from: -12; to: 12; value: root.eq.high ?? 0; onMoved: v => root.eqMoved("high", v) }

        Text { visible: !root.isBus; text: qsTr("PROCESSING (0 = off)"); color: Theme.textDim; font.pixelSize: 11; font.bold: true; Layout.topMargin: 8 }
        FxSlider {
            visible: !root.isBus
            enabled: root.denoiseAvailable
            label: qsTr("Denoise")
            hint: root.denoiseAvailable ? qsTr("Removes background noise from voice (adds 10 ms delay)")
                                        : qsTr("Not available: install the RNNoise library")
            from: 0; to: 10; value: root.fx.denoise ?? 0; onMoved: v => root.fxMoved("denoise", v)
        }
        FxSlider { visible: !root.isBus; label: qsTr("Gate"); hint: qsTr("Silences the mic between words"); from: 0; to: 10; value: root.fx.gate ?? 0; onMoved: v => root.fxMoved("gate", v) }
        FxSlider { visible: !root.isBus; label: qsTr("Comp"); hint: qsTr("Evens out loud and quiet parts"); from: 0; to: 10; value: root.fx.comp ?? 0; onMoved: v => root.fxMoved("comp", v) }
        FxSlider { visible: !root.isBus; label: qsTr("Delay"); hint: qsTr("Echo, 300 ms"); from: 0; to: 10; value: root.fx.delay ?? 0; onMoved: v => root.fxMoved("delay", v) }
        FxSlider { visible: !root.isBus; label: qsTr("Reverb"); hint: qsTr("Room ambience"); from: 0; to: 10; value: root.fx.reverb ?? 0; onMoved: v => root.fxMoved("reverb", v) }

        RowLayout {
            visible: root.isBus
            Layout.topMargin: 8
            Switch {
                id: lim
                checked: root.limiter
                Accessible.name: qsTr("%1 limiter").arg(root.title)
                onToggled: { root.limiterToggled(checked); checked = Qt.binding(() => root.limiter) }
            }
            Text {
                text: qsTr("Limiter (keeps output under -1 dB; protects ears and speakers)")
                color: Theme.text; font.pixelSize: 12; wrapMode: Text.WordWrap; Layout.fillWidth: true
            }
        }
        Button { text: qsTr("Close"); Layout.alignment: Qt.AlignRight; onClicked: root.close() }
    }
}
