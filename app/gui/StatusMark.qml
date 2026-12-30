import QtQuick 2.9

Item {
    id: mark

    property string status: "ready"
    readonly property bool searching: status === "searching"
    readonly property real ringWidth: Math.max(1.75, width * 0.07)

    implicitWidth: 10
    implicitHeight: implicitWidth

    Rectangle {
        anchors.fill: parent
        radius: width / 2
        antialiasing: true
        color: mark.status === "ready" ? window.cLight : "transparent"
        border.width: mark.status === "ready" ? 0 : mark.ringWidth
        border.color: mark.status === "found" ? window.cLight : window.cRing
    }

    Canvas {
        anchors.fill: parent
        antialiasing: true
        visible: mark.searching
        onWidthChanged: requestPaint()

        onPaint: {
            var ctx = getContext("2d")
            ctx.reset()
            ctx.strokeStyle = window.cLight
            ctx.lineWidth = mark.ringWidth
            ctx.lineCap = "round"
            ctx.beginPath()
            ctx.arc(width / 2, height / 2, (width - mark.ringWidth) / 2, -Math.PI / 2, Math.PI / 18)
            ctx.stroke()
        }

        RotationAnimation on rotation {
            running: mark.searching && mark.visible
            from: 0
            to: 360
            duration: 1000
            loops: Animation.Infinite
        }
    }
}
