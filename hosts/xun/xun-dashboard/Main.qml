pragma ComponentBehavior: Bound
import QtQuick

DashboardWindow {
    id: shell
    required property var livePlaybackOptions
    required property var cardRows
    required property string settingsError
    dashboard: Item {
        id: page
        property Item expandedCard
        signal dismissed()
        function collapse() {
            if (expandedCard) {
                dismissed()
                expandedCard = null
            }
        }
        Connections {
            target: shell
            function onDiagnosticsChanged() { if (shell.diagnostics) page.collapse() }
        }
        Column {
            width: parent.width
            spacing: 10
            Repeater {
                model: shell.cardRows
                Row {
                    id: row
                    required property var modelData
                    width: page.width
                    spacing: 10
                    Repeater {
                        model: row.modelData
                        Loader {
                            id: slot
                            required property var modelData
                            width: (row.width - row.spacing * (row.modelData.length - 1)) / row.modelData.length
                            enabled: !page.expandedCard || page.expandedCard === item
                            opacity: enabled ? 1 : 0
                            sourceComponent: modelData.type === "camera-strip" ? stripComponent : unknownComponent
                            Component {
                                id: stripComponent
                                CameraStrip {
                                    id: strip
                                    viewport: page
                                    settings: slot.modelData.settings
                                    playbackOptions: shell.livePlaybackOptions
                                    onExpanded: page.expandedCard = strip
                                    Connections {
                                        target: page
                                        function onDismissed() { strip.selectedCamera = "" }
                                    }
                                }
                            }
                            Component {
                                id: unknownComponent
                                Readout { text: qsTr("Unknown card: %1").arg(slot.modelData.type) }
                            }
                        }
                    }
                }
            }
        }
        Readout { visible: !!shell.settingsError; text: shell.settingsError }
        Item {
            anchors.fill: parent
            visible: !!page.expandedCard
            DragHandler {
                enabled: parent.visible
                target: null
                onActiveTranslationChanged: {
                    if (active && activeTranslation.y <= -72
                            && -activeTranslation.y > Math.abs(activeTranslation.x) * 1.5)
                        page.collapse()
                }
            }
            Shortcut { enabled: !!page.expandedCard; sequence: "Escape"; onActivated: page.collapse() }
        }
    }
    statusText: PeripheralTests.readings.battery ? "Battery   " + PeripheralTests.readings.battery : ""
    InputPage {}
    OpticsPage {}
    AudioPage {}
    RadioPage {}
}
