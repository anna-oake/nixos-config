import QtQuick
import QtMultimedia

Item {
    id: card
    required property bool preview
    property bool audible: false
    readonly property bool frameReady: (Qt.platform.os === "linux" || player.playing) && !retry.running && monitor.sourceRect.width > 0
    property bool hasAudio: false
    required property bool available
    readonly property real aspectRatio: monitor.sourceRect.height > 0
        ? monitor.sourceRect.width / monitor.sourceRect.height : 4 / 3
    implicitHeight: width / aspectRatio
    required property var playbackOptions
    required property string cameraId
    property int retryDelay: 1000

    function reconnect() {
        if (available && !retry.running) {
            retry.interval = retryDelay
            retryDelay = Math.min(15000, retryDelay * 2)
            retry.start()
        }
    }

    Timer {
        id: retry
        onTriggered: session.open(card.cameraId, card.preview)
    }
    // Qt's custom GStreamer source may report playing after its network stream stalls.
    Timer {
        id: progress
        property double previous: -1
        interval: 6000
        repeat: true
        onTriggered: {
            const timestamp = session.frameTime(monitor.videoSink)
            if (timestamp === previous) {
                stop()
                player.source = ""
                card.reconnect()
            }
            previous = timestamp
        }
    }
    CameraSession {
        id: session
        onOpened: (url, audioTrack) => {
            if (!card.available) return
            card.hasAudio = audioTrack
            if (Qt.platform.os !== "linux") {
                player.source = url
                player.play()
            }
            if (Qt.platform.os === "linux") {
                progress.previous = -1
                progress.restart()
            }
        }
        onFailed: card.reconnect()
    }
    property bool initialized: false
    onAvailableChanged: {
        if (!initialized) return
        if (available) {
            session.open(cameraId, preview)
        } else {
            session.release()
            progress.stop()
            retry.stop()
            player.stop()
            player.source = ""
        }
    }
    onAudibleChanged: session.setMuted(!audible)
    Component.onCompleted: {
        session.attach(monitor.videoSink)
        session.setMuted(!audible)
        initialized = true
        if (available) session.open(cameraId, preview)
    }
    // Keep the audio renderer and playback clock running while the tile is silent.
    AudioOutput { id: speaker; muted: !card.audible }
    MediaPlayer {
        id: player
        videoOutput: Qt.platform.os === "linux" ? null : monitor
        audioOutput: speaker
        playbackOptions: card.playbackOptions
        onErrorOccurred: card.reconnect()
        onMediaStatusChanged: {
            if (mediaStatus === MediaPlayer.EndOfMedia || mediaStatus === MediaPlayer.InvalidMedia)
                card.reconnect()
            else if (mediaStatus === MediaPlayer.BufferedMedia) {
                retry.stop()
                card.retryDelay = 1000
            }
        }
    }
    Rectangle {
        anchors.fill: parent
        visible: card.preview
        color: Theme.well
    }
    VideoOutput {
        id: monitor
        anchors.fill: parent
        fillMode: VideoOutput.PreserveAspectFit
        // Only the native picture blends over the still-playing preview.
        opacity: card.preview || card.frameReady ? 1 : 0
        Behavior on opacity { OpacityAnimator { duration: 180 } }
    }
    Readout {
        anchors.centerIn: parent
        visible: card.preview && !card.frameReady
        text: !card.available ? qsTr("Camera unavailable to this account")
            : retry.running ? qsTr("Connection lost · reconnecting") : qsTr("Connecting…")
    }
}
