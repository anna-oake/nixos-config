import QtQuick
import QtQuick.Layouts

Rectangle {
    id: card
    property string title
    default property alias contents: body.data
    Layout.fillWidth: true
    Layout.fillHeight: true
    color: Theme.surface
    border.color: Theme.line
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12
        RowLayout {
            Rectangle { implicitWidth: 5; implicitHeight: 16; color: Theme.red }
            Readout { text: card.title.toUpperCase(); font.letterSpacing: 1.5; font.pixelSize: 13 }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.line }
        }
        ColumnLayout {
            id: body
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8
        }
    }
}
