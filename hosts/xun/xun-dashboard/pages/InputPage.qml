import QtQuick
import QtQuick.Layouts

RowLayout {
    readonly property string pageTitle: "Input & panel"
    id: page
    spacing: 12
    property int colorIndex: 0
    readonly property var swatches: ["White", "Black", "Red", "Green", "Blue", "Gray"]
    onVisibleChanged: if (!visible) PeripheralTests.stopCover()
    ColumnLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredWidth: 650
        Card {
            title: "Contact matrix"
            Layout.preferredHeight: 350
            RowLayout {
                Readout {
                    text: contacts.down + " down   /   " + contacts.peak + " peak"
                    Layout.fillWidth: true
                    font.pixelSize: 21
                }
                ControlKey {
                    text: contacts.enabled ? "Reset count" : "Start touch test"
                    onClicked: { contacts.enabled = true; contacts.reset() }
                }
            }
            Field {
                rows: 8
                Layout.fillWidth: true
                Layout.fillHeight: true
                Readout {
                    anchors.centerIn: parent
                    visible: !contacts.enabled || (!contacts.present && !contacts.down)
                    color: Theme.muted
                    text: contacts.present ? "Place fingers on the grid" : "No touchscreen reported by Wayland"
                }
                ContactSurface {
                    id: contacts
                    anchors.fill: parent
                    enabled: false
                    property bool present: PeripheralTests.hasTouch()
                }
                Timer {
                    running: page.visible
                    repeat: true
                    interval: 1500
                    onTriggered: contacts.present = PeripheralTests.hasTouch()
                }
            }
        }
        Card {
            title: "Hardware keys"
            Layout.preferredHeight: 100
            RowLayout {
                Readout { Layout.fillWidth: true; text: PeripheralTests.readings.key || "Volume, power or keyboard" }
                ControlKey { text: PeripheralTests.readings.key ? "Reset key test" : "Start key test"; onClicked: PeripheralTests.armKeys() }
            }
        }
    }
    ColumnLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredWidth: 440
        Card {
            title: "Panel uniformity"
            Layout.preferredHeight: 260
            Rectangle {
                Layout.fillWidth: true; Layout.fillHeight: true
                color: page.swatches[page.colorIndex].toLowerCase()
            }
            RowLayout {
                Readout { Layout.fillWidth: true; text: page.swatches[page.colorIndex] }
                ControlKey { text: "Next color"; onClicked: page.colorIndex = (page.colorIndex + 1) % page.swatches.length }
            }
            RowLayout {
                Readout { Layout.fillWidth: true; text: "Backlight"; color: Theme.muted }
                Repeater {
                    model: [10, 50, 100]
                    ControlKey {
                        required property int modelData
                        implicitWidth: 67; text: modelData + "%"
                        enabled: PeripheralTests.readings.hardwareAvailable
                        onClicked: PeripheralTests.setBrightness(Math.round(2047 * modelData / 100))
                    }
                }
            }
            Readout { text: PeripheralTests.readings.brightness || ""; Layout.fillWidth: true; Layout.preferredHeight: 24 }
        }
        Card {
            title: "Magnetic cover"
            Layout.preferredHeight: 140
            Readout { text: PeripheralTests.readings.lid || "Checking cover…"; font.pixelSize: 22 }
            Readout { Layout.fillWidth: true; text: PeripheralTests.readings.cover || ""; color: Theme.muted }
            ControlKey {
                text: PeripheralTests.readings.coverButton || "Start cover test"
                enabled: !!PeripheralTests.readings.coverButtonEnabled
                onClicked: PeripheralTests.toggleCover()
            }
        }
    }
}
