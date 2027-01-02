import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

ColumnLayout {
    readonly property string pageTitle: "Audio routes"
    spacing: 12
    RowLayout {
        Layout.fillHeight: true
        spacing: 12
        RouteCard { title: "Built-in audio"; routeIndex: 0 }
        RouteCard { title: "3.5 mm headset"; routeIndex: 1 }
    }
    Card {
        title: "Playback level"
        Layout.maximumHeight: 135
        RowLayout {
            Readout { Layout.preferredWidth: 120; font.pixelSize: 30; text: level.value + "%" }
            Basic.Slider {
                id: level
                Layout.fillWidth: true
                Accessible.name: "Playback volume"
                enabled: PeripheralTests.readings.volumeEnabled !== false
                from: 0; to: 100; stepSize: 1; value: 100
                onMoved: PeripheralTests.setVolume(value)
                background: Rectangle {
                    x: level.leftPadding; y: (level.height - height) / 2
                    width: level.availableWidth; height: 8; color: Theme.line
                    Rectangle { width: parent.width * level.visualPosition; height: parent.height; color: Theme.red }
                }
                handle: Rectangle {
                    x: level.leftPadding + level.visualPosition * (level.availableWidth - width)
                    y: (level.height - height) / 2
                    implicitWidth: 18; implicitHeight: 38; color: level.pressed ? Theme.red : Theme.ink
                }
            }
        }
    }
}
