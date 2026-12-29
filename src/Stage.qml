import QtQuick
import QtQuick.Layouts

Item {
    id: stage
    property bool dense: false
    readonly property bool review: backend.review
    readonly property bool capture: backend.capturing
    readonly property bool paused: backend.mode === "paused"
    readonly property bool small: height < 195
    readonly property bool tiny: height < 150
    readonly property int size: Math.max(26, Math.min(86, width / 5.65, height * .29))
    readonly property real now: review ? (plot.scrub < 0 ? backend.position : plot.scrub * backend.duration)
                                      : backend.duration
    property string language: translator.language
    function fmt(value, digits) {
        return language ? value.toLocaleString(Qt.locale(), "f", digits) : String(value)
    }
    function padded(value) {
        const text = fmt(Math.floor(value), 0)
        return text.length < 2 ? fmt(0, 0) + text : text
    }
    function clock(ms) {
        const seconds = Math.floor(ms / 1000)
        const hrs = Math.floor(seconds / 3600)
        return (hrs ? padded(hrs) + ":" : "") + padded(seconds / 60 % 60) + ":" + padded(seconds % 60)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: stage.tiny ? 1 : stage.small ? 3 : 7
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.maximumWidth: stage.width
            spacing: 8
            Rectangle {
                implicitWidth: 8
                implicitHeight: 8
                radius: 4
                color: stage.paused ? theme.colors.orange : stage.capture ? theme.colors.red
                       : backend.canRecord || stage.review ? theme.accent : theme.soft
            }
            Ink {
                id: stageTitle
                objectName: "statusLabel"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                font.pixelSize: stage.small ? 12 : 14
                color: stage.capture && !stage.paused ? theme.colors.red : theme.foreground
                font.bold: true
                text: backend.mode === "starting" ? qsTr("Connecting…")
                    : backend.mode === "stopping" ? qsTr("Saving…")
                    : backend.mode === "exporting" ? qsTr("Exporting…")
                    : backend.mode === "preparing" ? qsTr("Preparing audio…")
                    : backend.mode === "loading" ? qsTr("Loading…")
                    : stage.paused ? qsTr("Paused")
                    : stage.capture ? qsTr("Recording")
                    : stage.review ? (backend.playing ? qsTr("Playing") : backend.detail)
                    : backend.canRecord ? qsTr("Ready") : qsTr("Select microphones")
            }
        }
        Row {
            Layout.alignment: Qt.AlignHCenter
            LayoutMirroring.enabled: false
            LayoutMirroring.childrenInherit: true
            spacing: 0
            Ink {
                id: timer
                objectName: "clock"
                font.pixelSize: stage.now >= 3600000 ? stage.size * .76 : stage.size
                font.bold: true
                font.letterSpacing: -1
                text: stage.clock(stage.now)
            }
            Ink {
                anchors.baseline: timer.baseline
                font.pixelSize: timer.font.pixelSize * .58
                color: theme.soft
                font.bold: true
                text: "." + stage.padded(stage.now / 10 % 100)
            }
        }
        WavePlot {
            id: plot
            objectName: "waveform"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 24
            Layout.topMargin: stage.small ? 0 : 6
            Layout.bottomMargin: stage.small ? 0 : 6
            review: stage.review
            capturing: stage.capture
            samples: backend.waveform
            play: backend.duration > 0 ? backend.position / backend.duration : 0
            signal: stage.capture && !stage.paused ? theme.colors.red : theme.accent
            onSeekRequested: value => backend.seek(value * backend.duration)
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Ink {
                Layout.minimumWidth: 0
                color: theme.soft
                font.pixelSize: stage.dense ? 11 : 12
                text: stage.review ? stage.clock(backend.duration) + "." + stage.padded(backend.duration / 10 % 100)
                    : qsTr("%Ln channels", "", backend.selected)
            }
            Item { Layout.fillWidth: true }
            RowLayout {
                LayoutMirroring.enabled: false
                spacing: 6
                Ink {
                    color: theme.soft
                    font.pixelSize: stage.dense ? 11 : 12
                    text: backend.rate ? stage.fmt(backend.rate / 1000, backend.rate % 1000 ? 1 : 0) + " kHz" : "WAV"
                }
                Ink {
                    color: theme.soft
                    font.pixelSize: stage.dense ? 11 : 12
                    text: "·"
                }
                Ink {
                    color: theme.soft
                    font.pixelSize: stage.dense ? 11 : 12
                    text: backend.rate ? (backend.bits ? stage.fmt(backend.bits, 0) + " bit" : "32f") : qsTr("Auto")
                }
            }
        }
    }
}
