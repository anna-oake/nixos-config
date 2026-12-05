import QtQuick
import QtQuick.Layouts

RowLayout {
    readonly property string pageTitle: "Radio & power"
    spacing: 12
    onVisibleChanged: if (!visible) PeripheralTests.stopScan()
    Card {
        title: "Bluetooth LE discovery"
        Layout.preferredWidth: 620
        Readout { text: PeripheralTests.readings.ble || "Start a scan to find nearby BLE devices."; Layout.fillWidth: true; color: Theme.muted }
        Rectangle {
            Layout.fillWidth: true; Layout.fillHeight: true; color: Theme.well
            ListView {
                anchors.fill: parent; anchors.margins: 12; clip: true
                model: PeripheralTests.readings.devices || []
                delegate: Item {
                    required property string modelData
                    width: ListView.view.width; height: 64
                    Readout { anchors.verticalCenter: parent.verticalCenter; width: parent.width; text: parent.modelData; elide: Text.ElideRight }
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line }
                }
            }
        }
        ControlKey { text: PeripheralTests.readings.bleButton || "Start BLE scan"; enabled: PeripheralTests.readings.hardwareAvailable; onClicked: PeripheralTests.toggleScan() }
    }
    Card {
        title: "System status"
        Layout.preferredWidth: 380
        Repeater {
            model: ["Battery", "Network", "Bluetooth adapter"]
            ColumnLayout {
                id: metric
                required property int index
                required property string modelData
                Layout.fillWidth: true; Layout.fillHeight: true
                Readout { text: metric.modelData.toUpperCase(); color: Theme.muted; font.letterSpacing: 2 }
                Readout { text: PeripheralTests.readings[["battery", "network", "adapter"][metric.index]] || "Unavailable"; font.pixelSize: 28; Layout.fillWidth: true }
                Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.line }
            }
        }
        ControlKey { text: "Refresh status"; enabled: PeripheralTests.readings.hardwareAvailable; onClicked: PeripheralTests.refresh() }
    }
}
