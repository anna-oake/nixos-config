import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.Button {
    id: key
    property bool selected: false
    implicitWidth: Math.max(100, implicitContentWidth + 32)
    implicitHeight: 46
    leftPadding: 13
    rightPadding: 13
    opacity: enabled ? 1 : 0.42
    contentItem: Readout {
        text: key.text
        font.pixelSize: 14
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        color: key.down || key.selected ? Theme.ground : Theme.ink
    }
    background: Rectangle {
        color: key.down || key.selected ? Theme.red : key.hovered ? "#33201b" : Theme.surface
        border.color: key.visualFocus ? Theme.ink : key.hovered || key.selected ? Theme.red : "#66504b"
        border.width: key.visualFocus ? 2 : 1
    }
}
