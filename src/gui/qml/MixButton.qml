import QtQuick
import QtQuick.Controls.Basic

// A small toggle button (A1/B1 routing, Mute, Solo). Keyboard: Tab to focus, Space to toggle.
// Deliberately NOT checkable: a click only asks the engine to change, and
// `checked` shows what the engine reports. A self-toggling button would break
// its binding and could show a state the engine does not have.
Button {
    id: root
    property color onColor: Theme.routeOn
    property string tip: ""
    checkable: false
    Accessible.checkable: true
    Accessible.checked: checked
    implicitWidth: 36
    implicitHeight: 26
    font.pixelSize: 12
    font.bold: true
    Accessible.name: tip !== "" ? tip : text
    ToolTip.visible: hovered && tip !== ""
    ToolTip.text: tip
    ToolTip.delay: 600

    contentItem: Text {
        text: root.text
        font: root.font
        color: root.checked ? "#101114" : Theme.text
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
    background: Rectangle {
        radius: 4
        color: root.checked ? root.onColor : Theme.buttonOff
        border.color: root.activeFocus ? Theme.accent : Theme.panelBorder
        border.width: root.activeFocus ? 2 : 1
    }
}
