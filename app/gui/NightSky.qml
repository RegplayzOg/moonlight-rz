import QtQuick 2.9

Rectangle {
    gradient: Gradient {
        GradientStop { position: 0.0; color: "#0a1024" }
        GradientStop { position: 1.0; color: "#060a18" }
    }

    Canvas {
        anchors.fill: parent
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()

        onPaint: {
            var ctx = getContext("2d")
            ctx.reset()
            var cx = width * 0.86
            var cy = height * 0.98
            var reach = Math.max(width, height)
            for (var ring = 1; ring <= 5; ring++) {
                var radius = reach * (0.10 + ring * 0.15)
                ctx.strokeStyle = Qt.rgba(0.61, 0.75, 1, 0.13 - ring * 0.016)
                ctx.lineWidth = 1
                ctx.beginPath()
                ctx.arc(cx, cy, radius, 0, Math.PI * 2)
                ctx.stroke()
                if (ring % 2 === 0) {
                    ctx.beginPath()
                    for (var i = 0; i < 90; i++) {
                        var a = Math.PI * 2 * i / 90
                        var tick = i % 6 === 0 ? 10 : 4
                        ctx.moveTo(cx + Math.cos(a) * radius, cy + Math.sin(a) * radius)
                        ctx.lineTo(cx + Math.cos(a) * (radius + tick), cy + Math.sin(a) * (radius + tick))
                    }
                    ctx.stroke()
                }
            }
            var seed = 11
            function next() {
                seed = (seed * 16807) % 2147483647
                return seed / 2147483647
            }
            for (var s = 0; s < 80; s++) {
                var x = next() * width
                var y = next() * height
                var size = 0.6 + next() * 0.9
                var glow = 0.15 + next() * 0.35
                ctx.fillStyle = s % 9 === 0 ? Qt.rgba(0.96, 0.89, 0.74, glow) : Qt.rgba(0.61, 0.75, 1, glow)
                ctx.beginPath()
                ctx.arc(x, y, size, 0, Math.PI * 2)
                ctx.fill()
            }
        }
    }
}
