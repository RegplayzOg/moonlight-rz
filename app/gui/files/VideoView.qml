import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window

import Files

FocusScope {
    id: videoView

    property string uuid
    property var queue: []
    property int start: 0
    property var page
    property bool ownBar: true
    property bool plain: true
    readonly property var player: Files.player
    readonly property bool broken: player.problem !== ""
    readonly property bool menuOpen: speedMenu.visible || soundMenu.visible || subtitleMenu.visible || otherMenu.visible
    property bool awake: true
    readonly property bool controlsShown: awake || !player.playing || menuOpen || seek.dragging || volume.dragging || broken
    property bool wasFull: false
    property int before: Window.Windowed
    readonly property var speeds: [0.5, 0.75, 1, 1.25, 1.5, 1.75, 2]
    property bool leaving: false
    property bool begun: false

    objectName: player.title

    Component.onCompleted: begin()

    Component.onDestruction: {
        if (surface.item) {
            player.dropPicture(surface.item.sink)
        }
        if (player.video) {
            player.close()
        }
    }

    function begin() {
        if (begun || surface.status !== Loader.Ready) {
            return
        }
        begun = true
        player.setPicture(surface.item.sink)
        player.open(uuid, queue, start, true)
    }

    function close() {
        if (leaving) {
            return
        }
        leaving = true
        if (full()) {
            toggleFull()
        }
        player.close()
        stackView.pop()
    }

    function full() {
        return window.visibility === Window.FullScreen
    }

    function toggleFull() {
        if (full()) {
            window.visibility = before === Window.Maximized ? Window.Maximized : Window.Windowed
        }
        else {
            before = window.visibility
            window.visibility = Window.FullScreen
        }
        stir()
    }

    function stir() {
        awake = true
        rest.restart()
    }

    function flash(glyph, text) {
        mark.glyph = glyph
        mark.text = text
        mark.show()
    }

    function jump(seconds) {
        player.step(seconds * 1000)
        goOn.opacity = 0
        flash(seconds < 0 ? "previous" : "next", (seconds < 0 ? "-" : "+") + qsTr("%1 s").arg(Math.abs(seconds)))
        stir()
    }

    function louder(by) {
        player.volume = Math.max(0, Math.min(1, player.volume + by))
        flash(player.volume === 0 ? "muted" : "volume", Math.round(player.volume * 100) + "%")
    }

    function toggle() {
        player.toggle()
        flash(player.playing ? "play" : "pause", "")
        stir()
    }

    Keys.onPressed: function(event) {
        event.accepted = true
        if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier)) {
            event.accepted = event.key === Qt.Key_Left
            if (event.accepted) {
                close()
            }
            return
        }
        switch (event.key) {
        case Qt.Key_Escape:
        case Qt.Key_Back:
            if (full()) {
                toggleFull()
            }
            else {
                close()
            }
            break
        case Qt.Key_Backspace:
            close()
            break
        case Qt.Key_Space:
        case Qt.Key_K:
        case Qt.Key_Return:
        case Qt.Key_Enter:
        case Qt.Key_MediaPlay:
        case Qt.Key_MediaPause:
        case Qt.Key_MediaTogglePlayPause:
            toggle()
            break
        case Qt.Key_Left:
            jump(event.modifiers & Qt.ShiftModifier ? -60 : -5)
            break
        case Qt.Key_Right:
            jump(event.modifiers & Qt.ShiftModifier ? 60 : 5)
            break
        case Qt.Key_J:
            jump(-10)
            break
        case Qt.Key_L:
            jump(10)
            break
        case Qt.Key_Up:
            louder(0.05)
            break
        case Qt.Key_Down:
            louder(-0.05)
            break
        case Qt.Key_M:
            player.muted = !player.muted
            flash(player.muted ? "muted" : "volume", "")
            break
        case Qt.Key_F:
        case Qt.Key_F11:
            toggleFull()
            break
        case Qt.Key_N:
        case Qt.Key_MediaNext:
            player.next()
            break
        case Qt.Key_P:
        case Qt.Key_MediaPrevious:
            player.previous()
            break
        case Qt.Key_C:
            player.subtitleTrack = player.subtitleTrack >= player.subtitleTracks.length - 1 ? -1 : player.subtitleTrack + 1
            flash("captions", player.subtitleTrack < 0 ? qsTr("No subtitles") : player.subtitleTracks[player.subtitleTrack])
            break
        case Qt.Key_Home:
            player.seek(0)
            goOn.opacity = 0
            break
        case Qt.Key_Menu:
            otherMenu.popup(moreButton, moreButton.width - otherMenu.width, -otherMenu.implicitHeight - 6)
            break
        default:
            event.accepted = false
        }
    }

    Timer {
        id: rest
        interval: 2600
        running: true
        onTriggered: videoView.awake = false
    }

    Connections {
        target: Files
        function onStreamStarting() { videoView.close() }
    }

    Connections {
        target: videoView.player
        function onContinued(position) {
            goOn.text = qsTr("Continued at %1").arg(Files.clock(position, position >= 3600000))
            goOn.show()
        }
    }

    Rectangle {
        anchors.fill: parent
        color: "black"
    }

    Loader {
        id: surface
        anchors.fill: parent
        source: "VideoSurface.qml"
        visible: !videoView.broken
        onStatusChanged: {
            if (status === Loader.Error) {
                videoView.page.openOutside(videoView.queue[videoView.start])
                stackView.pop()
            }
        }
        onLoaded: Qt.callLater(videoView.begin)
    }

    Label {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: videoView.controlsShown ? 128 : 44
        width: Math.min(parent.width - 60, implicitWidth)
        visible: text !== "" && !videoView.broken
        text: videoView.player.subtitle
        textFormat: Text.StyledText
        font.pixelSize: Math.max(18, Math.round(videoView.height / 24))
        color: "white"
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        leftPadding: 12
        rightPadding: 12
        topPadding: 4
        bottomPadding: 6
        background: Rectangle {
            radius: 8
            color: "#a6000000"
        }
        Behavior on anchors.bottomMargin { NumberAnimation { duration: 160 } }
    }

    MouseArea {
        id: screen
        property real lastX: -1
        property real lastY: -1
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.BackButton
        cursorShape: videoView.controlsShown ? Qt.ArrowCursor : Qt.BlankCursor
        onPositionChanged: function(mouse) {
            if (Math.abs(mouse.x - lastX) + Math.abs(mouse.y - lastY) > 2) {
                lastX = mouse.x
                lastY = mouse.y
                videoView.stir()
            }
        }
        onClicked: function(mouse) {
            videoView.forceActiveFocus()
            if (mouse.button === Qt.BackButton) {
                videoView.close()
            }
            else if (mouse.button === Qt.RightButton) {
                otherMenu.popup()
            }
            else {
                single.restart()
            }
        }
        onDoubleClicked: function(mouse) {
            if (mouse.button === Qt.LeftButton) {
                single.stop()
                videoView.toggleFull()
            }
        }
        onWheel: function(wheel) { videoView.louder(wheel.angleDelta.y > 0 ? 0.05 : -0.05) }

        Timer {
            id: single
            interval: 230
            onTriggered: videoView.toggle()
        }
    }

    Column {
        id: slow

        property int ticks: 0

        anchors.centerIn: parent
        spacing: 14
        visible: ticks > 0 && !videoView.broken

        BusyIndicator {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 64
            height: 64
            running: slow.visible
        }

        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            opacity: slow.ticks > 10 ? 1 : 0
            text: qsTr("Waiting for %1").arg(videoView.page ? videoView.page.pcName : "")
            font.pixelSize: 15
            color: window.cText
        }

        Timer {
            interval: 400
            repeat: true
            running: videoView.player.waiting
            onRunningChanged: slow.ticks = 0
            onTriggered: slow.ticks++
        }
    }

    Rectangle {
        id: mark

        property string glyph: "play"
        property string text: ""

        function show() {
            fade.stop()
            opacity = 1
            fade.start()
        }

        anchors.centerIn: parent
        width: Math.max(84, markLabel.implicitWidth + 40)
        height: 84
        radius: 26
        color: "#a6000000"
        opacity: 0
        visible: opacity > 0 && !videoView.broken

        Column {
            anchors.centerIn: parent
            spacing: 4

            IconLabelMark {
                anchors.verticalCenter: undefined
                anchors.horizontalCenter: parent.horizontalCenter
                width: 30
                height: 30
                sourceSize.width: 30
                sourceSize.height: 30
                glyph: mark.glyph
            }

            Label {
                id: markLabel
                anchors.horizontalCenter: parent.horizontalCenter
                visible: text !== ""
                text: mark.text
                font.pixelSize: 13
                font.weight: Font.DemiBold
                color: window.cText
            }
        }

        SequentialAnimation {
            id: fade
            PauseAnimation { duration: 450 }
            NumberAnimation { target: mark; property: "opacity"; to: 0; duration: 260 }
        }
    }

    Notice {
        anchors.centerIn: parent
        visible: videoView.broken
        glyph: "videos"
        heading: Files.problemTitle(videoView.player.problem)
        body: Files.problemText(videoView.player.problem, videoView.page ? videoView.page.pcName : "")
        action: Files.canRetry(videoView.player.problem) ? qsTr("Try again") : qsTr("Open with another program")
        other: Files.canRetry(videoView.player.problem) ? "" : qsTr("More ways")
        onVisibleChanged: if (visible) focusAction()
        onActed: Files.canRetry(videoView.player.problem) ? videoView.player.retry() : videoView.hand("openOutside")
        onOtherActed: otherMenu.popup()
    }

    function hand(what) {
        var item = player.item
        close()
        if (what === "openOutside") {
            page.openOutside(item)
        }
        else if (what === "download") {
            page.download(item)
        }
        else {
            page.openThere(item)
        }
    }

    Rectangle {
        id: topShade
        width: parent.width
        height: 84
        opacity: videoView.controlsShown ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 180 } }
        gradient: Gradient {
            GradientStop { position: 0; color: "#cc000000" }
            GradientStop { position: 1; color: "#00000000" }
        }

        RowLayout {
            anchors.top: parent.top
            anchors.topMargin: 11
            anchors.left: parent.left
            anchors.leftMargin: 12
            anchors.right: parent.right
            anchors.rightMargin: 14
            spacing: 8

            IconButton {
                glyph: "back"
                tip: qsTr("Back (Esc)")
                onClicked: videoView.close()
            }

            Label {
                Layout.fillWidth: true
                text: videoView.player.title
                font.pixelSize: 17
                font.weight: Font.DemiBold
                color: window.cText
                elide: Text.ElideMiddle
            }
        }
    }

    Rectangle {
        id: bottomShade
        anchors.bottom: parent.bottom
        width: parent.width
        height: 132
        opacity: videoView.controlsShown && !videoView.broken ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 180 } }
        gradient: Gradient {
            GradientStop { position: 0; color: "#00000000" }
            GradientStop { position: 0.45; color: "#99000000" }
            GradientStop { position: 1; color: "#e0000000" }
        }

        HoverHandler {
            onHoveredChanged: hovered ? rest.stop() : rest.restart()
        }

        MouseArea {
            anchors.fill: controls
        }

        SeekBar {
            id: seek
            anchors.left: parent.left
            anchors.leftMargin: 24
            anchors.right: parent.right
            anchors.rightMargin: 24
            anchors.bottom: controls.top
            position: videoView.player.position
            duration: videoView.player.duration
            onChosen: function(position) {
                videoView.player.seek(position)
                goOn.opacity = 0
            }
        }

        RowLayout {
            id: controls
            anchors.left: parent.left
            anchors.leftMargin: 14
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 12
            spacing: 4

            IconButton {
                visible: videoView.width > 640 && videoView.player.queue.length > 1
                enabled: videoView.player.hasPrevious
                glyph: "previous"
                tip: qsTr("Previous video (P)")
                onClicked: videoView.player.previous()
            }

            IconButton {
                id: playButton
                side: 44
                glyphSide: 26
                glyph: videoView.player.playing ? "pause" : "play"
                tip: videoView.player.playing ? qsTr("Pause (Space)") : qsTr("Play (Space)")
                onClicked: videoView.player.toggle()
            }

            IconButton {
                visible: videoView.width > 640 && videoView.player.queue.length > 1
                enabled: videoView.player.hasNext
                glyph: "next"
                tip: qsTr("Next video (N)")
                onClicked: videoView.player.next()
            }

            IconButton {
                visible: videoView.width > 560
                glyph: "backten"
                tip: qsTr("10 seconds back (J)")
                onClicked: videoView.jump(-10)
            }

            IconButton {
                visible: videoView.width > 560
                glyph: "onten"
                tip: qsTr("10 seconds on (L)")
                onClicked: videoView.jump(10)
            }

            VolumeControl {
                id: volume
                track: videoView.width > 760 ? 90 : 56
            }

            Label {
                Layout.leftMargin: 10
                text: Files.clock(seek.shown, seek.hours) + " / " + Files.clock(videoView.player.duration, seek.hours)
                font: Files.numbers(window.font, 13)
                color: window.cText
            }

            Item { Layout.fillWidth: true }

            IconButton {
                id: speedButton
                visible: videoView.width > 560
                glyph: "speed"
                tip: videoView.player.rate === 1 ? qsTr("Speed") : qsTr("Speed: %1x").arg(videoView.player.rate)
                on: videoView.player.rate !== 1
                onClicked: speedMenu.popup(speedButton, 0, -speedMenu.implicitHeight - 6)
            }

            IconButton {
                id: soundButton
                visible: videoView.player.soundTracks.length > 1
                glyph: "voices"
                tip: qsTr("Sound track")
                onClicked: soundMenu.popup(soundButton, 0, -soundMenu.implicitHeight - 6)
            }

            IconButton {
                id: subtitleButton
                visible: videoView.player.subtitleTracks.length > 0
                glyph: "captions"
                tip: qsTr("Subtitles (C)")
                on: videoView.player.subtitleTrack >= 0
                onClicked: subtitleMenu.popup(subtitleButton, 0, -subtitleMenu.implicitHeight - 6)
            }

            IconButton {
                id: moreButton
                glyph: "more"
                tip: qsTr("More")
                onClicked: otherMenu.popup(moreButton, moreButton.width - otherMenu.width, -otherMenu.implicitHeight - 6)
            }

            IconButton {
                glyph: window.visibility === Window.FullScreen ? "shrink" : "spread"
                tip: window.visibility === Window.FullScreen ? qsTr("Leave full screen (F)") : qsTr("Full screen (F)")
                onClicked: videoView.toggleFull()
            }
        }
    }

    Rectangle {
        id: goOn

        property alias text: goOnLabel.text

        function show() {
            opacity = 1
            goOnRest.restart()
        }

        anchors.left: parent.left
        anchors.leftMargin: 24
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 138
        width: goOnRow.implicitWidth + 24
        height: 48
        radius: 14
        color: "#e6262626"
        opacity: 0
        visible: opacity > 0 && !videoView.broken
        Behavior on opacity { NumberAnimation { duration: 180 } }

        Row {
            id: goOnRow
            x: 16
            anchors.verticalCenter: parent.verticalCenter
            spacing: 14

            Label {
                id: goOnLabel
                anchors.verticalCenter: parent.verticalCenter
                font.pixelSize: 14
                color: window.cText
            }

            ActionButton {
                implicitHeight: 32
                text: qsTr("Start again")
                onClicked: {
                    videoView.player.seek(0)
                    goOn.opacity = 0
                }
            }
        }

        Timer {
            id: goOnRest
            interval: 6000
            onTriggered: goOn.opacity = 0
        }
    }

    FilesMenu {
        id: speedMenu
        initiator: speedButton

        Repeater {
            model: videoView.speeds
            MenuRow {
                required property real modelData
                text: modelData === 1 ? qsTr("Normal") : modelData + "x"
                ticked: videoView.player.rate === modelData
                onTriggered: videoView.player.rate = modelData
            }
        }
    }

    FilesMenu {
        id: soundMenu
        initiator: soundButton

        Repeater {
            model: videoView.player.soundTracks
            MenuRow {
                required property string modelData
                required property int index
                text: modelData
                ticked: videoView.player.soundTrack === index
                onTriggered: videoView.player.soundTrack = index
            }
        }
    }

    FilesMenu {
        id: subtitleMenu
        initiator: subtitleButton

        MenuRow {
            text: qsTr("No subtitles")
            ticked: videoView.player.subtitleTrack < 0
            onTriggered: videoView.player.subtitleTrack = -1
        }

        Repeater {
            model: videoView.player.subtitleTracks
            MenuRow {
                required property string modelData
                required property int index
                text: modelData
                ticked: videoView.player.subtitleTrack === index
                onTriggered: videoView.player.subtitleTrack = index
            }
        }
    }

    FilesMenu {
        id: otherMenu
        initiator: moreButton

        MenuRow {
            glyph: "download"
            text: qsTr("Download")
            onTriggered: videoView.page.download(videoView.player.item)
        }
        MenuRow {
            glyph: "out"
            text: qsTr("Open with another program")
            onTriggered: videoView.hand("openOutside")
        }
        MenuRow {
            glyph: "pc"
            text: qsTr("Play on %1").arg(videoView.page ? videoView.page.pcName : "")
            visible: videoView.page ? videoView.page.canOpenThere : false
            onTriggered: videoView.hand("openThere")
        }
    }
}
