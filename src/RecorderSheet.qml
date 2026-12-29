import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Popup {
    id: sheet
    property bool rtl: false
    property string page: ""
    property bool allChannels: false
    property bool flac: false
    readonly property bool small: Overlay.overlay.width < 380 || Overlay.overlay.height < 380
    readonly property var shortcuts: [
        ["Space", qsTr("Record, stop or play")],
        ["P", qsTr("Pause or resume recording")],
        ["1–4", qsTr("Select a row")],
        ["Tab ↑ ↓ Enter", qsTr("Select a microphone")],
        ["A", qsTr("Toggle all microphones")],
        ["N", qsTr("Noise reduction")],
        ["L", qsTr("Recordings")],
        ["←  →", qsTr("Seek five seconds")],
        ["E", qsTr("Export")],
        ["Ctrl+N", qsTr("New recording")],
        ["Ctrl+Z", qsTr("Undo selection")],
        ["Ctrl+Shift+Z", qsTr("Redo selection")],
        ["?", qsTr("Shortcuts")],
        ["Q", qsTr("Quit")]
    ]

    function showPage(value) {
        page = value
        allChannels = false
        flac = false
        scroll.contentY = 0
        open()
    }

    component SheetButton: ActionButton {
        focusPolicy: Qt.TabFocus
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
    }

    onOpened: closeButton.forceActiveFocus(Qt.PopupFocusReason)
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(460, parent.width - (small ? 16 : 36))
    height: Math.min(parent.height - (small ? 14 : 36), sheetHeader.height + body.implicitHeight + padding * 2 + 6)
    modal: true
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, theme.light ? .32 : .60) }
    focus: true
    padding: small ? 12 : 20
    Material.roundedScale: theme.radius
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    background: Rectangle {
        color: theme.background
        radius: theme.radius
        border.color: theme.divider
    }
    contentItem: Item {
        LayoutMirroring.enabled: sheet.rtl
        LayoutMirroring.childrenInherit: true
        RowLayout {
            id: sheetHeader
            anchors.left: parent.left
            anchors.right: parent.right
            height: 46
            Ink {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                font.pixelSize: sheet.small ? 16 : 18
                font.bold: true
                text: sheet.page === "quit" ? qsTr("Finish recording?")
                    : sheet.page === "export" ? qsTr("Export")
                    : sheet.page === "library" ? qsTr("Recordings") : qsTr("Shortcuts")
            }
            SheetButton {
                id: closeButton
                objectName: "closeSheet"
                symbol: "close"
                hint: qsTr("Close")
                onClicked: sheet.close()
            }
        }
        Flickable {
            id: scroll
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: sheetHeader.bottom
            anchors.topMargin: 6
            anchors.bottom: parent.bottom
            contentWidth: width
            contentHeight: body.implicitHeight
            interactive: contentHeight > height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollIndicator.vertical: ScrollIndicator {}
            // In landscape, keyboard focus can move below the visible area
            // while the file-format or location buttons are still offscreen.
            Connections {
                target: scroll.Window.window
                function onActiveFocusItemChanged() {
                    if (!sheet.visible || (sheet.page !== "export" && sheet.page !== "quit")) return
                    const item = scroll.Window.window.activeFocusItem
                    if (!item || !item.activeFocusOnTab || item === closeButton) return
                    const y = item.mapToItem(body, 0, 0).y
                    if (y < scroll.contentY) scroll.contentY = Math.max(0, y)
                    else if (y + item.height > scroll.contentY + scroll.height)
                        scroll.contentY = Math.min(scroll.contentHeight - scroll.height, y + item.height - scroll.height)
                }
            }

            ColumnLayout {
                id: body
                width: scroll.width
                spacing: 12
                ColumnLayout {
                    visible: sheet.page === "quit"
                    spacing: 12
                    Layout.fillWidth: true
                    Ink {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        wrapMode: Text.Wrap
                        text: qsTr("The original channels will be saved before closing.")
                    }
                    SheetButton {
                        objectName: "keepRecording"
                        Layout.fillWidth: true
                        filled: true
                        text: qsTr("Keep recording")
                        onClicked: sheet.close()
                    }
                    SheetButton {
                        objectName: "saveAndQuit"
                        Layout.fillWidth: true
                        framed: true
                        text: qsTr("Save and quit")
                        onClicked: { sheet.close(); backend.quitAfterSaving() }
                    }
                }

                ColumnLayout {
                    visible: sheet.page === "help"
                    Layout.fillWidth: true
                    spacing: 0
                    Repeater {
                        model: sheet.page === "help" ? sheet.shortcuts : []
                        delegate: RowLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.minimumHeight: 34
                            spacing: 6
                            Ink {
                                Layout.preferredWidth: sheet.small ? 98 : 122
                                font.pixelSize: sheet.small ? 12 : 14
                                font.bold: true
                                text: modelData[0]
                                color: theme.accent
                            }
                            Ink {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                font.pixelSize: sheet.small ? 12 : 13
                                text: modelData[1]
                                wrapMode: Text.Wrap
                            }
                        }
                    }
                }

                ColumnLayout {
                    visible: sheet.page === "library"
                    Layout.fillWidth: true
                    spacing: 4
                    Ink {
                        visible: !backend.library.length
                        Layout.fillWidth: true
                        Layout.minimumHeight: 72
                        wrapMode: Text.WordWrap
                        color: theme.soft
                        text: backend.mode === "loading" ? qsTr("Loading…") : qsTr("No recordings yet.")
                    }
                    ListView {
                        id: library
                        objectName: "recordingsList"
                        visible: count > 0
                        clip: true
                        Layout.fillWidth: true
                        Layout.preferredHeight: Math.min(count * 68 - 4, Math.max(64,
                            sheet.parent.height - (sheet.small ? 14 : 36) - sheetHeader.height - 2 * sheet.padding - 6))
                        model: sheet.visible && sheet.page === "library" ? backend.library : []
                        spacing: 4
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollIndicator.vertical: ScrollIndicator {}
                        activeFocusOnTab: true
                        keyNavigationEnabled: true
                        function choose(i) {
                            if (i < 0) return
                            sheet.close()
                            backend.reopen(i)
                        }
                        Keys.onReturnPressed: choose(currentIndex)
                        Keys.onEnterPressed: choose(currentIndex)
                        Keys.onSpacePressed: choose(currentIndex)
                        delegate: AbstractButton {
                            id: entry
                            required property int index
                            required property var modelData
                            objectName: "take-" + index
                            width: library.width
                            height: 64
                            focusPolicy: Qt.NoFocus
                            Material.roundedScale: theme.radius
                            onClicked: library.choose(index)
                            background: Rectangle {
                                border.color: theme.accent
                                border.width: library.activeFocus && entry.ListView.isCurrentItem ? 2 : 0
                                color: entry.pressed ? theme.tinted : theme.surface
                                radius: theme.radius
                            }
                            contentItem: RowLayout {
                                Item { implicitWidth: 6 }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    spacing: 2
                                    Ink {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        text: entry.modelData.date.toLocaleString(Qt.locale(), Locale.ShortFormat)
                                        font.bold: true
                                    }
                                    Ink {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        text: entry.modelData.complete ?
                                            qsTr("%Ln channels", "", entry.modelData.count) + " · "
                                            + (entry.modelData.duration / 1000).toLocaleString(Qt.locale(), "f", 1) + " s"
                                            : qsTr("Interrupted")
                                        font.pixelSize: 12
                                        color: theme.soft
                                    }
                                }
                                Glyph { kind: sheet.rtl ? "back" : "next"; ink: theme.accent }
                                Item { implicitWidth: 4 }
                            }
                        }
                    }
                }

                ColumnLayout {
                    visible: sheet.page === "export"
                    Layout.fillWidth: true
                    spacing: 12
                    RowLayout {
                        Layout.fillWidth: true
                        SheetButton {
                            objectName: "currentAudio"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredWidth: 1
                            text: qsTr("Selected")
                            pointSize: 13
                            active: !sheet.allChannels
                            framed: true
                            onClicked: sheet.allChannels = false
                        }
                        SheetButton {
                            objectName: "allAudio"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredWidth: 1
                            text: qsTr("All tracks")
                            pointSize: 13
                            active: sheet.allChannels
                            framed: true
                            onClicked: {
                                if (backend.selected > 8) sheet.flac = false
                                sheet.allChannels = true
                            }
                        }
                    }
                    Ink {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: sheet.allChannels ? qsTr("One file with the original channels in recording order.")
                            : backend.track === "mix" ? (backend.denoise ? qsTr("Smart mix with noise reduction.")
                                                                      : qsTr("Smart mix without noise reduction."))
                            : qsTr("One original microphone track.")
                        color: theme.soft
                        font.pixelSize: 13
                        wrapMode: Text.Wrap
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        SheetButton {
                            objectName: "wav"
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            text: "WAV"
                            framed: true
                            active: !sheet.flac
                            onClicked: sheet.flac = false
                        }
                        SheetButton {
                            objectName: "flac"
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            text: "FLAC"
                            framed: true
                            active: sheet.flac
                            enabled: !sheet.allChannels || backend.selected <= 8
                            onClicked: sheet.flac = true
                        }
                    }
                    Ink {
                        visible: sheet.flac && (sheet.allChannels ? backend.allBits : backend.bits) === 0
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        wrapMode: Text.Wrap
                        font.pixelSize: 12
                        color: theme.soft
                        text: qsTr("FLAC converts float samples to 24-bit PCM. WAV preserves float samples.")
                    }
                    SheetButton {
                        objectName: "saveDefault"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: qsTr("Save to Exports")
                        symbol: "download"
                        filled: true
                        onClicked: { sheet.close(); backend.exportAudio(sheet.allChannels, sheet.flac, false) }
                    }
                    SheetButton {
                        objectName: "saveAs"
                        Layout.fillWidth: true
                        text: qsTr("Choose location…")
                        framed: true
                        onClicked: { sheet.close(); backend.exportAudio(sheet.allChannels, sheet.flac, true) }
                    }
                }
            }
        }
    }
}
