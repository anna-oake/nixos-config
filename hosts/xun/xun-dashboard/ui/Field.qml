pragma ComponentBehavior: Bound
import QtQuick

Rectangle {
    id: field
    property int rows: 4
    color: Theme.well
    border.color: Theme.line
    clip: true
    Repeater {
        model: 7
        Rectangle { required property int index; x: (index + 1) * field.width / 8; width: 1; height: field.height; color: "#272b2c" }
    }
    Repeater {
        model: field.rows - 1
        Rectangle { required property int index; y: (index + 1) * field.height / field.rows; width: field.width; height: 1; color: "#272b2c" }
    }
}
