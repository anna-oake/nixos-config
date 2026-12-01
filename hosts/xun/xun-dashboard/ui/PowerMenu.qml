pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Shapes

ControlKey {
    id: trigger
    required property real dialogScale
    implicitWidth: 48
    implicitHeight: 48
    Accessible.name: qsTr("Power menu")

    component Glyph: Shape {
        id: glyph
        required property bool reboot
        required property color ink
        width: 40
        height: 40
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeWidth: 3.5
            strokeColor: glyph.ink
            fillColor: "transparent"
            PathSvg {
                path: glyph.reboot
                    ? "M 28,8 A 14,14 0 1,1 9,11 M 9,4 V 12 H 17"
                    : "M 12,9 A 14,14 0 1,0 28,9 M 20,2 V 20"
            }
        }
    }

    contentItem: Item {
        Glyph {
            anchors.centerIn: parent
            scale: 0.6
            reboot: false
            ink: trigger.down ? Theme.ground : Theme.ink
        }
    }
    onClicked: menu.open()

    Basic.Popup {
        id: menu
        parent: Basic.Overlay.overlay
        anchors.centerIn: parent
        scale: trigger.dialogScale
        width: 304
        padding: 24
        modal: true
        focus: true
        property bool pending: false
        property string errorText: ""
        closePolicy: pending ? Basic.Popup.NoAutoClose : Basic.Popup.CloseOnEscape | Basic.Popup.CloseOnPressOutside
        onOpened: {
            errorText = ""
            cancel.forceActiveFocus()
        }
        onClosed: trigger.forceActiveFocus()
        Basic.Overlay.modal: Rectangle { color: "#9908090a" }
        background: Rectangle { color: Theme.surface; border.color: Theme.red }

        Connections {
            target: PeripheralTests
            function onPowerRequestFinished(error: string) {
                menu.pending = false
                menu.errorText = error
                if (!error)
                    menu.close()
            }
        }

        contentItem: Column {
            spacing: 18
            Readout { text: qsTr("POWER"); color: Theme.red }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 24
                Repeater {
                    model: [qsTr("Reboot"), qsTr("Shut down")]
                    Basic.Button {
                        id: action
                        required property int index
                        required property string modelData
                        enabled: !menu.pending && PeripheralTests.readings.hardwareAvailable
                        text: modelData
                        padding: 0
                        opacity: enabled ? 1 : 0.55
                        background: Item {}
                        contentItem: Column {
                            spacing: 10
                            Rectangle {
                                width: 96
                                height: 96
                                color: action.down || action.visualFocus ? Theme.red : Theme.well
                                border.color: action.hovered || action.visualFocus ? Theme.red : Theme.muted
                                Glyph {
                                    anchors.centerIn: parent
                                    reboot: action.index === 0
                                    ink: action.down || action.visualFocus ? Theme.ground : Theme.ink
                                }
                            }
                            Readout {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: action.text.toUpperCase()
                            }
                        }
                        onClicked: {
                            menu.pending = true
                            menu.errorText = ""
                            PeripheralTests.requestPower(index === 0)
                        }
                    }
                }
            }
            Readout { width: parent.width; visible: menu.errorText.length > 0; text: menu.errorText }
            ControlKey {
                id: cancel
                anchors.right: parent.right
                enabled: !menu.pending
                text: qsTr("Cancel")
                onClicked: menu.close()
            }
        }
    }
}
