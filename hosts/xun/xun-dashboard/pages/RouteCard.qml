pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Card {
    id: route
    required property int routeIndex
    readonly property var readings: PeripheralTests.readings

    Readout {
        Layout.fillWidth: true
        text: route.routeIndex ? (route.readings.jack || "Checking jack…") : "Internal speakers and microphone"
        color: Theme.muted
    }
    RowLayout {
        Layout.fillHeight: true
        Layout.fillWidth: true
        Repeater {
            model: ["L", "R"]
            ControlKey {
                id: channel
                required property int index
                required property string modelData
                Layout.fillWidth: true
                Layout.fillHeight: true
                enabled: !!route.readings[(index === 0 ? "left" : "right") + route.routeIndex + "Enabled"]
                text: index === 0 ? "Left tone" : "Right tone"
                Accessible.name: route.title + " " + text
                contentItem: ColumnLayout {
                    spacing: 2
                    Readout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        font.pixelSize: 64
                        text: channel.modelData
                        color: channel.down ? Theme.ground : Theme.ink
                    }
                    Readout {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: channel.text.toUpperCase()
                        color: channel.down ? Theme.ground : Theme.muted
                    }
                }
                onClicked: PeripheralTests.testAudio(route.routeIndex, index)
            }
        }
    }
    RowLayout {
        ControlKey {
            Layout.fillWidth: true
            text: "Record mic · 4 s"
            enabled: !!route.readings["record" + route.routeIndex + "Enabled"]
            onClicked: PeripheralTests.testAudio(route.routeIndex, 2)
        }
        ControlKey {
            Layout.fillWidth: true
            text: "Play recording"
            enabled: !!route.readings["play" + route.routeIndex + "Enabled"]
            onClicked: PeripheralTests.testAudio(route.routeIndex, 3)
        }
    }
    Readout {
        Layout.fillWidth: true
        Layout.preferredHeight: 48
        text: route.readings["audio" + route.routeIndex] || ""
    }
}
