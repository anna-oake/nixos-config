import QtQuick

DashboardWindow {
    statusText: PeripheralTests.readings.battery ? "Battery   " + PeripheralTests.readings.battery : ""
    InputPage {}
    OpticsPage {}
    AudioPage {}
    RadioPage {}
}
