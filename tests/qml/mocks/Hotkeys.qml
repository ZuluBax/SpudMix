pragma Singleton
import QtQuick

// Test stand-in for the C++ Hotkeys (desktop portal) object.
QtObject {
    property string status: "test"
    readonly property bool available: false
    signal triggered(string id, bool pressed)
    function bindMacros(list) {}
}
