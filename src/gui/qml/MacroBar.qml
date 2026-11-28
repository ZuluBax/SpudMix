import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import SpudMix

// Row of macro buttons. Click/hold to run; right-click (or the pencil) to edit.
RowLayout {
    id: root
    spacing: 6
    signal editRequested(var macro)

    Text { text: qsTr("MACROS"); color: Theme.textDim; font.pixelSize: 12; font.bold: true }
    Repeater {
        model: EngineClient.macros
        Button {
            id: btn
            required property var modelData
            text: modelData.label
            implicitHeight: 30
            font.pixelSize: 12
            Accessible.name: qsTr("Macro %1").arg(modelData.label)
            ToolTip.visible: hovered
            ToolTip.text: qsTr("%1 macro. Right-click to edit.").arg(modelData.mode === "toggle" ? qsTr("Toggle") : qsTr("Push"))
            ToolTip.delay: 600
            onPressed: EngineClient.command({ cmd: "trigger_macro", id: modelData.id, pressed: true })
            onReleased: EngineClient.command({ cmd: "trigger_macro", id: modelData.id, pressed: false })
            TapHandler { acceptedButtons: Qt.RightButton; onTapped: root.editRequested(btn.modelData) }
            contentItem: Text {
                text: btn.text; font: btn.font; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                color: btn.modelData.active ? "#101114" : Theme.text
            }
            background: Rectangle {
                radius: 4
                color: btn.modelData.active ? Theme.accent : Theme.buttonOff
                border.color: btn.activeFocus ? Theme.accent : Theme.panelBorder
            }
        }
    }
    Button {
        text: "+"
        implicitWidth: 30; implicitHeight: 30
        Accessible.name: qsTr("New macro")
        ToolTip.visible: hovered; ToolTip.text: qsTr("New macro button")
        onClicked: root.editRequested(null)
    }
}
