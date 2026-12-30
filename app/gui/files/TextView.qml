import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

import Files

FocusScope {
    id: textView

    property string uuid
    property var item: ({})
    property var page
    property bool ownBar: true
    property int letters: Math.max(10, Math.min(34, parseInt(Files.setting("letters", 15))))
    property bool wrap: "" + Files.setting("wrap", true) === "true"
    property bool finding: false
    property int hits: 0
    property int hit: 0
    property bool seeking: false
    readonly property bool codeLike: /\.(log|json|xml|ini|cfg|conf|csv|tsv|js|ts|py|c|cpp|h|hpp|cs|java|kt|lua|rs|go|sh|bat|cmd|ps1|yml|yaml|toml|css|html|htm|sql|srt|vtt|properties)$/i.test(item.name || "")

    objectName: item.name || ""

    function close() {
        stackView.pop()
    }

    function size(by) {
        letters = Math.max(10, Math.min(34, letters + by))
        Files.setSetting("letters", letters)
    }

    function find(forward, fresh) {
        var words = findBox.text.toLowerCase()
        seeking = false
        if (words === "") {
            hits = 0
            area.deselect()
            return
        }
        var all = area.text.toLowerCase()
        var count = 0
        var spot = all.indexOf(words)
        while (spot >= 0 && count < 9999) {
            count++
            spot = all.indexOf(words, spot + words.length)
        }
        hits = count
        if (count === 0) {
            area.deselect()
            if (finding && source.more && source.problem === "") {
                seeking = true
                seekTimer.restart()
            }
            return
        }
        var from
        if (forward) {
            from = all.indexOf(words, fresh ? Math.min(area.selectionStart, area.selectionEnd) : area.selectionEnd)
            if (from < 0) {
                from = all.indexOf(words)
            }
        }
        else {
            from = area.selectionStart > 0 ? all.lastIndexOf(words, area.selectionStart - 1) : -1
            if (from < 0) {
                from = all.lastIndexOf(words)
            }
        }
        var place = 0
        spot = all.indexOf(words)
        while (spot >= 0 && spot <= from) {
            place++
            spot = all.indexOf(words, spot + words.length)
        }
        hit = place
        area.select(from, from + words.length)
        var box = area.positionToRectangle(from)
        flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, box.y - flick.height / 3))
        if (!wrap) {
            flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, box.x - flick.width / 3))
        }
    }

    function openFind() {
        finding = true
        findBox.forceActiveFocus(Qt.ShortcutFocusReason)
        findBox.selectAll()
    }

    function closeFind() {
        finding = false
        seeking = false
        area.forceActiveFocus()
    }

    FileText {
        id: source
        onTextChanged: area.text = text
        onAdded: function(piece) {
            area.insert(area.length, piece)
            if (textView.seeking) {
                seekTimer.interval = 60
                Qt.callLater(textView.find, true, true)
            }
        }
        onChanged: if (problem !== "") textView.seeking = false
    }

    Timer {
        id: seekTimer
        interval: 400
        onTriggered: {
            if (textView.seeking && !source.busy) {
                source.loadMore()
            }
        }
    }

    Component.onCompleted: source.load(uuid, item.path, item.size)
    StackView.onActivated: area.forceActiveFocus()
    onActiveFocusChanged: if (activeFocus && !finding) area.forceActiveFocus()

    Connections {
        target: Files
        function onStreamStarting() { textView.close() }
    }

    Keys.onPressed: function(event) {
        var ctrl = event.modifiers & Qt.ControlModifier
        event.accepted = true
        if (event.key === Qt.Key_Escape || event.key === Qt.Key_Back) {
            finding ? closeFind() : close()
        }
        else if (ctrl && event.key === Qt.Key_F) {
            openFind()
        }
        else if (event.key === Qt.Key_F3) {
            find(!(event.modifiers & Qt.ShiftModifier), false)
        }
        else if (ctrl && (event.key === Qt.Key_Plus || event.key === Qt.Key_Equal)) {
            size(1)
        }
        else if (ctrl && event.key === Qt.Key_Minus) {
            size(-1)
        }
        else if (event.key === Qt.Key_Backspace || (event.modifiers & Qt.AltModifier && event.key === Qt.Key_Left)) {
            close()
        }
        else {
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
            tip: qsTr("Back (Esc)")
            onClicked: textView.close()
        }

        Label {
            Layout.leftMargin: 4
            Layout.fillWidth: true
            text: textView.item.name || ""
            font.pixelSize: 17
            font.weight: Font.DemiBold
            color: window.cText
            elide: Text.ElideMiddle
        }

        IconButton {
            glyph: "search"
            tip: qsTr("Find (Ctrl+F)")
            on: textView.finding
            onClicked: textView.finding ? textView.closeFind() : textView.openFind()
        }

        IconButton {
            glyph: "wrap"
            tip: textView.wrap ? qsTr("Keep long lines whole") : qsTr("Break long lines")
            on: textView.wrap
            onClicked: {
                textView.wrap = !textView.wrap
                Files.setSetting("wrap", textView.wrap)
            }
        }

        IconButton {
            id: lettersButton
            glyph: "letters"
            tip: qsTr("Text size")
            onClicked: lettersMenu.popup(lettersButton, lettersButton.width - lettersMenu.width, height + 4)
        }

        IconButton {
            visible: textView.width > 520
            glyph: "copy"
            tip: area.selectedText !== "" ? qsTr("Copy the marked text") : qsTr("Copy all the text")
            onClicked: {
                source.copy(area.selectedText !== "" ? area.selectedText : area.text)
                toast.say(qsTr("Copied"))
            }
        }

        IconButton {
            id: moreButton
            glyph: "more"
            tip: qsTr("More")
            onClicked: otherMenu.popup(moreButton, moreButton.width - otherMenu.width, height + 4)
        }
    }

    Rectangle {
        id: findBar
        anchors.top: bar.bottom
        anchors.right: parent.right
        anchors.rightMargin: 20
        z: 5
        visible: textView.finding
        width: Math.min(parent.width - 40, 430)
        height: 54
        radius: 14
        color: window.cRaised

        RowLayout {
            anchors.fill: parent
            anchors.margins: 8
            spacing: 4

            SearchBox {
                id: findBox
                Layout.fillWidth: true
                placeholderText: qsTr("Find in this text")
                onTextChanged: {
                    seekTimer.interval = 400
                    textView.find(true, true)
                }
                onAccepted: textView.find(true, false)
                Keys.onEscapePressed: textView.closeFind()
            }

            Label {
                Layout.minimumWidth: 52
                visible: findBox.text !== ""
                horizontalAlignment: Text.AlignHCenter
                text: textView.seeking ? qsTr("Looking") : textView.hits === 0 ? qsTr("None") : textView.hit + "/" + textView.hits
                font.pixelSize: 12
                color: window.cMuted
            }

            IconButton {
                side: 34
                glyph: "up"
                glyphSide: 18
                enabled: textView.hits > 0
                tip: qsTr("Previous")
                onClicked: textView.find(false, false)
            }

            IconButton {
                side: 34
                glyph: "down"
                glyphSide: 18
                enabled: textView.hits > 0
                tip: qsTr("Next")
                onClicked: textView.find(true, false)
            }

            IconButton {
                side: 34
                glyph: "close"
                glyphSide: 16
                tip: qsTr("Close")
                onClicked: textView.closeFind()
            }
        }
    }

    Rectangle {
        anchors.top: bar.bottom
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 16
        anchors.horizontalCenter: parent.horizontalCenter
        width: parent.width - 40
        radius: 18
        color: window.cCard
        visible: source.problem === "" || source.text !== ""

        Flickable {
            id: flick
            anchors.fill: parent
            anchors.margins: 6
            anchors.bottomMargin: moreBar.visible ? moreBar.height + 6 : 6
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentWidth: area.width
            contentHeight: area.height
            ScrollBar.vertical: ScrollBar {}
            ScrollBar.horizontal: ScrollBar { visible: !textView.wrap }

            Basic.TextArea {
                id: area
                width: textView.wrap ? flick.width : Math.max(flick.width, implicitWidth)
                readOnly: true
                focus: true
                selectByMouse: true
                persistentSelection: true
                textFormat: TextEdit.PlainText
                wrapMode: textView.wrap ? TextEdit.WrapAtWordBoundaryOrAnywhere : TextEdit.NoWrap
                font.pixelSize: textView.letters
                font.family: textView.codeLike ? (Qt.platform.os === "windows" ? "Consolas" : "monospace") : Qt.application.font.family
                color: "#e2e2e2"
                selectionColor: "#5c5c5c"
                selectedTextColor: "#ffffff"
                padding: 18
                rightPadding: Math.max(28, leftPadding)
                leftPadding: textView.wrap && !textView.codeLike ? Math.max(18, (flick.width - 860) / 2) : 18
                background: null

                Keys.onPressed: function(event) {
                    if (event.modifiers !== Qt.NoModifier) {
                        return
                    }
                    var by = event.key === Qt.Key_Down ? 60 : event.key === Qt.Key_Up ? -60
                           : event.key === Qt.Key_PageDown || event.key === Qt.Key_Space ? flick.height - 40
                           : event.key === Qt.Key_PageUp ? -flick.height + 40
                           : event.key === Qt.Key_Home ? -1e9 : event.key === Qt.Key_End ? 1e9 : 0
                    if (by !== 0) {
                        flick.contentY = Math.max(0, Math.min(Math.max(0, flick.contentHeight - flick.height), flick.contentY + by))
                        event.accepted = true
                    }
                }

                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: otherMenu.popup()
                }
            }
        }

        Rectangle {
            id: moreBar
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: 54
            radius: 18
            color: window.cHover
            visible: source.text !== "" && (source.more || source.full || source.problem !== "")

            Label {
                anchors.left: parent.left
                anchors.leftMargin: 20
                anchors.right: moreText.visible ? moreText.left : parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                text: source.problem !== "" ? Files.problemText(source.problem, textView.page ? textView.page.pcName : "")
                    : source.full ? qsTr("This is the first part, %1. Open it with another program to see all of it.").arg(source.shown)
                    : qsTr("Showing %1").arg(source.shown)
                font.pixelSize: 13
                color: window.cMuted
                elide: Text.ElideRight
            }

            ActionButton {
                id: moreText
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                implicitHeight: 34
                visible: !source.full
                enabled: !source.busy
                text: source.busy ? qsTr("Loading") : source.problem !== "" ? qsTr("Try again") : qsTr("Load more")
                onClicked: source.loadMore()
            }
        }
    }

    BusyIndicator {
        anchors.centerIn: parent
        running: source.busy && source.text === ""
    }

    Label {
        anchors.centerIn: parent
        visible: !source.busy && source.text === "" && source.problem === ""
        text: qsTr("This file is empty")
        font.pixelSize: 15
        color: window.cMuted
    }

    Notice {
        anchors.centerIn: parent
        visible: source.problem !== "" && source.text === ""
        glyph: "warning"
        heading: Files.problemTitle(source.problem)
        body: Files.problemText(source.problem, textView.page ? textView.page.pcName : "")
        action: qsTr("Try again")
        onActed: source.loadMore()
    }

    Toast {
        id: toast
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 40
    }

    FilesMenu {
        id: lettersMenu
        initiator: lettersButton

        Repeater {
            model: [[12, qsTr("Small")], [15, qsTr("Normal")], [18, qsTr("Large")], [23, qsTr("Very large")]]
            MenuRow {
                required property var modelData
                text: modelData[1]
                ticked: textView.letters === modelData[0]
                onTriggered: textView.size(modelData[0] - textView.letters)
            }
        }
    }

    FilesMenu {
        id: otherMenu
        initiator: moreButton

        MenuRow {
            glyph: "copy"
            text: area.selectedText !== "" ? qsTr("Copy the marked text") : qsTr("Copy all the text")
            onTriggered: {
                source.copy(area.selectedText !== "" ? area.selectedText : area.text)
                toast.say(qsTr("Copied"))
            }
        }
        MenuRow {
            glyph: "download"
            text: qsTr("Download")
            onTriggered: textView.page.download(textView.item)
        }
        MenuRow {
            glyph: "out"
            text: qsTr("Open with another program")
            visible: !Files.neverStarts(textView.item.path || "")
            onTriggered: {
                var item = textView.item
                textView.close()
                textView.page.openOutside(item)
            }
        }
        MenuRow {
            glyph: "pc"
            text: qsTr("Open on %1").arg(textView.page ? textView.page.pcName : "")
            visible: textView.page ? textView.page.canOpenThere : false
            onTriggered: textView.page.openThere(textView.item)
        }
    }
}
