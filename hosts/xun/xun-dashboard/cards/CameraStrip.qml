pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: strip
    required property var settings
    required property Item viewport
    required property var playbackOptions
    property string selectedCamera: ""
    signal expanded()
    function openCamera(cameraId: string) {
        selectedCamera = cameraId
        expanded()
    }
    implicitHeight: cameras.implicitHeight
    Flow {
        id: cameras
        width: parent.width
        spacing: 10
        Repeater {
            model: strip.settings.cameraIds
            Item {
                id: tile
                required property string modelData
                readonly property bool available: CameraDirectory.cameras[modelData] !== undefined
                readonly property bool expanded: strip.selectedCamera === modelData
                // The Flow keeps every tile's home position while its picture moves.
                height: strip.settings.previewHeight ?? 160
                width: height * previewPlayer.aspectRatio
                z: expanded || picture.expansion > 0 ? 1 : 0
                enabled: !strip.selectedCamera || expanded
                opacity: enabled ? 1 : 0
                Behavior on opacity { OpacityAnimator { duration: 150 } }
                Accessible.role: Accessible.Button
                Accessible.name: CameraDirectory.cameras[modelData] || modelData
                Accessible.onPressAction: tile.open()
                activeFocusOnTab: available
                Keys.onReturnPressed: open()
                Keys.onSpacePressed: open()

                property point tileOrigin
                function open() {
                    if (available) {
                        tileOrigin = tile.mapToItem(strip.viewport, 0, 0)
                        strip.openCamera(modelData)
                    }
                }

                Item {
                    id: picture
                    width: tile.width
                    height: tile.height
                    transformOrigin: Item.TopLeft
                    readonly property real fit: Math.min(strip.viewport.width / width,
                                                         strip.viewport.height / height)
                    // One timeline keeps position, scale and stacking in sync, even on reversal.
                    property real expansion: tile.expanded ? 1 : 0
                    scale: 1 + expansion * (fit - 1)
                    x: expansion * ((strip.viewport.width - width * fit) / 2 - tile.tileOrigin.x)
                    y: expansion * ((strip.viewport.height - height * fit) / 2 - tile.tileOrigin.y)
                    Behavior on expansion {
                        NumberAnimation {
                            duration: tile.expanded ? 320 : 250
                            easing.type: Easing.OutCubic
                        }
                    }

                    readonly property CameraCard nativePlayer: nativeLoader.item as CameraCard
                    readonly property bool nativeAudio: !!nativePlayer && nativePlayer.frameReady && nativePlayer.hasAudio
                    CameraCard {
                        id: previewPlayer
                        anchors.fill: parent
                        cameraId: tile.modelData
                        available: tile.available
                        preview: true
                        audible: tile.expanded && !picture.nativeAudio
                        playbackOptions: strip.playbackOptions
                    }
                    Loader {
                        id: nativeLoader
                        anchors.fill: parent
                        active: tile.expanded
                        sourceComponent: CameraCard {
                            cameraId: tile.modelData
                            available: tile.available
                            preview: false
                            audible: tile.expanded && picture.nativeAudio
                            playbackOptions: strip.playbackOptions
                        }
                    }
                }
                TapHandler { enabled: !tile.expanded; onTapped: tile.open() }
                Rectangle {
                    anchors.fill: parent
                    color: "transparent"
                    border.color: Theme.ink
                    border.width: 2
                    visible: tile.activeFocus && !tile.expanded
                }
            }
        }
    }
    Readout {
        visible: !Object.keys(CameraDirectory.cameras).length
        text: CameraDirectory.status
    }
}
