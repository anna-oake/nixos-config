import QtQuick
import QtQuick.Layouts

RowLayout {
    readonly property string pageTitle: "Optics & motion"
    spacing: 12
    onVisibleChanged: if (!visible) PeripheralTests.stopSensors()
    Card {
        Layout.preferredWidth: 640
        title: "Camera monitor"
        Rectangle {
            Layout.fillWidth: true; Layout.fillHeight: true
            color: Theme.well
            Image {
                anchors.fill: parent
                source: PeripheralTests.readings.preview || ""
                fillMode: Image.PreserveAspectFit
                cache: false
            }
            Column {
                anchors.centerIn: parent
                visible: !PeripheralTests.readings.preview
                spacing: 10
                Rectangle { anchors.horizontalCenter: parent.horizontalCenter; width: 36; height: 2; color: Theme.red }
                Readout { text: "NO SIGNAL"; font.pixelSize: 28; font.letterSpacing: 4; color: Theme.muted }
            }
        }
        Readout { text: PeripheralTests.readings.camera || "Choose a camera to start the preview."; Layout.fillWidth: true }
        RowLayout {
            ControlKey { text: "Front camera"; enabled: PeripheralTests.readings.hardwareAvailable; onClicked: PeripheralTests.startCamera(false) }
            ControlKey { text: "Rear camera"; enabled: PeripheralTests.readings.hardwareAvailable; onClicked: PeripheralTests.startCamera(true) }
            ControlKey { text: "Stop preview"; enabled: !!PeripheralTests.readings.stopCameraEnabled; onClicked: PeripheralTests.stopCamera() }
        }
    }
    ColumnLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredWidth: 450
        Card {
            title: "Acceleration"
            Layout.preferredHeight: 330
            Readout { text: "10 s history    /    ±20 m/s²"; color: Theme.muted }
            Repeater {
                model: 3
                RowLayout {
                    id: axisRow
                    required property int index
                    Layout.fillHeight: true
                    Readout {
                        Layout.preferredWidth: 94
                        text: "XYZ"[axisRow.index] + "  " + (PeripheralTests.readings.axes?.length ? PeripheralTests.readings.axes[axisRow.index].toFixed(2) : "—")
                    }
                    Field {
                        id: plot
                        Layout.fillWidth: true; Layout.fillHeight: true
                        MotionTrace {
                            anchors.fill: parent
                            axis: axisRow.index
                            ink: [Theme.green, "#78aacf", "#e4c56b"][axisRow.index]
                        }
                    }
                }
            }
            Readout { Layout.fillWidth: true; text: PeripheralTests.readings.motion || "Ready."; color: Theme.muted }
            ControlKey {
                text: PeripheralTests.readings.motionButton || "Start accelerometer test"
                enabled: PeripheralTests.readings.motionButtonEnabled !== false
                onClicked: PeripheralTests.toggleMotion()
            }
        }
        Card {
            title: "Ambient light"
            Layout.preferredHeight: 125
            Readout { text: PeripheralTests.readings.light || "Ready."; Layout.fillWidth: true; font.pixelSize: 19 }
            Readout { text: "Cover the front sensor. Readings update about every 10 s."; Layout.fillWidth: true; color: Theme.muted }
            ControlKey { text: PeripheralTests.readings.lightButton || "Start light test"; enabled: PeripheralTests.readings.hardwareAvailable; onClicked: PeripheralTests.toggleLight() }
        }
    }
}
