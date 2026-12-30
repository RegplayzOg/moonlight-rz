import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import Files

Rectangle {
    id: musicBar

    readonly property var player: Files.player
    readonly property bool wanted: player.active && !player.video && window.visible
                                   && !(stackView.currentItem && (stackView.currentItem.showsMusic === true || stackView.currentItem.plain === true))

    signal opened()

    implicitHeight: 68
    color: window.cCard

    Rectangle {
        width: parent.width
        height: 2
        color: window.cTrack

        Rectangle {
            height: 2
            width: musicBar.player.duration > 0 ? parent.width * musicBar.player.position / musicBar.player.duration : 0
            color: window.cLight
        }
    }

    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: musicBar.opened()
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 20
        anchors.rightMargin: 14
        spacing: 4

        CoverArt {
            Layout.preferredWidth: 44
            Layout.preferredHeight: 44
            radius: 10
        }

        Column {
            Layout.fillWidth: true
            Layout.leftMargin: 10
            spacing: 2

            Label {
                width: parent.width
                text: musicBar.player.title
                font.pixelSize: 14
                font.weight: Font.DemiBold
                color: window.cText
                elide: Text.ElideRight
            }

            Label {
                width: parent.width
                text: musicBar.player.problem !== "" ? Files.problemTitle(musicBar.player.problem)
                    : musicBar.player.artist !== "" ? musicBar.player.artist
                    : Files.clock(musicBar.player.position, false) + " / " + Files.clock(musicBar.player.duration, false)
                font.pixelSize: 12
                color: window.cMuted
                elide: Text.ElideRight
            }
        }

        IconButton {
            visible: musicBar.width > 520
            glyph: "previous"
            tip: qsTr("Previous song")
            onClicked: musicBar.player.previous()
        }

        IconButton {
            side: 42
            glyphSide: 25
            glyph: musicBar.player.playing ? "pause" : "play"
            tip: musicBar.player.playing ? qsTr("Pause") : qsTr("Play")
            onClicked: musicBar.player.toggle()
        }

        IconButton {
            enabled: musicBar.player.hasNext
            glyph: "next"
            tip: qsTr("Next song")
            onClicked: musicBar.player.next()
        }

        VolumeControl {
            Layout.leftMargin: 8
            visible: musicBar.width > 760
        }

        IconButton {
            glyph: "close"
            tip: qsTr("Stop the music")
            onClicked: musicBar.player.close()
        }
    }
}
