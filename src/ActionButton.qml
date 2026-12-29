import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

AbstractButton {
    id: control
    property string symbol: ""
    property bool filled: false
    property bool framed: false
    property bool danger: false
    property bool active: false
    property int iconSize: 21
    property int pointSize: 14
    property string hint: text
    property bool compact: false
    readonly property color accent: danger ? theme.colors.red : theme.accent
    property color ink: filled ? (danger ? theme.redForeground : theme.accentForeground)
                                        : active ? accent : theme.foreground
    Accessible.name: hint
    implicitWidth: Math.max(46, row.implicitWidth + (text.length ? 26 : 0))
    implicitHeight: 48
    focusPolicy: Qt.NoFocus
    hoverEnabled: true
    opacity: enabled ? 1 : .43
    Material.roundedScale: theme.radius
    ToolTip.visible: hovered && !pressed && (!text.length || compact) && hint.length > 0
    ToolTip.text: hint
    ToolTip.delay: 600
    background: Rectangle {
        radius: theme.radius
        border.width: control.visualFocus ? 2 : control.framed || control.active ? 1 : 0
        border.color: control.visualFocus ? control.filled ? control.ink : theme.foreground
                      : control.active ? control.accent : theme.divider
        color: control.filled ? control.accent : control.active ? theme.tinted
               : control.pressed || control.hovered ? theme.surface : "transparent"
        opacity: control.pressed ? .72 : 1
    }
    contentItem: Item {
        RowLayout {
            id: row
            anchors.centerIn: parent
            spacing: 8
            width: Math.min(implicitWidth, parent.width - 8)
            Glyph {
                visible: control.symbol.length > 0
                Layout.preferredWidth: control.iconSize
                Layout.preferredHeight: control.iconSize
                kind: control.symbol
                ink: control.ink
            }
            Ink {
                visible: control.text.length > 0 && (!control.compact || !control.symbol.length)
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: control.text
                font.bold: control.filled || control.active
                font.pixelSize: control.pointSize
                minimumPixelSize: 11
                fontSizeMode: Text.HorizontalFit
                color: control.ink
                horizontalAlignment: Text.AlignHCenter
            }
        }
    }
}
