import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window

import Files

FocusScope {
    id: pictureView

    property string uuid
    property var queue: []
    property int start: 0
    property int at: start
    property var page
    property bool ownBar: true
    property bool plain: true
    readonly property var item: queue[at] || ({})
    property real zoom: 1
    property real panX: 0
    property real panY: 0
    property int turn: 0
    property bool awake: true
    property int before: Window.Windowed
    property bool leaving: false
    readonly property bool sideways: turn % 180 !== 0
    readonly property real naturalWidth: sideways ? picture.sourceSize.height : picture.sourceSize.width
    readonly property real naturalHeight: sideways ? picture.sourceSize.width : picture.sourceSize.height
    readonly property real fitScale: naturalWidth > 0 && naturalHeight > 0
                                     ? Math.min(1 / Screen.devicePixelRatio, stage.width / naturalWidth, stage.height / naturalHeight) : 1
    readonly property real shownWidth: naturalWidth * fitScale * zoom
    readonly property real shownHeight: naturalHeight * fitScale * zoom
    readonly property real most: Math.max(4, 4 / (fitScale * Screen.devicePixelRatio))

    objectName: item.name || ""

    function reset() {
        zoom = 1
        panX = 0
        panY = 0
    }

    function go(by) {
        var to = at + by
        if (to >= 0 && to < queue.length) {
            at = to
        }
        stir()
    }

    onAtChanged: {
        reset()
        turn = 0
        page.recent(item)
    }

    function hold() {
        var roomX = Math.max(0, (shownWidth - stage.width) / 2)
        var roomY = Math.max(0, (shownHeight - stage.height) / 2)
        panX = Math.max(-roomX, Math.min(roomX, panX))
        panY = Math.max(-roomY, Math.min(roomY, panY))
    }

    function zoomTo(value, x, y) {
        var next = Math.max(1, Math.min(most, value))
        var fromX = x - stage.width / 2 - panX
        var fromY = y - stage.height / 2 - panY
        panX -= fromX * (next / zoom - 1)
        panY -= fromY * (next / zoom - 1)
        zoom = next
        hold()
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
    }

    function close() {
        if (leaving) {
            return
        }
        leaving = true
        if (full()) {
            toggleFull()
        }
        stackView.pop()
    }

    function stir() {
        awake = true
        rest.restart()
    }

    Component.onCompleted: page.recent(item)

    Timer {
        id: rest
        interval: 2600
        running: true
        onTriggered: pictureView.awake = false
    }

    Connections {
        target: Files
        function onStreamStarting() { pictureView.close() }
    }

    Keys.onPressed: function(event) {
        event.accepted = true
        switch (event.key) {
        case Qt.Key_Escape:
        case Qt.Key_Back:
            full() ? toggleFull() : close()
            break
        case Qt.Key_Backspace:
            close()
            break
        case Qt.Key_Left:
        case Qt.Key_PageUp:
            event.modifiers & Qt.AltModifier ? close() : go(-1)
            break
        case Qt.Key_Right:
        case Qt.Key_PageDown:
        case Qt.Key_Space:
            go(1)
            break
        case Qt.Key_Up:
        case Qt.Key_Plus:
        case Qt.Key_Equal:
            zoomTo(zoom * 1.25, stage.width / 2, stage.height / 2)
            break
        case Qt.Key_Down:
        case Qt.Key_Minus:
            zoomTo(zoom / 1.25, stage.width / 2, stage.height / 2)
            break
        case Qt.Key_0:
            reset()
            break
        case Qt.Key_R:
            turn += event.modifiers & Qt.ShiftModifier ? -90 : 90
            reset()
            break
        case Qt.Key_F:
        case Qt.Key_F11:
        case Qt.Key_Return:
        case Qt.Key_Enter:
            toggleFull()
            break
        case Qt.Key_Home:
            at = 0
            break
        case Qt.Key_End:
            at = queue.length - 1
            break
        case Qt.Key_Menu:
            otherMenu.popup(moreButton, moreButton.width - otherMenu.width, moreButton.height + 4)
            break
        default:
            event.accepted = false
        }
    }

    Rectangle {
        anchors.fill: parent
        color: "black"
    }

    Item {
        id: stage
        anchors.fill: parent
        clip: true
        onWidthChanged: pictureView.hold()
        onHeightChanged: pictureView.hold()

        Image {
            anchors.centerIn: parent
            width: Math.min(parent.width, 640)
            height: Math.min(parent.height, 640)
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            cache: false
            source: Files.thumbUrl(pictureView.uuid, pictureView.item)
            sourceSize.width: 320
            sourceSize.height: 320
            visible: picture.status === Image.Loading
            opacity: 0.55
        }

        Image {
            id: picture
            x: (stage.width - width) / 2 + pictureView.panX
            y: (stage.height - height) / 2 + pictureView.panY
            width: sourceSize.width * pictureView.fitScale * pictureView.zoom
            height: sourceSize.height * pictureView.fitScale * pictureView.zoom
            rotation: pictureView.turn
            visible: status === Image.Ready && !moving.active
            asynchronous: true
            cache: false
            mipmap: true
            smooth: pictureView.zoom * pictureView.fitScale < 3
            source: Files.moves(pictureView.item.path || "") ? "" : Files.pictureUrl(pictureView.uuid, pictureView.item)
        }

        Loader {
            id: moving
            property string file: ""
            anchors.centerIn: parent
            active: file !== ""
            sourceComponent: AnimatedImage {
                source: moving.file
                cache: false
                width: Math.min(sourceSize.width, stage.width)
                height: Math.min(sourceSize.height, stage.height)
                fillMode: Image.PreserveAspectFit
            }
        }
    }

    Connections {
        target: Files.opener
        function onBrought(path, url) {
            if (path === pictureView.item.path) {
                moving.file = url
            }
        }
    }

    onItemChanged: {
        moving.file = ""
        if (Files.moves(item.path || "")) {
            Files.opener.bring(uuid, item)
        }
    }

    MouseArea {
        id: mouse
        property real grabX
        property real grabY
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.BackButton
        cursorShape: pictureView.zoom > 1 ? (pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor)
                   : pictureView.awake ? Qt.ArrowCursor : Qt.BlankCursor
        onPressed: function(event) {
            pictureView.forceActiveFocus()
            grabX = event.x - pictureView.panX
            grabY = event.y - pictureView.panY
        }
        onPositionChanged: function(event) {
            pictureView.stir()
            if (pressed && pictureView.zoom > 1) {
                pictureView.panX = event.x - grabX
                pictureView.panY = event.y - grabY
                pictureView.hold()
            }
        }
        onClicked: function(event) {
            if (event.button === Qt.BackButton) {
                pictureView.close()
            }
            else if (event.button === Qt.RightButton) {
                otherMenu.popup()
            }
        }
        onDoubleClicked: function(event) {
            if (event.button === Qt.LeftButton) {
                if (pictureView.zoom > 1) {
                    pictureView.reset()
                }
                else {
                    pictureView.zoomTo(Math.max(2, 1 / (pictureView.fitScale * Screen.devicePixelRatio)), event.x, event.y)
                }
            }
        }
        onWheel: function(wheel) {
            pictureView.zoomTo(pictureView.zoom * (wheel.angleDelta.y > 0 ? 1.2 : 1 / 1.2), wheel.x, wheel.y)
        }
    }

    BusyIndicator {
        anchors.centerIn: parent
        width: 56
        height: 56
        running: picture.status === Image.Loading || (Files.moves(pictureView.item.path || "") && moving.file === "")
    }

    Notice {
        anchors.centerIn: parent
        visible: picture.status === Image.Error
        glyph: "pictures"
        heading: qsTr("This picture can't be shown here")
        body: qsTr("Open it with another program instead.")
        action: qsTr("Open with another program")
        onActed: pictureView.outside()
    }

    function outside() {
        var item = pictureView.item
        close()
        page.openOutside(item)
    }

    component Side: IconButton {
        side: 48
        glyphSide: 26
        rest: "#80161616"
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        opacity: pictureView.awake && enabled ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 180 } }
    }

    Side {
        x: 16
        glyph: "back"
        enabled: pictureView.at > 0
        tip: qsTr("Previous picture")
        onClicked: pictureView.go(-1)
    }

    Side {
        x: parent.width - width - 16
        glyph: "forward"
        enabled: pictureView.at < pictureView.queue.length - 1
        tip: qsTr("Next picture")
        onClicked: pictureView.go(1)
    }

    Rectangle {
        width: parent.width
        height: 84
        opacity: pictureView.awake || otherMenu.visible ? 1 : 0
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
            spacing: 4

            IconButton {
                glyph: "back"
                tip: qsTr("Back (Esc)")
                onClicked: pictureView.close()
            }

            Label {
                Layout.leftMargin: 4
                Layout.fillWidth: true
                text: (pictureView.item.name || "")
                font.pixelSize: 17
                font.weight: Font.DemiBold
                color: window.cText
                elide: Text.ElideMiddle
            }

            Label {
                Layout.rightMargin: 8
                visible: pictureView.queue.length > 1
                text: qsTr("%1 of %2").arg(pictureView.at + 1).arg(pictureView.queue.length)
                font.pixelSize: 13
                color: window.cText
            }

            IconButton {
                visible: pictureView.zoom > 1
                glyph: "fit"
                tip: qsTr("Fit to the window (0)")
                onClicked: pictureView.reset()
            }

            IconButton {
                glyph: "turn"
                tip: qsTr("Turn (R)")
                onClicked: {
                    pictureView.turn += 90
                    pictureView.reset()
                }
            }

            IconButton {
                visible: pictureView.width > 520
                glyph: "download"
                tip: qsTr("Download")
                onClicked: pictureView.page.download(pictureView.item)
            }

            IconButton {
                glyph: window.visibility === Window.FullScreen ? "shrink" : "spread"
                tip: window.visibility === Window.FullScreen ? qsTr("Leave full screen (F)") : qsTr("Full screen (F)")
                onClicked: pictureView.toggleFull()
            }

            IconButton {
                id: moreButton
                glyph: "more"
                tip: qsTr("More")
                onClicked: otherMenu.popup(moreButton, moreButton.width - otherMenu.width, height + 4)
            }
        }
    }

    FilesMenu {
        id: otherMenu
        initiator: moreButton

        MenuRow {
            glyph: "download"
            text: qsTr("Download")
            onTriggered: pictureView.page.download(pictureView.item)
        }
        MenuRow {
            glyph: "out"
            text: qsTr("Open with another program")
            onTriggered: pictureView.outside()
        }
        MenuRow {
            glyph: "pc"
            text: qsTr("Open on %1").arg(pictureView.page ? pictureView.page.pcName : "")
            visible: pictureView.page ? pictureView.page.canOpenThere : false
            onTriggered: pictureView.page.openThere(pictureView.item)
        }
    }
}
