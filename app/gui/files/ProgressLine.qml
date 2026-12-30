import QtQuick

Rectangle {
    id: progressLine

    property real value: 0
    property bool unknown: false
    property color fill: window.cLight

    implicitHeight: 4
    radius: height / 2
    color: window.cTrack
    clip: true

    Rectangle {
        height: parent.height
        radius: parent.radius
        color: progressLine.fill
        visible: !progressLine.unknown
        width: parent.width * Math.max(0, Math.min(1, progressLine.value))
        Behavior on width { NumberAnimation { duration: 180 } }
    }

    Rectangle {
        id: runner
        height: parent.height
        width: parent.width * 0.3
        radius: parent.radius
        color: progressLine.fill
        visible: progressLine.unknown

        NumberAnimation on x {
            running: progressLine.unknown && progressLine.visible
            from: -runner.width
            to: progressLine.width
            duration: 1100
            loops: Animation.Infinite
        }
    }
}
