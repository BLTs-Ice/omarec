import QtQuick

Item {
    id: root
    property bool review: false
    property bool capturing: false
    property var samples: []
    property real play: 0
    property real scrub: -1
    readonly property real cursor: scrub < 0 ? play : scrub
    property color signal: theme.accent
    property color grid: theme.divider
    property color muted: theme.soft
    signal seekRequested(real value)

    // Time always runs left-to-right, even in a mirrored window.
    LayoutMirroring.enabled: false
    LayoutMirroring.childrenInherit: true
    onSamplesChanged: chart.requestPaint()
    onReviewChanged: chart.requestPaint()
    onCapturingChanged: chart.requestPaint()
    onSignalChanged: chart.requestPaint()
    onGridChanged: chart.requestPaint()
    onMutedChanged: chart.requestPaint()
    onCursorChanged: if (review) chart.requestPaint()

    Canvas {
        id: chart
        anchors.fill: parent
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            const c = getContext("2d")
            c.reset()
            const w = Math.floor(width)
            const h = Math.floor(height)
            if (w < 10 || h < 10) return
            const mid = Math.floor(h/2)
            const divisions = w > 500 ? 10 : 8
            c.fillStyle = root.grid
            for (let i = 0; i <= divisions * 5; ++i) {
                const x = Math.round((w-1) * i / (divisions*5))
                const length = i % 5 === 0 ? 7 : 3
                c.fillStyle = i % 5 === 0 ? root.muted : root.grid
                c.fillRect(x, 0, 1, length)
                c.fillRect(x, h-length, 1, length)
                if (i % 5 === 0) {
                    c.fillStyle = root.grid
                    for (let y = 14; y < h - 10; y += 7)
                        c.fillRect(x, y, 1, 1)
                }
            }
            c.fillStyle = root.grid
            c.fillRect(0, mid, w, 1)
            const length = root.samples.length
            const gap = root.review ? 3 : 4
            const columns = Math.floor(w/gap)
            let scale = 1
            if (root.review) {
                let peak = 0
                for (let j = 0; j < length; ++j) peak = Math.max(peak, root.samples[j])
                scale = 1 / Math.max(.003, peak)
            }
            for (let i = 0; i < columns; ++i) {
                let v = 0
                if (root.review) {
                    const from = Math.floor(i * length / columns)
                    const to = Math.ceil((i+1)*length/columns)
                    for (let j = from; j < to; ++j)
                        v = Math.max(v, root.samples[j])
                } else {
                    const j = length - columns + i
                    if (j >= 0) v = root.samples[j]
                }
                const x = i * gap + 1
                const a = Math.round(Math.pow(Math.min(1, v*scale), .65) * Math.max(0, mid-10))
                if (a > 0) {
                    c.fillStyle = root.review && i / columns < root.cursor ? root.muted : root.signal
                    c.fillRect(x, mid-a, gap-1, a*2+1)
                } else if (!length && i % 2 === 0) {
                    c.fillStyle = root.muted
                    c.fillRect(x, mid-1, 1, 3)
                }
            }
        }
    }

    Rectangle {
        visible: root.review || root.capturing
        x: Math.min(parent.width-2, Math.max(0, Math.round(parent.width * (root.review ? root.cursor : 1))))
        width: 2
        height: parent.height
        color: root.review ? theme.foreground : theme.colors.red
        Rectangle {
            width: 8
            height: 5
            x: Math.min(parent.parent.width-parent.x-width, Math.max(-parent.x, -3))
            color: parent.color
        }
    }
    MouseArea {
        objectName: "seekTarget"
        anchors.centerIn: parent
        width: parent.width
        height: Math.max(44, parent.height)
        enabled: root.review
        preventStealing: true
        cursorShape: Qt.PointingHandCursor
        onPressed: mouse => root.scrub = Math.min(1, Math.max(0, mouse.x/width))
        onPositionChanged: mouse => { if (pressed) root.scrub = Math.min(1, Math.max(0, mouse.x/width)) }
        onReleased: { root.seekRequested(root.scrub); root.scrub = -1 }
        onCanceled: root.scrub = -1
    }
}
