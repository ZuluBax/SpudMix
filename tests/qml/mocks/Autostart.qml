pragma Singleton
import QtQuick

// Test stand-in for the C++ Autostart (start at login) object.
QtObject {
    property bool windowAtLogin: false
    property bool startMinimised: false
    property bool engineAtLogin: true
    property bool engineServiceInstalled: true
    property string lastError: ""
    property var log: []
    function setWindowAtLogin(on, minimised) { log.push("window " + on + " " + minimised); windowAtLogin = on; startMinimised = on && minimised; return true }
    function setEngineAtLogin(on) { log.push("engine " + on); engineAtLogin = on; return true }
}
