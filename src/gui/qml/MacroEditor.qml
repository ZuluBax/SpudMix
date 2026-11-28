import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import SpudMix

// Create or edit one macro button.
Dialog {
    id: root
    property var macro: null   // null = new
    title: macro ? qsTr("Edit macro") : qsTr("New macro")
    modal: true
    width: 520
    standardButtons: Dialog.NoButton
    background: Rectangle { color: Theme.panel; radius: Theme.radius; border.color: Theme.accent }

    function openFor(m) {
        macro = m
        label.text = m ? m.label : ""
        mode.currentIndex = m && m.mode === "toggle" ? 1 : 0
        onScript.text = m ? m.on : ""
        offScript.text = m ? m.off : ""
        open()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8
        Label { text: qsTr("Name"); color: Theme.text }
        TextField { id: label; Layout.fillWidth: true; maximumLength: 64; placeholderText: qsTr("e.g. Mute mic") }
        Label { text: qsTr("Type"); color: Theme.text }
        ComboBox { id: mode; model: [qsTr("Push (runs while held)"), qsTr("Toggle (on / off)")]; Layout.fillWidth: true }
        Label { text: mode.currentIndex === 1 ? qsTr("When switched ON") : qsTr("When pressed"); color: Theme.text }
        TextArea { id: onScript; Layout.fillWidth: true; Layout.preferredHeight: 70; placeholderText: "Strip[H1].Mute = 1"; font.family: "monospace" }
        Label { text: mode.currentIndex === 1 ? qsTr("When switched OFF") : qsTr("When released (optional)"); color: Theme.text }
        TextArea { id: offScript; Layout.fillWidth: true; Layout.preferredHeight: 70; placeholderText: "Strip[H1].Mute = 0"; font.family: "monospace" }
        Text {
            text: qsTr("Examples: Strip[V1].Mute = toggle · Bus[A1].Gain += 3 · Strip[H1].B1 = 1 · Strip[H1].Comp = 5")
            color: Theme.textDim; font.pixelSize: 11; wrapMode: Text.WordWrap; Layout.fillWidth: true
        }
        Text { text: EngineClient.lastError; color: Theme.muteOn; wrapMode: Text.WordWrap; Layout.fillWidth: true; visible: text !== "" }
        RowLayout {
            Layout.fillWidth: true
            Button {
                text: qsTr("Delete"); visible: root.macro !== null
                onClicked: { EngineClient.command({ cmd: "delete_macro", id: root.macro.id }); root.close() }
            }
            Item { Layout.fillWidth: true }
            Button { text: qsTr("Cancel"); onClicked: root.close() }
            Button {
                text: qsTr("Save")
                enabled: label.text.trim() !== ""
                onClicked: {
                    let m = { label: label.text.trim(), mode: mode.currentIndex === 1 ? "toggle" : "push", on: onScript.text, off: offScript.text }
                    if (root.macro) m.id = root.macro.id
                    EngineClient.command({ cmd: "save_macro", macro: m })
                    saveCheck.start()
                }
            }
        }
    }
    // Close only if the engine accepted it (errors show above instead).
    Timer { id: saveCheck; interval: 250; onTriggered: if (EngineClient.lastError === "") root.close() }
}
