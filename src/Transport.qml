import QtQuick
import QtQuick.Layouts

RowLayout {
    id: transport
    spacing: 10
    readonly property bool review: backend.review
    readonly property bool capture: backend.capturing
    readonly property bool paused: backend.mode === "paused"
    readonly property bool waiting: backend.mode === "starting" || backend.mode === "stopping"
    signal requestExport()

    ActionButton {
        objectName: "secondary"
        visible: transport.capture || transport.review
        enabled: !backend.busy && !transport.waiting
        framed: true
        symbol: transport.review ? "plus" : transport.paused ? "play" : "pause"
        hint: transport.review ? qsTr("New recording") : transport.paused ? qsTr("Resume") : qsTr("Pause")
        Layout.preferredWidth: transport.height
        Layout.fillHeight: true
        onClicked: transport.review ? backend.newTake() : backend.pauseRecording()
    }
    ActionButton {
        objectName: "primary"
        compact: transport.review && transport.width - 2 * (transport.height + transport.spacing) < 115
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumWidth: 0
        filled: true
        enabled: !backend.busy && backend.mode !== "stopping" &&
                 (backend.canRecord || transport.review || transport.capture)
        danger: transport.capture
        symbol: backend.busy ? "" : transport.capture ? "stop" : transport.review
                ? (backend.playing ? "pause" : "play") : "record"
        text: backend.mode === "exporting" ? qsTr("Exporting…") : backend.mode === "loading" ? qsTr("Loading…")
              : backend.mode === "preparing" ? qsTr("Mixing…") : transport.capture ? qsTr("Stop")
              : transport.review ? (backend.playing ? qsTr("Pause") : qsTr("Play")) : qsTr("Record")
        pointSize: 16
        iconSize: 20
        onClicked: backend.activate()
        Rectangle {
            anchors.bottom: parent.bottom
            visible: backend.busy && backend.progress > 0
            height: 3
            color: theme.accentForeground
            width: parent.width * backend.progress
        }
    }
    ActionButton {
        objectName: "exportButton"
        visible: transport.review
        enabled: !backend.busy
        framed: true
        symbol: "download"
        text: transport.width > 430 ? qsTr("Export") : ""
        hint: qsTr("Export")
        Layout.preferredWidth: text.length ? implicitWidth : transport.height
        Layout.fillHeight: true
        onClicked: transport.requestExport()
    }
}
