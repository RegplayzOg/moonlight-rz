import QtQuick 2.9

Canvas {
    id: moon

    property real phase: 1
    property bool searching: false
    property real shown: phase

    antialiasing: true
    onShownChanged: requestPaint()
    onWidthChanged: requestPaint()

    Behavior on shown {
        enabled: !moon.searching
        NumberAnimation { duration: 450; easing.type: Easing.OutCubic }
    }

    SequentialAnimation {
        running: moon.searching && moon.visible
        loops: Animation.Infinite
        onStopped: moon.shown = Qt.binding(function() { return moon.phase })
        NumberAnimation { target: moon; property: "shown"; from: 0.08; to: 0.92; duration: 1500 }
        NumberAnimation { target: moon; property: "shown"; from: 0.92; to: 0.08; duration: 1500 }
    }

    onPaint: {
        var ctx = getContext("2d")
        ctx.reset()
        var cx = width / 2
        var cy = height / 2
        var r = Math.min(width, height) / 2 * 0.9

        ctx.fillStyle = "#1e2950"
        ctx.beginPath()
        ctx.arc(cx, cy, r, 0, Math.PI * 2)
        ctx.fill()

        if (shown > 0.01) {
            var bulge = 1 - 2 * Math.min(1, shown)
            ctx.save()
            ctx.beginPath()
            var steps = 48
            var i, a
            for (i = 0; i <= steps; i++) {
                a = -Math.PI / 2 + Math.PI * i / steps
                ctx.lineTo(cx + Math.cos(a) * r, cy + Math.sin(a) * r)
            }
            for (i = steps; i >= 0; i--) {
                a = -Math.PI / 2 + Math.PI * i / steps
                ctx.lineTo(cx + Math.cos(a) * r * bulge, cy + Math.sin(a) * r)
            }
            ctx.closePath()
            ctx.fillStyle = "#f4e4bc"
            ctx.fill()
            ctx.clip()
            ctx.fillStyle = "#dcc792"
            var craters = [[-0.32, -0.30, 0.20], [0.30, 0.06, 0.26], [-0.16, 0.42, 0.15], [0.18, -0.52, 0.11], [-0.58, 0.12, 0.10]]
            for (i = 0; i < craters.length; i++) {
                ctx.beginPath()
                ctx.arc(cx + craters[i][0] * r, cy + craters[i][1] * r, craters[i][2] * r, 0, Math.PI * 2)
                ctx.fill()
            }
            ctx.restore()
        }

        ctx.strokeStyle = shown > 0.98 ? "#dcc792" : "#4a5a91"
        ctx.lineWidth = Math.max(1, r * 0.04)
        ctx.beginPath()
        ctx.arc(cx, cy, r, 0, Math.PI * 2)
        ctx.stroke()
    }
}
