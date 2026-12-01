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
        anchors.margins: 10
        spacing: 6
        RowLayout {
            Rectangle { implicitWidth: 3; implicitHeight: 12; color: Theme.red }
            Readout { text: card.title.toUpperCase(); font.letterSpacing: 1; font.pixelSize: 12 }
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
