import QtQuick
import QtQuick.Controls

import Files

Item {
    id: seekBar

    property real position: 0
    property real duration: 0
    property bool hours: duration >= 3600000
    readonly property bool dragging: mouse.pressed
    readonly property real shown: dragging ? at(mouse.mouseX) : position

    signal chosen(real position)

    implicitHeight: 26

    function at(x) {
        return Math.max(0, Math.min(1, x / width)) * duration
    }

    Rectangle {
        id: groove
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width
        height: mouse.containsMouse || seekBar.dragging ? 6 : 4
        radius: height / 2
        color: "#55ffffff"
        Behavior on height { NumberAnimation { duration: 90 } }

        Rectangle {
            height: parent.height
            radius: parent.radius
            width: seekBar.duration > 0 ? parent.width * seekBar.shown / seekBar.duration : 0
            color: window.cLight
        }
    }

    Rectangle {
        width: 14
        height: 14
        radius: 7
        color: window.cLight
        anchors.verticalCenter: parent.verticalCenter
        x: (seekBar.duration > 0 ? parent.width * seekBar.shown / seekBar.duration : 0) - 7
        visible: seekBar.duration > 0
        scale: mouse.containsMouse || seekBar.dragging ? 1.15 : 0.9
    }

    Rectangle {
        visible: (mouse.containsMouse || seekBar.dragging) && seekBar.duration > 0
        x: Math.max(0, Math.min(parent.width - width, mouse.mouseX - width / 2))
        y: -30
        width: bubble.implicitWidth + 16
        height: 26
        radius: 8
        color: window.cRaised

        Label {
            id: bubble
            anchors.centerIn: parent
            text: Files.clock(seekBar.at(mouse.mouseX), seekBar.hours)
            font.pixelSize: 12
            color: window.cText
        }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        enabled: seekBar.duration > 0
        onReleased: function(event) { seekBar.chosen(seekBar.at(event.x)) }
    }
}
