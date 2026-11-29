import QtQuick
import QtQuick.Controls.Basic

// A toggle button (Mute, Solo, Effects...). Keyboard: Tab to focus, Space to press.
// Deliberately NOT checkable: a click only asks the engine to change, and
// `checked` shows what the engine reports. A self-toggling button would break
// its binding and could show a state the engine does not have.
Button {
    id: root
    property color onColor: Theme.routeOn
    property color onTextColor: "#111318"
    property color onBorderColor: onColor
    property string tip: ""
    checkable: false
    Accessible.checkable: true
    Accessible.checked: checked
    implicitWidth: 34
    implicitHeight: 28
    font.pixelSize: 11
    font.bold: true
    Accessible.name: tip !== "" ? tip : text
    ToolTip.visible: hovered && tip !== ""
    ToolTip.text: tip
    ToolTip.delay: 600

    contentItem: Text {
        text: root.text
        font: root.font
        color: root.checked ? root.onTextColor : Theme.textDim
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
    background: Rectangle {
        radius: 7
        color: root.checked ? root.onColor : (root.hovered ? Theme.chip : "transparent")
        border.color: root.activeFocus ? Theme.accent : (root.checked ? root.onBorderColor : Theme.panelBorder)
        border.width: root.activeFocus ? 2 : 1
    }
}
