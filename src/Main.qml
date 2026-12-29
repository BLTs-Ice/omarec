import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: panel.width
    height: panel.height
    minimumWidth: 280
    minimumHeight: 236
    visible: true
    title: "Omarec"
    color: theme.background
    font.family: "JetBrainsMono Nerd Font"
    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground
    readonly property bool rightToLeft: translator.language.length > 0 && Qt.locale().textDirection === Qt.RightToLeft
    readonly property bool dense: width < 365 || height < 615
    readonly property bool landscape: width >= 690 && width > height * 1.12
                                      || width >= 448 && height < 454
    readonly property int edge: width < 365 || height < 390 ? 12 : width < 550 ? 20 : 30
    readonly property int gutter: Math.max(edge, width > height && panel.touch ? panel.notch + 5 : 0)
    // The shell normally reserves the status bar. Only a full-panel view
    // needs extra room at the top for a portrait cutout.
    readonly property int inset: panel.touch && height > width && panel.fullHeight > 0
                                && height >= panel.fullHeight - 1 ? panel.notch : 0
    readonly property int mast: height < 500 ? 46 : dense ? 52 : 64
    readonly property bool free: !sheet.visible
    property bool safeClose: false

    function library() {
        if (backend.capturing || backend.busy) return
        backend.browse()
        sheet.showPage("library")
    }
    function exportTake() {
        if (backend.mode === "review") sheet.showPage("export")
    }
    function help() {
        if (sheet.visible) sheet.close()
        else sheet.showPage("help")
    }
    function finish() {
        if (backend.capturing) sheet.showPage("quit")
        else backend.quitAfterSaving()
    }
    onClosing: event => {
        if (safeClose) return
        if (backend.capturing || backend.busy) {
            event.accepted = false
            finish()
        }
    }
    Connections {
        target: backend
        function onQuitReady() {
            win.safeClose = true
            win.close()
        }
    }
    Shortcut { sequence: "?"; enabled: win.free || sheet.page === "help"; onActivated: win.help() }
    Shortcut { sequence: "Q"; enabled: win.free; onActivated: win.close() }
    Shortcut { sequence: "Space"; enabled: win.free; autoRepeat: false; onActivated: backend.activate() }
    Shortcut { sequence: "P"; enabled: win.free; autoRepeat: false; onActivated: backend.pauseRecording() }
    Shortcut { sequence: "A"; enabled: win.free; autoRepeat: false; onActivated: backend.selectAll() }
    Shortcut { sequence: "N"; enabled: win.free; autoRepeat: false; onActivated: backend.toggleNoise() }
    Shortcut { sequence: "L"; enabled: win.free; onActivated: win.library() }
    Shortcut { sequence: "E"; enabled: win.free; onActivated: win.exportTake() }
    Shortcut { sequence: "Ctrl+N"; enabled: win.free; onActivated: backend.newTake() }
    Shortcut { sequence: "Left"; enabled: win.free; onActivated: backend.seek(backend.position - 5000) }
    Shortcut { sequence: "Right"; enabled: win.free; onActivated: backend.seek(backend.position + 5000) }
    Shortcut { sequences: [StandardKey.Undo]; enabled: win.free; onActivated: backend.history(false) }
    Shortcut { sequences: [StandardKey.Redo]; enabled: win.free; onActivated: backend.history(true) }
    Shortcut { sequence: "1"; enabled: win.free; autoRepeat: false; onActivated: backend.toggleInput(0) }
    Shortcut { sequence: "2"; enabled: win.free; autoRepeat: false; onActivated: backend.toggleInput(1) }
    Shortcut { sequence: "3"; enabled: win.free; autoRepeat: false; onActivated: backend.toggleInput(2) }
    Shortcut { sequence: "4"; enabled: win.free; autoRepeat: false; onActivated: backend.toggleInput(3) }

    Item {
        id: screenBody
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(parent.width, win.landscape ? 1250 : 740)
        height: parent.height
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            id: bar
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: win.gutter
            anchors.rightMargin: Math.max(2, win.gutter - 10)
            y: win.inset
            height: win.mast
            spacing: 8
            Glyph {
                objectName: "brandMark"
                kind: "logo"
                ink: theme.accent
                Layout.preferredHeight: 25
                Layout.preferredWidth: 25
            }
            Ink {
                text: "Omarec"
                font.pixelSize: win.dense ? 17 : 20
                font.bold: true
            }
            Ink {
                visible: backend.demo
                text: qsTr("Demo")
                color: theme.soft
                font.pixelSize: 11
            }
            Item { Layout.fillWidth: true }
            ActionButton {
                objectName: "libraryButton"
                symbol: "folder"
                text: screenBody.width >= 660 ? qsTr("Recordings") : ""
                hint: qsTr("Recordings")
                enabled: !backend.capturing && !backend.busy
                onClicked: win.library()
            }
            ActionButton {
                objectName: "helpButton"
                symbol: "help"
                hint: qsTr("Shortcuts")
                onClicked: win.help()
            }
        }
        Rectangle {
            anchors.top: bar.bottom
            height: 1
            width: parent.width
            color: theme.divider
        }

        Item {
            id: deck
            anchors.top: bar.bottom
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: win.gutter
            anchors.rightMargin: win.gutter
            anchors.topMargin: win.height < 290 ? 0 : win.height < 500 ? 5 : win.dense ? 10 : 18
            anchors.bottomMargin: Math.max(win.height < 290 ? 4 : win.height < 500 ? 8 : win.dense ? 12 : 20,
                                          panel.touch ? Math.ceil(panel.corner * .48) : 0)
            readonly property int gap: win.height < 500 ? 6 : win.dense ? 8 : 16
            readonly property int middle: win.width < 580 ? 22 : 46
            readonly property int column: Math.round((width - middle) * (win.width < 580 ? .45 : .53))
            readonly property int rightWidth: win.landscape ? width - column - middle : width
            readonly property int footer: win.height < 500 ? 46 : win.dense ? 52 : 60
            readonly property int listHeight: Math.min(backend.review ? 440 : 384,
                Math.max(170, 105 + Math.min(4, Math.max(3, backend.inputs.length)) * 60))
            readonly property int minimumList: 50 + Math.min(backend.review ? 4 : 3, Math.max(2, backend.inputs.length)) * 44
                                                     + (backend.review && win.height < 528 ? 0 : backend.capturing ? 28 : 44)
            readonly property int topHeight: win.landscape ? height - footer - gap :
                Math.max(78, Math.min(height - footer - 2 * gap - minimumList,
                    (height - footer - gap) * .54, Math.max((height - footer - gap) * .39,
                    height - footer - 2 * gap - listHeight)))

            Stage {
                id: stage
                objectName: "stage"
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.topMargin: win.landscape && win.height > 500 ? 10 : 0
                width: win.landscape ? deck.column : parent.width
                height: deck.topHeight - anchors.topMargin
                dense: win.dense || width < 330
            }

            Rectangle {
                visible: win.landscape
                anchors.left: parent.left
                anchors.leftMargin: deck.column + deck.middle / 2
                height: parent.height
                width: 1
                color: theme.divider
            }
            Channels {
                id: channels
                objectName: "channels"
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.topMargin: win.landscape ? 0 : deck.topHeight + deck.gap
                width: deck.rightWidth
                height: parent.height - anchors.topMargin - (win.landscape ? 0 : deck.footer + deck.gap)
                dense: win.dense || width < 329 || height < 282
                hideHeading: backend.review && height < 274
                target: win.landscape || parent.height > 830 ? 70 : 58
            }
            Transport {
                id: transport
                objectName: "transport"
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                width: stage.width
                height: deck.footer
                onRequestExport: win.exportTake()
            }
        }
        Rectangle {
            id: note
            objectName: "notice"
            visible: backend.notice.length > 0
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: win.gutter
            anchors.rightMargin: win.gutter
            anchors.top: bar.bottom
            anchors.topMargin: 5
            height: Math.max(48, noticeLabel.implicitHeight + 18)
            radius: theme.radius
            color: theme.background
            border.color: backend.error ? theme.colors.red : theme.accent
            Ink {
                id: noticeLabel
                anchors.left: parent.left
                anchors.leftMargin: 12
                anchors.right: closeNote.left
                anchors.verticalCenter: parent.verticalCenter
                text: backend.notice
                font.pixelSize: 13
                maximumLineCount: 5
                wrapMode: Text.Wrap
            }
            ActionButton {
                id: closeNote
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                hint: qsTr("Dismiss")
                symbol: "close"
                onClicked: backend.dismiss()
            }
        }
    }

    RecorderSheet {
        id: sheet
        objectName: "sheet"
        rtl: win.rightToLeft
    }
}
