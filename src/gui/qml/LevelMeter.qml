import QtQuick

// Stereo peak meter. Input is [leftDb, rightDb]; -60 dB = empty, +12 dB = full,
// matching the fader scale so meter and fader line up visually.
Item {
    id: root
    property var levels: [-96, -96]
    implicitWidth: 18

    Accessible.role: Accessible.Indicator
    Accessible.name: qsTr("Level %1 dB").arg(Math.round(Math.max(levels[0], levels[1])))

    function fraction(db) {
        return Math.max(0, Math.min(1, (db - Theme.faderMinDb) / (Theme.faderMaxDb - Theme.faderMinDb)))
    }

    Row {
        anchors.fill: parent
        spacing: 2
        Repeater {
            model: 2
            Rectangle {
                width: (root.width - 2) / 2
                height: root.height
                radius: 2
                color: Theme.meterBack
                Rectangle {
                    readonly property real db: root.levels && root.levels.length > index ? root.levels[index] : -96
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: parent.height * root.fraction(db)
                    radius: 2
                    // Green up to -12 dB, yellow to 0 dB, red above (clipping risk).
                    color: db > 0 ? Theme.meterHigh : db > -12 ? Theme.meterMid : Theme.meterLow
                    Behavior on height { NumberAnimation { duration: 60 } }
                }
            }
        }
    }
}
