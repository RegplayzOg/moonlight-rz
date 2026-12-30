import QtQuick
import QtQuick.Controls

import Files

Row {
    id: volumeControl

    property int track: 90
    readonly property bool dragging: mouse.pressed

    spacing: 4

    IconButton {
        glyph: Files.player.muted || Files.player.volume === 0 ? "muted" : "volume"
        tip: Files.player.muted ? qsTr("Sound on (M)") : qsTr("Sound off (M)")
        focusPolicy: Qt.TabFocus
        onClicked: Files.player.muted = !Files.player.muted
    }

    Item {
        width: volumeControl.track
        height: 38

        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            height: 4
            radius: 2
            color: "#55ffffff"

            Rectangle {
                height: parent.height
                radius: 2
                width: parent.width * (Files.player.muted ? 0 : Files.player.volume)
                color: window.cLight
            }
        }

        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            x: (parent.width - width) * (Files.player.muted ? 0 : Files.player.volume)
            width: 12
            height: 12
            radius: 6
            color: window.cLight
        }

        MouseArea {
            id: mouse
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            function put(x) {
                Files.player.volume = Math.max(0, Math.min(1, x / width))
            }
            onPressed: function(event) { put(event.x) }
            onPositionChanged: function(event) { if (pressed) put(event.x) }
            onWheel: function(event) { Files.player.volume += event.angleDelta.y > 0 ? 0.05 : -0.05 }
        }
    }
}
