import QtQuick
import QtQuick.Controls.Basic

// Drop-down to choose the hardware device for a strip (input) or A bus (output).
// Shows the engine's current choice; a choice the user makes is sent to the
// engine and only takes effect when the engine confirms it.
ComboBox {
    id: root
    property var devices: []          // [{name, description}]
    property string current: ""       // node name currently assigned ("" = none)
    property string channelName: ""
    signal chosen(string device)

    // "None" first; if the assigned device is unplugged, keep showing it.
    readonly property var options: {
        let list = [{ name: "", description: qsTr("None") }].concat(devices)
        if (current !== "" && !devices.some(d => d.name === current))
            list.push({ name: current, description: qsTr("%1 (unplugged)").arg(current) })
        return list
    }

    model: options
    textRole: "description"
    valueRole: "name"
    implicitHeight: 28
    font.pixelSize: 11
    Accessible.name: qsTr("Device for %1").arg(channelName)
    ToolTip.visible: hovered && displayText.length > 14
    ToolTip.text: displayText
    ToolTip.delay: 500

    // findIndex (not indexOfValue) so the binding re-runs when EITHER the
    // device list or the assigned device changes; they arrive separately.
    Binding on currentIndex {
        value: root.options.findIndex(o => o.name === root.current)
        when: !root.popup.visible
    }
    onActivated: root.chosen(currentValue)

    contentItem: Text {
        leftPadding: 6
        rightPadding: 18
        text: root.displayText
        font: root.font
        color: root.current === "" ? Theme.textDim : Theme.text
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
    background: Rectangle {
        radius: 4
        color: Theme.buttonOff
        border.color: root.activeFocus ? Theme.accent : Theme.panelBorder
        border.width: root.activeFocus ? 2 : 1
    }
    popup.width: Math.max(root.width, 320)
}
