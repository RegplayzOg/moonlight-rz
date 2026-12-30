import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import Files

FocusScope {
    id: filesView

    property string uuid
    property bool ownBar: true
    property bool plain: false
    readonly property bool narrow: width < 900
    readonly property bool tiny: width < 700
    readonly property var files: desk.files
    readonly property bool choosing: files.selectedCount > 0
    readonly property bool showDetails: desk.path !== "" && details && width >= 1080 && !troubled
    readonly property bool troubled: desk.problem !== ""
    property bool details: Files.setting("details", true) == true || Files.setting("details", "true") === "true"
    property bool searchOpen: false
    readonly property string pcName: desk.pcName
    readonly property bool canOpenThere: desk.canOpen
    readonly property bool canPlay: Files.player.available && GraphicsInfo.api !== GraphicsInfo.Software

    objectName: desk.pcName

    FileBrowser {
        id: desk
        uuid: filesView.uuid

        onArrived: function(highlight) {
            pane.goTo(highlight)
            focusLater.restart()
        }
        onFailed: function(title, text) {
            askDialog.ask({ heading: title, body: text, no: qsTr("OK") })
        }
        onSaid: function(text) { toast.say(text) }
        onPlaceChanged: {
            searchBox.text = ""
            searchOpen = false
        }
    }

    Timer {
        id: focusLater
        interval: 0
        onTriggered: {
            if (!searchBox.activeFocus && filesView.activeFocus) {
                filesView.settle()
            }
        }
    }

    Connections {
        target: Files.jobs
        function onNoRecycleBin(uuid, paths) {
            if (uuid === filesView.uuid) {
                askDialog.ask({
                    heading: qsTr("Delete for good?"),
                    body: qsTr("There is no Recycle Bin for this place. Deleted files can't be brought back."),
                    yes: qsTr("Delete for good"),
                    careful: true,
                    onYes: function() { Files.jobs.remove(uuid, paths, true) }
                })
            }
        }
    }

    Connections {
        target: Files.opener
        function onFailed(code, item) {
            if (code === "no_local_program") {
                askDialog.ask({
                    heading: qsTr("No program for this file"),
                    body: qsTr("This computer has no program that opens %1.").arg(item.name),
                    yes: qsTr("Download"),
                    other: desk.canOpen ? qsTr("Open on %1").arg(desk.pcName) : "",
                    onYes: function() { filesView.download(item) },
                    onOther: function() { desk.openOnPc(item.path) }
                })
            }
            else {
                askDialog.ask({
                    heading: Files.problemTitle(code),
                    body: Files.problemText(code, desk.pcName),
                    yes: Files.canRetry(code) ? qsTr("Try again") : "",
                    no: Files.canRetry(code) ? qsTr("Cancel") : qsTr("OK"),
                    onYes: function() { Files.opener.open(filesView.uuid, item) }
                })
            }
        }
    }

    StackView.onActivated: settle()

    onActiveFocusChanged: if (activeFocus) settle()

    function settle() {
        if (troubled) {
            problemNotice.focusAction()
        }
        else if (desk.path === "" && desk.query === "") {
            homePane.forceActiveFocus(Qt.TabFocusReason)
        }
        else {
            pane.forceActiveFocus(Qt.TabFocusReason)
        }
    }

    function leave() {
        stackView.pop(filesView.StackView.view.get(filesView.StackView.index - 1))
    }

    function back() {
        if (desk.canGoBack) {
            desk.back()
        }
        else {
            leave()
        }
    }

    function openItem(item) {
        if (item.isFolder) {
            desk.go(item.path)
            return
        }
        var way = Files.way(item.path)
        if (item.name === undefined) {
            item.name = item.path.split("\\").pop()
        }
        switch (way) {
        case 1:
            if (canPlay) {
                view("VideoView.qml", item, way)
            }
            else {
                openOutside(item)
            }
            break
        case 2:
            if (Files.player.available) {
                view("MusicView.qml", item, way)
            }
            else {
                openOutside(item)
            }
            break
        case 3:
            view("PictureView.qml", item, way)
            break
        case 4:
            desk.addRecent(item)
            stackView.push("TextView.qml", { uuid: uuid, item: item, page: filesView })
            break
        case 6:
            askDialog.ask({
                heading: item.icon === "program" ? qsTr("%1 is a program").arg(item.name) : qsTr("%1 doesn't open here").arg(item.name),
                body: item.icon === "program" ? qsTr("Programs from another PC never start here by themselves. You can run it on %1, or download it.").arg(desk.pcName)
                                              : qsTr("Files of this kind can change your computer, so they don't open by themselves. You can open it on %1, or download it.").arg(desk.pcName),
                yes: qsTr("Download"),
                other: desk.canOpen ? qsTr("Open on %1").arg(desk.pcName) : "",
                onYes: function() { filesView.download(item) },
                onOther: function() { desk.openOnPc(item.path) }
            })
            break
        default:
            openOutside(item)
        }
    }

    function view(page, item, way) {
        desk.addRecent(item)
        var all = desk.neighbours(item.path, way)
        var at = -1
        for (var i = 0; i < all.length; i++) {
            if (all[i].path === item.path) {
                at = i
            }
        }
        if (at < 0) {
            all = [item]
            at = 0
        }
        stackView.push(page, { uuid: uuid, queue: all, start: at, page: filesView })
    }

    function openOutside(item) {
        var start = function() {
            desk.addRecent(item)
            Files.opener.open(filesView.uuid, item)
        }
        if (Files.opener.isLarge(item.size)) {
            askDialog.ask({
                heading: qsTr("Open %1?").arg(item.name),
                body: qsTr("It is %1 big and must be copied to this computer first. That can take a while.").arg(item.sizeText),
                yes: qsTr("Copy and open"),
                other: desk.canOpen ? qsTr("Open on %1").arg(desk.pcName) : "",
                onYes: start,
                onOther: function() { desk.openOnPc(item.path) }
            })
        }
        else {
            start()
        }
    }

    function recent(item) {
        if (item.path !== undefined) {
            desk.addRecent(item)
        }
    }

    function openThere(item) {
        desk.openOnPc(item.path)
    }

    function download(item) {
        desk.downloadOne(item, "")
    }

    function downloadChosen() {
        desk.download("")
    }

    function hold(move) {
        var count = files.selectedCount
        Files.jobs.hold(uuid, desk.selectedPaths(), move)
        files.clearSelection()
    }

    function paste() {
        if (pasteStrip.visible && pasteStrip.possible) {
            Files.jobs.paste(uuid, desk.path)
        }
    }

    function removeChosen() {
        var paths = desk.selectedPaths()
        if (paths.length === 0) {
            return
        }
        var what = paths.length === 1 ? files.describe(files.firstSelected).name : qsTr("%1 items").arg(paths.length)
        askDialog.ask({
            heading: qsTr("Delete %1?").arg(what),
            body: qsTr("It goes to the Recycle Bin on %1, so you can still get it back there.").arg(desk.pcName),
            yes: qsTr("Delete"),
            onYes: function() { Files.jobs.remove(filesView.uuid, paths, false) }
        })
    }

    function renameChosen() {
        if (files.selectedCount !== 1) {
            return
        }
        var item = files.describe(files.firstSelected)
        nameDialog.ask({
            heading: item.isFolder ? qsTr("Rename folder") : qsTr("Rename file"),
            yes: qsTr("Rename"),
            name: item.name,
            folder: item.isFolder,
            check: function(text) { return desk.nameProblem(text) },
            onYes: function(name) { desk.rename(item.path, name) }
        })
    }

    function makeFolder() {
        nameDialog.ask({
            heading: qsTr("New folder"),
            yes: qsTr("Create"),
            name: desk.freeFolderName(),
            keepable: true,
            folder: true,
            check: function(text) { return desk.nameProblem(text) },
            onYes: function(name) { desk.newFolder(name) }
        })
    }

    function sendTo() {
        if (desk.path !== "") {
            return { path: desk.path, name: desk.title }
        }
        for (var i = 0; i < desk.places.length; i++) {
            if (desk.places[i].kind === "downloads") {
                return desk.places[i]
            }
        }
        return { path: "", name: "" }
    }

    function openSearch() {
        searchOpen = true
        searchBox.forceActiveFocus(Qt.ShortcutFocusReason)
        searchBox.selectAll()
    }

    Keys.onPressed: function(event) {
        var ctrl = event.modifiers & Qt.ControlModifier
        var shift = event.modifiers & Qt.ShiftModifier
        var alt = event.modifiers & Qt.AltModifier
        event.accepted = true
        if (event.key === Qt.Key_Escape || event.key === Qt.Key_Back) {
            if (files.selectedCount > 1) {
                files.clearSelection()
            }
            else if (desk.query !== "" || searchBox.activeFocus) {
                searchBox.text = ""
                searchOpen = false
                pane.forceActiveFocus(Qt.TabFocusReason)
                desk.search("")
            }
            else {
                back()
            }
        }
        else if (alt && event.key === Qt.Key_Left) {
            back()
        }
        else if (event.key === Qt.Key_Backspace) {
            if (desk.canGoBack) {
                desk.back()
            }
        }
        else if (alt && event.key === Qt.Key_Right) {
            desk.forward()
        }
        else if (alt && event.key === Qt.Key_Up) {
            desk.up()
        }
        else if (event.key === Qt.Key_F5 || (ctrl && event.key === Qt.Key_R)) {
            desk.refresh()
        }
        else if (ctrl && event.key === Qt.Key_F) {
            openSearch()
        }
        else if (ctrl && event.key === Qt.Key_A && pane.visible) {
            files.selectAll()
        }
        else if (event.key === Qt.Key_F2 && choosing && desk.canWrite) {
            renameChosen()
        }
        else if (event.key === Qt.Key_Delete && choosing && desk.canWrite) {
            removeChosen()
        }
        else if (ctrl && event.key === Qt.Key_C && choosing && desk.canWrite) {
            hold(false)
        }
        else if (ctrl && event.key === Qt.Key_X && choosing && desk.canWrite) {
            hold(true)
        }
        else if (ctrl && event.key === Qt.Key_V) {
            paste()
        }
        else if (ctrl && shift && event.key === Qt.Key_N && desk.canWrite && desk.path !== "") {
            makeFolder()
        }
        else if (ctrl && event.key === Qt.Key_D && choosing) {
            downloadChosen()
        }
        else if (ctrl && event.key === Qt.Key_H) {
            desk.showHidden = !desk.showHidden
        }
        else {
            event.accepted = false
        }
    }

    MouseArea {
        anchors.fill: parent
        z: 50
        acceptedButtons: Qt.BackButton | Qt.ForwardButton
        onClicked: function(mouse) {
            if (mouse.button === Qt.ForwardButton) {
                desk.forward()
            }
            else {
                back()
            }
        }
    }

    Item {
        id: topBar
        width: parent.width
        height: 60

        Row {
            id: arrows
            x: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2

            IconButton {
                id: backArrow
                glyph: "back"
                tip: desk.canGoBack ? qsTr("Back") : qsTr("Back to your computers")
                onClicked: filesView.back()
                Keys.onDownPressed: filesView.settle()
            }

            IconButton {
                visible: !filesView.tiny
                glyph: "forward"
                enabled: desk.canGoForward
                tip: qsTr("Forward")
                onClicked: desk.forward()
                Keys.onDownPressed: filesView.settle()
            }

            IconButton {
                visible: desk.path !== ""
                glyph: "above"
                tip: qsTr("Up to the folder above")
                onClicked: desk.up()
                Keys.onDownPressed: filesView.settle()
            }
        }

        Breadcrumbs {
            anchors.left: arrows.right
            anchors.leftMargin: 6
            anchors.right: searchBox.visible ? searchBox.left : searchButton.left
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            visible: !(filesView.tiny && searchBox.visible)
            pcName: desk.pcName
            crumbs: desk.crumbs
            onLeave: filesView.leave()
            onChosen: function(path) { desk.go(path) }
            Keys.onDownPressed: filesView.settle()
        }

        IconButton {
            id: searchButton
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            visible: filesView.tiny && !searchBox.visible
            glyph: "search"
            tip: qsTr("Search (Ctrl+F)")
            onClicked: filesView.openSearch()
            Keys.onDownPressed: filesView.settle()
        }

        SearchBox {
            id: searchBox
            anchors.right: parent.right
            anchors.rightMargin: 20
            anchors.verticalCenter: parent.verticalCenter
            width: filesView.tiny ? filesView.width - arrows.width - 48 : Math.min(300, filesView.width * 0.27)
            visible: !filesView.tiny || filesView.searchOpen || text !== ""
            placeholderText: desk.path === "" ? qsTr("Search your files") : qsTr("Search in %1").arg(desk.title)
            onTextChanged: desk.search(text)
            Keys.onDownPressed: filesView.settle()
            Keys.onReturnPressed: filesView.settle()
            Keys.onEnterPressed: filesView.settle()
        }
    }

    Item {
        id: tools
        anchors.top: topBar.bottom
        width: parent.width
        height: visible ? 50 : 0
        visible: (desk.path !== "" || desk.query !== "") && !filesView.troubled

        Keys.onDownPressed: filesView.settle()

        Row {
            id: chips
            x: 20
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            visible: !filesView.choosing && !filesView.tiny

            Repeater {
                id: chipRepeater
                model: [qsTr("All"), qsTr("Videos"), qsTr("Pictures"), qsTr("Music"), qsTr("Documents")]

                Chip {
                    required property string modelData
                    required property int index
                    text: modelData
                    on: desk.group === index
                    onClicked: desk.group = index
                    Keys.onRightPressed: nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
                    Keys.onLeftPressed: nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
                    Keys.onUpPressed: backArrow.forceActiveFocus(Qt.TabFocusReason)
                }
            }
        }

        ActionButton {
            id: groupButton
            x: 20
            anchors.verticalCenter: parent.verticalCenter
            visible: !filesView.choosing && filesView.tiny
            implicitHeight: 34
            text: chipRepeater.model[desk.group]
            glyph: "down"
            onClicked: groupMenu.popup(groupButton, 0, height + 4)
        }

        FilesMenu {
            id: groupMenu
            initiator: groupButton

            Repeater {
                model: chipRepeater.model
                MenuRow {
                    required property string modelData
                    required property int index
                    text: modelData
                    ticked: desk.group === index
                    onTriggered: desk.group = index
                }
            }
        }

        Row {
            anchors.right: parent.right
            anchors.rightMargin: 20
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            visible: !filesView.choosing

            AbstractButton {
                id: sortButton
                anchors.verticalCenter: parent.verticalCenter
                height: 38
                focusPolicy: Qt.TabFocus
                leftPadding: 12
                rightPadding: 12
                contentItem: Row {
                    spacing: 8

                    IconLabelMark { glyph: "sort" }

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !filesView.narrow
                        text: sortMenu.names[desk.order]
                        font.pixelSize: 13
                        color: sortButton.hovered || sortButton.activeFocus ? window.cText : window.cMuted
                    }
                }
                background: Rectangle {
                    radius: 12
                    color: sortButton.hovered || sortButton.activeFocus ? window.cRaised : "transparent"
                    border.width: sortButton.visualFocus ? 2 : 0
                    border.color: window.cLight
                }
                Accessible.name: qsTr("Sort")
                ToolTip.delay: 500
                ToolTip.visible: hovered && !sortMenu.visible
                ToolTip.text: qsTr("Sort")
                onClicked: sortMenu.popup(sortButton, 0, height + 4)
                Keys.onReturnPressed: clicked()
                Keys.onEnterPressed: clicked()
                Keys.onRightPressed: nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
                Keys.onLeftPressed: nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)

                FilesMenu {
                    id: sortMenu
                    initiator: sortButton
                    readonly property var names: [qsTr("Name"), qsTr("Newest first"), qsTr("Oldest first"), qsTr("Largest first"), qsTr("Type")]

                    Repeater {
                        model: sortMenu.names
                        MenuRow {
                            required property string modelData
                            required property int index
                            text: modelData
                            ticked: desk.order === index
                            onTriggered: desk.order = index
                        }
                    }
                }
            }

            IconButton {
                glyph: desk.grid ? "list" : "grid"
                tip: desk.grid ? qsTr("Show as a list") : qsTr("Show as pictures")
                onClicked: desk.grid = !desk.grid
            }

            IconButton {
                visible: desk.canWrite && desk.path !== "" && !filesView.tiny
                glyph: "newfolder"
                tip: qsTr("New folder")
                onClicked: filesView.makeFolder()
            }

            IconButton {
                id: moreButton
                glyph: "more"
                tip: qsTr("More")
                onClicked: pageMenu.popup(moreButton, moreButton.width - pageMenu.width, height + 4)
            }

            Item {
                width: 4
                height: 1
            }

            ActionButton {
                visible: desk.canWrite && desk.path !== "" && pickers.item !== null
                primary: true
                glyph: "upload"
                text: filesView.tiny ? "" : qsTr("Send files")
                tip: qsTr("Send files from this computer to %1").arg(desk.title)
                onClicked: pickers.item.askFiles()
            }
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 20
            visible: filesView.choosing
            spacing: 4

            IconButton {
                glyph: "close"
                tip: qsTr("Clear selection")
                onClicked: {
                    filesView.files.clearSelection()
                    pane.forceActiveFocus(Qt.TabFocusReason)
                }
            }

            Label {
                Layout.fillWidth: true
                text: qsTr("%1 selected").arg(filesView.files.selectedCount)
                      + (filesView.files.selectedSize !== "" && !filesView.tiny ? "  ·  " + filesView.files.selectedSize : "")
                font.pixelSize: 14
                font.weight: Font.DemiBold
                color: window.cText
                elide: Text.ElideRight
            }

            IconButton {
                visible: desk.canWrite
                glyph: "copy"
                tip: qsTr("Copy to another folder (Ctrl+C)")
                onClicked: filesView.hold(false)
            }

            IconButton {
                visible: desk.canWrite
                glyph: "move"
                tip: qsTr("Move to another folder (Ctrl+X)")
                onClicked: filesView.hold(true)
            }

            IconButton {
                visible: desk.canWrite && !filesView.tiny
                enabled: filesView.files.selectedCount === 1
                glyph: "pen"
                tip: qsTr("Rename (F2)")
                onClicked: filesView.renameChosen()
            }

            IconButton {
                visible: desk.canWrite
                glyph: "trash"
                tip: qsTr("Delete")
                onClicked: filesView.removeChosen()
            }

            IconButton {
                id: chosenMore
                glyph: "more"
                tip: qsTr("More")
                onClicked: {
                    var row = filesView.files.firstSelected
                    itemMenu.item = filesView.files.describe(row)
                    itemMenu.initiator = chosenMore
                    itemMenu.popup(chosenMore, chosenMore.width - itemMenu.width, height + 4)
                }
            }

            ActionButton {
                Layout.leftMargin: 4
                primary: true
                glyph: "download"
                text: filesView.tiny ? "" : qsTr("Download")
                tip: qsTr("Save in %1 (Ctrl+D)").arg(Files.downloadFolderName)
                onClicked: filesView.downloadChosen()
            }
        }
    }

    Item {
        id: middle
        anchors.top: tools.bottom
        anchors.bottom: strips.top
        anchors.left: parent.left
        anchors.right: parent.right

        HomePane {
            id: homePane
            anchors.fill: parent
            visible: desk.path === "" && desk.query === "" && !filesView.troubled && !desk.busy
            browser: desk
            onOpenFolder: function(path) { desk.go(path) }
            onOpenFile: function(item) { filesView.openItem(item) }
            onUpFromTop: backArrow.forceActiveFocus(Qt.TabFocusReason)
        }

        FilePane {
            id: pane
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: panel.visible ? panel.left : parent.right
            visible: (desk.path !== "" || desk.query !== "") && !filesView.troubled
            browser: desk
            onOpenRow: function(row) { filesView.openItem(desk.files.describe(row)) }
            onUpFromTop: chips.visible ? chipRepeater.itemAt(desk.group).forceActiveFocus(Qt.TabFocusReason)
                                       : backArrow.forceActiveFocus(Qt.TabFocusReason)
            onMenuAsked: function(row, item, x, y) {
                if (row < 0) {
                    pageMenu.popup(item, x, y)
                }
                else {
                    itemMenu.initiator = pane
                    itemMenu.item = desk.files.describe(row)
                    itemMenu.popup(item, x, y)
                }
            }
        }

        DetailsPanel {
            id: panel
            anchors.top: parent.top
            anchors.topMargin: 4
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 16
            anchors.right: parent.right
            anchors.rightMargin: 20
            width: 270
            visible: filesView.showDetails
            browser: desk
            onOpenAsked: filesView.openItem(desk.files.describe(desk.files.firstSelected))
            onDownloadAsked: filesView.downloadChosen()
        }

        Column {
            anchors.centerIn: parent
            spacing: 14
            visible: wait.shown && !filesView.troubled

            BusyIndicator {
                anchors.horizontalCenter: parent.horizontalCenter
                running: wait.shown
            }

            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                text: desk.query !== "" ? qsTr("Searching") : qsTr("Opening")
                font.pixelSize: 14
                color: window.cMuted
            }

            Timer {
                id: wait
                property bool wanted: desk.busy && desk.files.count === 0
                property bool shown: false
                interval: 300
                running: wanted && !shown
                onWantedChanged: shown = false
                onTriggered: shown = true
            }
        }

        Notice {
            id: problemNotice
            anchors.centerIn: parent
            visible: filesView.troubled
            glyph: desk.problem === "no_permission" || desk.problem === "denied" ? "lock" : "warning"
            heading: desk.problemTitle
            body: desk.problemText
            action: qsTr("Try again")
            other: desk.path !== "" ? qsTr("Back to the start") : ""
            onActed: desk.refresh()
            onOtherActed: desk.go("")
        }

        Notice {
            anchors.centerIn: pane
            visible: pane.visible && !desk.busy && desk.files.count === 0
            glyph: desk.query !== "" ? "search" : desk.group > 0 ? ["folder", "videos", "pictures", "music", "documents"][desk.group] : "folder"
            heading: desk.query !== "" ? qsTr("Nothing found")
                   : desk.group > 0 ? ["", qsTr("No videos here"), qsTr("No pictures here"), qsTr("No music here"), qsTr("No documents here")][desk.group]
                   : desk.files.hiddenCount > 0 ? qsTr("Only hidden files here") : qsTr("This folder is empty")
            body: desk.query !== "" ? qsTr("No name contains \"%1\". Check the spelling, or search from the start page.").arg(desk.query)
                : desk.group > 0 || desk.files.hiddenCount > 0 ? ""
                : desk.canWrite ? qsTr("Drop files into this window to send them here.") : ""
            action: desk.group > 0 ? qsTr("Show everything") : desk.files.hiddenCount > 0 && desk.query === "" ? qsTr("Show hidden files") : ""
            onActed: desk.group > 0 ? desk.group = 0 : desk.showHidden = true
        }
    }

    Column {
        id: strips
        anchors.bottom: parent.bottom
        anchors.bottomMargin: height > 0 ? 14 : 0
        x: 20
        width: parent.width - 40
        spacing: 8

        StripCard {
            width: parent.width
            visible: Files.opener.busy
            glyph: "out"
            heading: qsTr("Opening %1").arg(Files.opener.name)
            value: Files.opener.progress
            unknown: Files.opener.progress === 0

            ActionButton {
                text: qsTr("Cancel")
                onClicked: Files.opener.cancel()
            }
        }

        StripCard {
            id: pasteStrip
            readonly property bool possible: desk.path !== "" && desk.canWrite && !Files.jobs.working
                                             && !(Files.jobs.heldMove && Files.jobs.heldFrom === desk.path)
            width: parent.width
            visible: Files.jobs.heldCount > 0 && Files.jobs.heldUuid === filesView.uuid
            glyph: Files.jobs.heldMove ? "move" : "copy"
            heading: Files.jobs.heldText
            detail: possible || Files.jobs.working ? "" : qsTr("Open the folder where it should go")

            ActionButton {
                text: qsTr("Cancel")
                onClicked: Files.jobs.letGo()
            }

            ActionButton {
                primary: true
                enabled: pasteStrip.possible
                text: Files.jobs.heldMove ? qsTr("Move here") : qsTr("Copy here")
                onClicked: filesView.paste()
            }
        }

        StripCard {
            width: parent.width
            visible: Files.jobs.working
            glyph: "refresh"
            heading: Files.jobs.text
            value: Files.jobs.progress
            unknown: Files.jobs.progress === 0

            ActionButton {
                text: qsTr("Stop")
                onClicked: Files.jobs.cancel()
            }
        }

        StripCard {
            id: transferStrip
            width: parent.width
            visible: Files.transfers.count > 0
            glyph: Files.transfers.active > 0 ? "transfers" : Files.transfers.troubled > 0 ? "warning" : "check"
            heading: Files.transfers.summary
            detail: Files.transfers.detail
            value: Files.transfers.active > 0 ? Files.transfers.progress : -1
            onTapped: transfersPopup.open()

            ActionButton {
                visible: Files.transfers.onlyShown > 0 && transferStrip.width > 520
                text: qsTr("Show in folder")
                onClicked: Files.transfers.showInFolder(Files.transfers.onlyShown)
            }

            ActionButton {
                visible: Files.transfers.onlyStuck > 0
                text: Files.transfers.onlyStuckWord
                onClicked: Files.transfers.retry(Files.transfers.onlyStuck)
            }

            IconButton {
                rest: "transparent"
                glyph: "up"
                tip: transfersPopup.opened ? "" : qsTr("Show downloads and uploads")
                onClicked: transfersPopup.open()
            }

            IconButton {
                visible: Files.transfers.active === 0 && Files.transfers.troubled === 0
                glyph: "close"
                tip: qsTr("Close")
                onClicked: Files.transfers.clearFinished()
            }
        }
    }

    TransfersPopup {
        id: transfersPopup
        x: parent.width - width - 20
        y: strips.y + transferStrip.y - height - 8
    }

    Toast {
        id: toast
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: strips.top
        anchors.bottomMargin: 14
        z: 20
    }

    DropArea {
        id: dropArea
        anchors.fill: parent
        z: 60
        readonly property bool wanted: desk.canWrite && !filesView.troubled && filesView.sendTo().path !== ""
        onEntered: function(drag) {
            drag.accepted = drag.hasUrls && wanted
        }
        onDropped: function(drop) {
            if (desk.send(drop.urls, filesView.sendTo().path) > 0) {
                drop.acceptProposedAction()
            }
        }

        Rectangle {
            anchors.fill: parent
            anchors.margins: 12
            visible: dropArea.containsDrag && dropArea.wanted
            radius: 22
            color: "#fa101010"
            border.width: 2
            border.color: window.cLight

            Notice {
                anchors.centerIn: parent
                glyph: "upload"
                heading: qsTr("Drop to send to %1").arg(filesView.sendTo().name)
                body: desk.path === "" ? qsTr("On %1").arg(desk.pcName) : ""
            }
        }
    }

    FilesMenu {
        id: pageMenu
        initiator: moreButton

        MenuRow {
            glyph: "upload"
            text: qsTr("Send files here")
            visible: desk.canWrite && desk.path !== "" && pickers.item !== null
            onTriggered: pickers.item.askFiles()
        }
        MenuRow {
            glyph: "folder"
            text: qsTr("Send a folder here")
            visible: desk.canWrite && desk.path !== "" && folderPickers.item !== null
            onTriggered: folderPickers.item.askFolder()
        }
        MenuRow {
            glyph: "newfolder"
            text: qsTr("New folder")
            keys: "Ctrl+Shift+N"
            visible: desk.canWrite && desk.path !== ""
            onTriggered: filesView.makeFolder()
        }
        MenuRow {
            glyph: "check"
            text: qsTr("Select all")
            keys: "Ctrl+A"
            visible: desk.files.count > 0
            onTriggered: desk.files.selectAll()
        }
        MenuLine {
            visible: desk.path !== ""
        }
        MenuRow {
            glyph: "pin"
            text: desk.pinned ? qsTr("Remove pin from the start page") : qsTr("Pin to the start page")
            visible: desk.path !== ""
            onTriggered: desk.setPinned(desk.path, !desk.pinned)
        }
        MenuRow {
            glyph: "pc"
            text: qsTr("Open on %1").arg(desk.pcName)
            visible: desk.canOpen && desk.path !== ""
            onTriggered: desk.openOnPc(desk.path)
        }
        MenuRow {
            glyph: "refresh"
            text: qsTr("Refresh")
            keys: "F5"
            onTriggered: desk.refresh()
        }
        MenuLine {}
        MenuRow {
            glyph: "eye"
            text: qsTr("Hidden files")
            ticked: desk.showHidden
            keys: "Ctrl+H"
            onTriggered: desk.showHidden = !desk.showHidden
        }
        MenuRow {
            glyph: "download"
            text: qsTr("Download folder: %1").arg(Files.downloadFolderName)
            visible: folderPickers.item !== null
            onTriggered: folderPickers.item.askAlways()
        }
        MenuRow {
            glyph: "panel"
            text: qsTr("Details at the side")
            ticked: filesView.details
            visible: filesView.width >= 1080
            onTriggered: {
                filesView.details = !filesView.details
                Files.setSetting("details", filesView.details)
            }
        }
    }

    FilesMenu {
        id: itemMenu
        property var item: ({})
        readonly property int count_: desk.files.selectedCount
        readonly property bool single: count_ === 1

        MenuRow {
            glyph: itemMenu.item.isFolder ? "folder" : "out"
            text: qsTr("Open")
            keys: qsTr("Enter")
            visible: itemMenu.single
            onTriggered: filesView.openItem(itemMenu.item)
        }
        MenuRow {
            glyph: "play"
            text: qsTr("Open with another program")
            visible: itemMenu.single && !itemMenu.item.isFolder && !itemMenu.item.starts && itemMenu.item.way >= 1 && itemMenu.item.way <= 4
            onTriggered: filesView.openOutside(itemMenu.item)
        }
        MenuRow {
            glyph: "pc"
            text: qsTr("Open on %1").arg(desk.pcName)
            visible: itemMenu.single && desk.canOpen
            onTriggered: desk.openOnPc(itemMenu.item.path)
        }
        MenuRow {
            glyph: "folder"
            text: qsTr("Go to its folder")
            visible: itemMenu.single && (itemMenu.item.where || "") !== ""
            onTriggered: desk.go(itemMenu.item.where)
        }
        MenuLine {
            visible: itemMenu.single
        }
        MenuRow {
            glyph: "download"
            text: qsTr("Download")
            keys: "Ctrl+D"
            onTriggered: filesView.downloadChosen()
        }
        MenuRow {
            glyph: "folder"
            text: qsTr("Download to")
            visible: folderPickers.item !== null
            onTriggered: folderPickers.item.askTarget()
        }
        MenuLine {
            visible: desk.canWrite
        }
        MenuRow {
            glyph: "copy"
            text: qsTr("Copy")
            keys: "Ctrl+C"
            visible: desk.canWrite
            onTriggered: filesView.hold(false)
        }
        MenuRow {
            glyph: "move"
            text: qsTr("Move")
            keys: "Ctrl+X"
            visible: desk.canWrite
            onTriggered: filesView.hold(true)
        }
        MenuRow {
            glyph: "pen"
            text: qsTr("Rename")
            keys: "F2"
            visible: desk.canWrite && itemMenu.single
            onTriggered: filesView.renameChosen()
        }
        MenuRow {
            glyph: "trash"
            text: qsTr("Delete")
            keys: qsTr("Del")
            visible: desk.canWrite
            onTriggered: filesView.removeChosen()
        }
        MenuLine {
            visible: itemMenu.single
        }
        MenuRow {
            glyph: "pin"
            text: qsTr("Pin to the start page")
            visible: itemMenu.single && itemMenu.item.isFolder === true
            onTriggered: desk.setPinned(itemMenu.item.path, true)
        }
        MenuRow {
            glyph: "copy"
            text: qsTr("Copy location")
            visible: itemMenu.single
            onTriggered: {
                Files.copyText(itemMenu.item.path)
                toast.say(qsTr("Copied"))
            }
        }
    }

    AskDialog {
        id: askDialog
    }

    NameDialog {
        id: nameDialog
    }

    Loader {
        id: pickers
        source: "Pickers.qml"

        Connections {
            target: pickers.item
            function onFiles(urls) { desk.send(urls, "") }
        }
    }

    Loader {
        id: folderPickers
        source: "FolderPickers.qml"

        Connections {
            target: folderPickers.item
            function onFolder(url) { desk.send([url], "") }
            function onTarget(url) { desk.download(url) }
            function onAlways(url) { Files.setDownloadFolder(url) }
        }
    }
}
