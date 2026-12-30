import QtQuick

// Small, theme-coloured line icons. No icon font or raster assets to load.
Canvas {
    id: icon
    property string kind: ""
    property color ink: theme.foreground
    property color highlight: ink
    implicitWidth: 22
    implicitHeight: 22
    onInkChanged: requestPaint()
    onHighlightChanged: requestPaint()
    onKindChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()

    onPaint: {
        const c = getContext("2d")
        c.reset()
        c.scale(width / 24, height / 24)
        c.strokeStyle = ink
        c.fillStyle = ink
        c.lineWidth = 1.8
        c.lineCap = "round"
        c.lineJoin = "round"
        function line(points) {
            c.beginPath()
            c.moveTo(points[0], points[1])
            for (let i = 2; i < points.length; i += 2)
                c.lineTo(points[i], points[i + 1])
            c.stroke()
        }
        function dot(x, y, r, filled) {
            c.beginPath()
            c.arc(x, y, r, 0, Math.PI * 2)
            if (filled) c.fill()
            else c.stroke()
        }
        switch (kind) {
        case "logo":
            for (let i = 0; i < 5; ++i) {
                const h = [7, 15, 22, 12, 6][i]
                c.fillRect(1 + i * 4.8, (24 - h) / 2, 3, h)
            }
            break
        case "record":
            dot(12,12,8,true)
            break
        case "stop":
            c.fillRect(5,5,14,14)
            break
        case "pause":
            c.fillRect(5,4,5,16)
            c.fillRect(14,4,5,16)
            break
        case "play":
            c.beginPath()
            c.moveTo(6,3)
            c.lineTo(21,12)
            c.lineTo(6,21)
            c.closePath()
            c.fill()
            break
        case "check":
            c.lineWidth = 2.5
            line([4,12,9.5,17.5,20,6.5])
            break
        case "folder":
            line([2,6,2,4.5,9,4.5,11.5,7,22,7,22,19.5,2,19.5,2,6])
            line([2,10,22,10])
            break
        case "help":
            dot(12,12,9.5,false)
            c.beginPath()
            c.moveTo(9,9)
            c.bezierCurveTo(9,5,16,5.5,15.2,9.5)
            c.bezierCurveTo(14.8,11.4,12,11.2,12,13.5)
            c.stroke()
            dot(12,17,1.1,true)
            break
        case "close":
            line([5,5,19,19])
            line([5,19,19,5])
            break
        case "download":
            line([12,2,12,15])
            line([6,9,12,15,18,9])
            line([3,15,3,21,21,21,21,15])
            break
        case "plus":
            line([4,12,20,12])
            line([12,4,12,20])
            break
        case "next":
            line([9,5,16,12,9,19])
            break
        case "back":
            line([15,5,8,12,15,19])
            break
        case "mix":
            line([3,6,8,6])
            line([13,6,21,6])
            dot(10.5,6,2.3,false)
            line([3,12,13,12])
            line([18,12,21,12])
            dot(15.5,12,2.3,false)
            line([3,18,5,18])
            line([10,18,21,18])
            dot(7.5,18,2.3,false)
            break
        case "noise":
            line([2,10,2,14])
            line([6,7,6,17])
            line([10,4,10,20])
            line([14,10,14,14])
            line([18,14,18,16])
            c.beginPath()
            c.moveTo(19,1)
            c.lineTo(20.3,4.7)
            c.lineTo(24,6)
            c.lineTo(20.3,7.3)
            c.lineTo(19,11)
            c.lineTo(17.7,7.3)
            c.lineTo(14,6)
            c.lineTo(17.7,4.7)
            c.fill()
            break
        case "bottom":
        case "bottom-right":
        case "rear":
        case "front":
            c.lineWidth = 1.5
            c.strokeRect(5,1.5,14,21)
            c.fillStyle = highlight
            if (kind === "rear") dot(9,5.5,2,true)
            else if (kind === "front") c.fillRect(9,4,6,2.5)
            else c.fillRect(kind === "bottom-right" ? 12.5 : 7,17.5,4.5,2.5)
            break
        case "mic":
            c.beginPath()
            c.moveTo(8.5,11)
            c.lineTo(8.5,6)
            c.arc(12,6,3.5,Math.PI,Math.PI*2)
            c.lineTo(15.5,11)
            c.arc(12,11,3.5,0,Math.PI)
            c.stroke()
            c.beginPath()
            c.arc(12,11,7,0,Math.PI)
            c.stroke()
            line([12,18,12,22])
            line([9,22,15,22])
            break
        }
    }
}
