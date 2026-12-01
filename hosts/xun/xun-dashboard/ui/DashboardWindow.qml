pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Window {
    id: window
    visibility: Window.FullScreen
    title: "Xun dashboard"
    color: Theme.ground
    property string statusText
    property int page: 0
    default property alias pages: stack.data
    readonly property var names: stack.children.map(item => item.pageTitle)
    readonly property real unit: Math.min(width / 1180, height / 720)
    data: Item {
        anchors.centerIn: parent
        width: window.width / Math.max(0.01, window.unit)
        height: window.height / Math.max(0.01, window.unit)
        scale: window.unit
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 22
            spacing: 14
            RowLayout {
                Layout.fillWidth: true
                spacing: 16
                Rectangle {
                    implicitWidth: 94; implicitHeight: 44; color: Theme.red
                    Readout { anchors.centerIn: parent; text: "XUN"; font.pixelSize: 30; color: Theme.ground }
                }
                Text {
                    text: (window.names[window.page] || "").toUpperCase()
                    color: Theme.ink; font.family: Theme.display; font.pixelSize: 44; font.bold: true; font.letterSpacing: 0.6
                }
                Item { Layout.fillWidth: true }
                Readout { text: window.statusText; color: Theme.muted }
                PowerMenu { dialogScale: window.unit }
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.line }
            StackLayout {
                id: stack
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: window.page
                onCurrentIndexChanged: enter.restart()
            }
            OpacityAnimator { id: enter; target: stack; from: 0.65; to: 1; duration: 135 }
            RowLayout {
                spacing: 8
                Repeater {
                    model: window.names
                    ControlKey {
                        required property int index
                        required property string modelData
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        implicitHeight: 54
                        selected: window.page === index
                        text: modelData.toUpperCase()
                        onClicked: if (!selected) {
                            window.page = index
                        }
                    }
                }
            }
        }
    }
}
