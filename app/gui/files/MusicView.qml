import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import Files

FocusScope {
    id: musicView

    property string uuid
    property var queue: []
    property int start: -1
    property var page
    property bool ownBar: true
    property bool showsMusic: true
    readonly property var player: Files.player
    readonly property bool broken: player.problem !== ""
    readonly property bool roomy: width >= 860 && player.queue.length > 1
    readonly property string pcName: page ? page.pcName : ""

    objectName: qsTr("Music")

    Component.onCompleted: {
        if (start >= 0) {
            player.open(uuid, queue, start, false)
        }
    }

    function close() {
        stackView.pop()
    }

    Connections {
        target: musicView.player
        function onItemChanged() {
            if (!musicView.player.active) {
                musicView.close()
            }
            else if (musicView.page) {
                musicView.page.recent(musicView.player.item)
            }
        }
    }

    Keys.onPressed: function(event) {
        event.accepted = true
        switch (event.key) {
        case Qt.Key_Escape:
        case Qt.Key_Back:
        case Qt.Key_Backspace:
            close()
            break
        case Qt.Key_Space:
        case Qt.Key_MediaPlay:
        case Qt.Key_MediaPause:
        case Qt.Key_MediaTogglePlayPause:
            player.toggle()
            break
        case Qt.Key_Left:
            player.step(-5000)
            break
        case Qt.Key_Right:
            player.step(5000)
            break
        case Qt.Key_Up:
            player.volume = Math.min(1, player.volume + 0.05)
            break
        case Qt.Key_Down:
            player.volume = Math.max(0, player.volume - 0.05)
            break
        case Qt.Key_M:
            player.muted = !player.muted
            break
        case Qt.Key_N:
        case Qt.Key_MediaNext:
            player.next()
            break
        case Qt.Key_P:
        case Qt.Key_MediaPrevious:
            player.previous()
            break
        default:
            event.accepted = false
        }
    }

    RowLayout {
        id: bar
        height: 60
        anchors.left: parent.left
        anchors.leftMargin: 12
        anchors.right: parent.right
        anchors.rightMargin: 14
        spacing: 4

        IconButton {
            glyph: "back"
            tip: qsTr("Back, the music goes on")
            onClicked: musicView.close()
        }

        Label {
            Layout.leftMargin: 4
            Layout.fillWidth: true
            text: qsTr("Now playing")
            font.pixelSize: 17
            font.weight: Font.DemiBold
            color: window.cText
        }

        IconButton {
            glyph: "stop"
            tip: qsTr("Stop the music")
            onClicked: musicView.player.close()
        }
    }

    Item {
        id: main
        anchors.top: bar.bottom
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        width: musicView.roomy ? parent.width - 380 : parent.width

        Column {
            id: column
            anchors.centerIn: parent
            anchors.verticalCenterOffset: -12
            width: Math.min(460, parent.width - 48)
            spacing: 8
            visible: !musicView.broken

            CoverArt {
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.max(96, Math.min(300, main.height - 290, column.width))
                height: width
            }

            Label {
                width: parent.width
                topPadding: 14
                text: musicView.player.title
                font.pixelSize: 22
                font.weight: Font.DemiBold
                color: window.cText
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
            }

            Label {
                width: parent.width
                text: [musicView.player.artist, musicView.player.album].filter(function(part) { return part !== "" }).join("  ·  ")
                font.pixelSize: 14
                color: window.cMuted
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
            }

            SeekBar {
                id: seek
                width: parent.width
                implicitHeight: 34
                position: musicView.player.position
                duration: musicView.player.duration
                onChosen: function(position) { musicView.player.seek(position) }
            }

            Item {
                width: parent.width
                height: 16

                Label {
                    text: Files.clock(seek.shown, seek.hours)
                    font: Files.numbers(window.font, 12)
                    color: window.cMuted
                }

                Label {
                    anchors.right: parent.right
                    text: Files.clock(musicView.player.duration, seek.hours)
                    font: Files.numbers(window.font, 12)
                    color: window.cMuted
                }
            }

            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 10

                IconButton {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: musicView.player.queue.length > 1
                    glyph: "shuffle"
                    on: musicView.player.shuffle
                    tip: musicView.player.shuffle ? qsTr("Play in order") : qsTr("Play in random order")
                    onClicked: musicView.player.shuffle = !musicView.player.shuffle
                }

                IconButton {
                    anchors.verticalCenter: parent.verticalCenter
                    side: 44
                    glyphSide: 24
                    glyph: "previous"
                    tip: qsTr("Previous song (P)")
                    onClicked: musicView.player.previous()
                }

                IconButton {
                    side: 60
                    glyphSide: 30
                    glyph: musicView.player.playing ? "pause" : "play"
                    tip: musicView.player.playing ? qsTr("Pause (Space)") : qsTr("Play (Space)")
                    tint: window.cBase
                    onClicked: musicView.player.toggle()
                    background: Rectangle {
                        radius: 30
                        color: parent.hovered ? "#ffffff" : window.cLight

                        Rectangle {
                            anchors.fill: parent
                            anchors.margins: -4
                            radius: 34
                            color: "transparent"
                            border.width: parent.parent.visualFocus ? 2 : 0
                            border.color: window.cLight
                        }
                    }
                }

                IconButton {
                    anchors.verticalCenter: parent.verticalCenter
                    side: 44
                    glyphSide: 24
                    enabled: musicView.player.hasNext
                    glyph: "next"
                    tip: qsTr("Next song (N)")
                    onClicked: musicView.player.next()
                }

                IconButton {
                    anchors.verticalCenter: parent.verticalCenter
                    glyph: musicView.player.repeat === 2 ? "repeatone" : "repeat"
                    on: musicView.player.repeat > 0
                    tip: musicView.player.repeat === 0 ? qsTr("Repeat all") : musicView.player.repeat === 1 ? qsTr("Repeat this song") : qsTr("Repeat off")
                    onClicked: musicView.player.repeat = musicView.player.repeat + 1
                }
            }

            VolumeControl {
                anchors.horizontalCenter: parent.horizontalCenter
                track: 130
            }
        }

        Notice {
            anchors.centerIn: parent
            visible: musicView.broken
            glyph: "music"
            heading: Files.problemTitle(musicView.player.problem)
            body: Files.problemText(musicView.player.problem, musicView.pcName)
            action: Files.canRetry(musicView.player.problem) ? qsTr("Try again") : musicView.page ? qsTr("Open with another program") : ""
            other: musicView.player.hasNext ? qsTr("Next song") : ""
            onVisibleChanged: if (visible) focusAction()
            onActed: {
                if (Files.canRetry(musicView.player.problem)) {
                    musicView.player.retry()
                }
                else {
                    var item = musicView.player.item
                    var page = musicView.page
                    musicView.player.close()
                    page.openOutside(item)
                }
            }
            onOtherActed: musicView.player.next()
        }
    }

    Rectangle {
        visible: musicView.roomy
        anchors.top: bar.bottom
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 20
        anchors.right: parent.right
        anchors.rightMargin: 20
        width: 360
        radius: 18
        color: window.cCard

        Label {
            id: queueHeading
            x: 18
            y: 16
            text: qsTr("In this folder")
            font.pixelSize: 14
            font.weight: Font.DemiBold
            color: window.cMuted
        }

        ListView {
            id: songs
            anchors.fill: parent
            anchors.margins: 8
            anchors.topMargin: 46
            clip: true
            model: musicView.player.queue
            currentIndex: musicView.player.queueIndex
            onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}

            delegate: AbstractButton {
                id: song

                required property var modelData
                required property int index
                readonly property bool now: index === musicView.player.queueIndex

                width: songs.width
                height: 42
                focusPolicy: Qt.NoFocus
                Accessible.name: modelData.name
                onClicked: musicView.player.playAt(index)

                background: Rectangle {
                    radius: 10
                    color: song.now ? "#303030" : song.hovered ? window.cHover : "transparent"
                }

                contentItem: Item {
                    IconLabelMark {
                        x: 10
                        width: 15
                        height: 15
                        visible: song.now
                        glyph: musicView.player.playing ? "volume" : "pause"
                    }

                    Label {
                        x: 34
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 48
                        text: song.modelData.name
                        font.pixelSize: 14
                        font.weight: song.now ? Font.DemiBold : Font.Normal
                        color: song.now || song.hovered ? window.cText : window.cMuted
                        elide: Text.ElideMiddle
                    }
                }
            }
        }
    }
}
