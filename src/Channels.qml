import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: root
    property bool dense: false
    property bool hideHeading: false
    property int target: 54
    readonly property bool reviewing: backend.review
    readonly property bool live: backend.capturing
    readonly property bool locked: live || backend.busy
    readonly property int rowHeight: Math.max(44, Math.min(target, Math.floor(
                                          (height - titleBar.height - filter.height - 8) / Math.max(1, list.count))))

    Item {
        id: titleBar
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        visible: !root.hideHeading
        height: root.hideHeading ? 0 : root.dense && root.locked ? 28 : 44
        Ink {
            anchors.left: parent.left
            anchors.right: allButton.left
            anchors.verticalCenter: parent.verticalCenter
            text: root.reviewing ? qsTr("Listen") : qsTr("Microphones")
            font.pixelSize: root.dense ? 14 : 16
            font.bold: true
        }
        ActionButton {
            id: allButton
            objectName: "allButton"
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            height: 44
            visible: !root.reviewing && !root.locked && list.count > 1
            text: qsTr("All")
            hint: qsTr("Toggle all microphones")
            pointSize: 13
            onClicked: backend.selectAll()
            property bool every: list.count === backend.selected
            symbol: every ? "check" : ""
            iconSize: 15
            ink: theme.accent
        }
        Ink {
            visible: root.reviewing || root.live
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            color: theme.soft
            font.pixelSize: 12
            text: root.live ? "dBFS" : "WAV"
        }
    }
    ListView {
        id: list
        objectName: "inputs"
        anchors.top: titleBar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: filter.top
        anchors.bottomMargin: 4
        // Keep the scroll position on long lists while selection changes.
        readonly property var rows: backend.inputs
        model: rows.length
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.VerticalFlick
        interactive: contentHeight > height
        activeFocusOnTab: !root.locked && count > 0
        keyNavigationEnabled: !root.locked
        Keys.onReturnPressed: if (!root.locked) backend.toggleInput(currentIndex)
        Keys.onEnterPressed: if (!root.locked) backend.toggleInput(currentIndex)
        ScrollIndicator.vertical: ScrollIndicator {}
        delegate: AbstractButton {
            id: channel
            required property int index
            readonly property var row: list.rows[index] ?? ({})
            readonly property bool chosen: !!row.selected
            readonly property bool selectedTrack: root.reviewing && chosen
            readonly property real db: root.live && backend.peaks.length > index ? backend.peaks[index] : -96
            objectName: "channel-" + index
            width: list.width
            height: root.rowHeight
            focusPolicy: Qt.NoFocus
            hoverEnabled: true
            enabled: !root.locked
            Material.roundedScale: theme.radius
            Accessible.role: root.reviewing ? Accessible.RadioButton : Accessible.CheckBox
            Accessible.name: row.title + " " + row.detail
            Accessible.checked: chosen
            ToolTip.visible: title.truncated && (hovered || pressed)
            ToolTip.text: Accessible.name
            ToolTip.delay: 550
            onClicked: backend.toggleInput(index)

            background: Rectangle {
                border.width: list.activeFocus && channel.ListView.isCurrentItem ? 2 : 0
                border.color: theme.accent
                color: channel.selectedTrack ? theme.tinted : channel.pressed || channel.hovered ? theme.surface : "transparent"
                radius: theme.radius
                Rectangle {
                    width: parent.width
                    height: 1
                    color: theme.divider
                    visible: !channel.selectedTrack
                }
            }
            contentItem: RowLayout {
                spacing: root.dense ? 8 : 12
                Item { implicitWidth: 0 }
                Glyph {
                    Layout.preferredWidth: 22
                    Layout.preferredHeight: 22
                    kind: channel.row.slot === -2 ? "mix"
                          : ["bottom", "rear", "front", "bottom-right"][channel.row.slot] ?? "mic"
                    ink: channel.chosen ? theme.foreground : theme.soft
                    highlight: channel.chosen ? theme.accent : theme.soft
                }
                Ink {
                    id: title
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: channel.row.title ?? ""
                    color: channel.selectedTrack ? theme.accent : channel.chosen || root.reviewing ? theme.foreground : theme.soft
                    font.pixelSize: root.dense ? 13 : 15
                    font.bold: channel.chosen && !root.live
                }
                Row {
                    id: bars
                    visible: root.live
                    spacing: 2
                    readonly property int units: Math.max(6, Math.floor(channel.width * .32 / 6))
                    Repeater {
                        model: bars.visible ? bars.units : 0
                        Rectangle {
                            required property int index
                            width: 4
                            height: 12
                            radius: Math.min(2, theme.radius)
                            readonly property real value: (index + 1) / bars.units
                            color: value > (channel.db + 72) / 72 ? theme.divider
                                 : value >= .95 ? theme.colors.red : value >= .85 ? theme.colors.yellow : theme.accent
                        }
                    }
                }
                Ink {
                    Layout.preferredWidth: root.live ? 46 : Math.min(implicitWidth, channel.width * .33)
                    horizontalAlignment: Text.AlignRight
                    color: root.live && channel.db > -1 ? theme.colors.red : theme.soft
                    font.pixelSize: 12
                    text: {
                        const locale = translator.language ? Qt.locale() : Qt.locale("en")
                        return !root.live ? (channel.row.detail ?? "") : channel.db <= -96 ? "−∞"
                             : channel.db.toLocaleString(locale, 'f', 1)
                    }
                }
                Rectangle {
                    visible: !root.live
                    Layout.preferredWidth: 21
                    Layout.preferredHeight: 21
                    radius: root.reviewing ? 11 : Math.min(4, theme.radius)
                    color: channel.chosen && !root.reviewing ? theme.accent : "transparent"
                    border.width: 1.5
                    border.color: channel.chosen ? theme.accent : theme.soft
                    Rectangle {
                        visible: channel.selectedTrack
                        anchors.centerIn: parent
                        width: 11
                        height: 11
                        radius: 6
                        color: theme.accent
                    }
                    Glyph {
                        visible: !root.reviewing && channel.chosen
                        anchors.centerIn: parent
                        width: 17
                        height: 17
                        kind: "check"
                        ink: theme.accentForeground
                    }
                }
                Item { implicitWidth: 0 }
            }
        }
        Column {
            anchors.centerIn: parent
            width: parent.width - 18
            visible: !list.count && !root.reviewing
            spacing: 5
            Ink {
                width: parent.width
                text: backend.deviceError || qsTr("Looking for microphones…")
                font.pixelSize: 13
                color: theme.soft
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignHCenter
            }
            ActionButton {
                objectName: "refresh"
                anchors.horizontalCenter: parent.horizontalCenter
                visible: backend.deviceError.length > 0
                text: qsTr("Refresh")
                ink: theme.accent
                height: 44
                onClicked: backend.refresh()
            }
        }
    }

    ColumnLayout {
        id: storage
        objectName: "storageDetails"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: filter.top
        anchors.bottomMargin: 16
        visible: list.height - list.contentHeight > implicitHeight + 34 && list.count > 0
        spacing: 9
        readonly property bool saved: root.live || root.reviewing
        Ink {
            visible: !storage.saved
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            color: theme.soft
            wrapMode: Text.Wrap
            font.pixelSize: 13
            text: qsTr("Each microphone gets a separate WAV file. Noise reduction only affects the mix.")
        }
        RowLayout {
            visible: storage.saved
            Layout.fillWidth: true
            Ink {
                Layout.fillWidth: true
                color: theme.soft
                font.pixelSize: 13
                text: qsTr("Original audio")
            }
            Ink {
                font.pixelSize: 13
                text: storage.visible && translator.language ? backend.dataSize : ""
            }
        }
        RowLayout {
            visible: storage.saved && backend.freeSpace.length > 0
            Layout.fillWidth: true
            Ink {
                Layout.fillWidth: true
                color: theme.soft
                font.pixelSize: 13
                text: qsTr("Free space")
            }
            Ink {
                font.pixelSize: 13
                text: storage.visible && translator.language ? backend.freeSpace : ""
            }
        }
    }

    AbstractButton {
        id: filter
        objectName: "noise"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: root.dense ? 46 : 58
        focusPolicy: Qt.NoFocus
        Material.roundedScale: theme.radius
        enabled: !backend.busy && (!root.reviewing || backend.track === "mix")
        opacity: enabled ? 1 : .61
        hoverEnabled: true
        readonly property bool active: backend.denoise && (!root.reviewing || backend.track === "mix")
        Accessible.name: qsTr("Noise reduction")
        Accessible.role: Accessible.CheckBox
        Accessible.checked: active
        onClicked: backend.toggleNoise()
        background: Rectangle {
            color: filter.pressed || filter.hovered ? theme.surface : "transparent"
            radius: theme.radius
            Rectangle { width: parent.width; height: 1; color: theme.divider }
        }
        contentItem: RowLayout {
            spacing: root.dense ? 8 : 12
            Item { implicitWidth: 0 }
            Glyph {
                kind: "noise"
                ink: filter.active ? theme.accent : theme.soft
            }
            Ink {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: qsTr("Noise reduction")
                font.pixelSize: root.dense ? 13 : 14
                wrapMode: Text.WordWrap
                maximumLineCount: 2
            }
            Rectangle {
                Layout.preferredWidth: 38
                Layout.preferredHeight: 22
                color: filter.active ? theme.accent : theme.divider
                radius: Math.min(4, theme.radius)
                Rectangle {
                    width: 16
                    height: 16
                    anchors.verticalCenter: parent.verticalCenter
                    x: filter.active !== root.LayoutMirroring.enabled ? 19 : 3
                    color: filter.active ? theme.accentForeground : theme.foreground
                    radius: Math.min(3, theme.radius)
                }
            }
            Item { implicitWidth: 0 }
        }
    }
}
