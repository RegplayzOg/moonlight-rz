import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: homePane

    property var browser
    property var tiles: []
    readonly property int columns: Math.max(2, Math.floor((width - 40 + 12) / (220 + 12)))
    readonly property real tileWidth: Math.floor((width - 40 - 12 * (columns - 1)) / columns)

    signal openFolder(string path)
    signal openFile(var item)
    signal upFromTop()

    function glyphFor(kind) {
        switch (kind) {
        case "home": return "home"
        case "desktop": return "desktop"
        case "downloads": return "download"
        case "documents": return "documents"
        case "pictures": return "pictures"
        case "videos": return "videos"
        case "music": return "music"
        case "onedrive": return "cloud"
        default: return "folder"
        }
    }

    function driveGlyph(type) {
        return type === "removable" ? "usb" : type === "network" ? "network" : type === "disc" ? "disc" : "drive"
    }

    function allTiles() {
        var found = []
        var groups = [placeGrid, driveGrid, pinGrid, recentGrid]
        for (var g = 0; g < groups.length; g++) {
            if (!groups[g].visible) {
                continue
            }
            for (var i = 0; i < groups[g].children.length; i++) {
                var tile = groups[g].children[i]
                if (tile instanceof HomeTile) {
                    found.push(tile)
                }
            }
        }
        return found
    }

    function reveal(tile) {
        var top = tile.mapToItem(content, 0, 0).y
        if (top < flick.contentY + 40) {
            flick.contentY = Math.max(0, top - 48)
        }
        else if (top + tile.height > flick.contentY + flick.height - 16) {
            flick.contentY = Math.min(Math.max(0, flick.contentHeight - flick.height), top + tile.height - flick.height + 24)
        }
    }

    function move(key) {
        var all = allTiles()
        if (all.length === 0) {
            return false
        }
        var from = -1
        for (var i = 0; i < all.length; i++) {
            if (all[i].activeFocus) {
                from = i
            }
        }
        if (from < 0) {
            all[0].forceActiveFocus(Qt.TabFocusReason)
            reveal(all[0])
            return true
        }
        var to = -1
        if (key === Qt.Key_Left || key === Qt.Key_Right) {
            to = from + (key === Qt.Key_Right ? 1 : -1)
        }
        else {
            var here = all[from].mapToItem(content, all[from].width / 2, all[from].height / 2)
            var best = 1e9
            for (var j = 0; j < all.length; j++) {
                var there = all[j].mapToItem(content, all[j].width / 2, all[j].height / 2)
                var down = (there.y - here.y) * (key === Qt.Key_Down ? 1 : -1)
                if (down < 20) {
                    continue
                }
                var cost = down * 4 + Math.abs(there.x - here.x)
                if (cost < best) {
                    best = cost
                    to = j
                }
            }
            if (to < 0 && key === Qt.Key_Up) {
                homePane.upFromTop()
                return true
            }
        }
        if (to >= 0 && to < all.length) {
            all[to].forceActiveFocus(Qt.TabFocusReason)
            reveal(all[to])
        }
        return true
    }

    Keys.onPressed: function(event) {
        if (event.modifiers === Qt.NoModifier && (event.key === Qt.Key_Left || event.key === Qt.Key_Right
                || event.key === Qt.Key_Up || event.key === Qt.Key_Down)) {
            event.accepted = move(event.key)
        }
    }

    component Heading: Label {
        topPadding: 22
        bottomPadding: 10
        font.pixelSize: 14
        font.weight: Font.DemiBold
        color: window.cMuted
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentWidth: width
        contentHeight: content.height + 24
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}

        Column {
            id: content
            x: 20
            width: flick.width - 40

            Heading {
                text: qsTr("Folders")
                topPadding: 6
                visible: placeGrid.visible
            }

            Grid {
                id: placeGrid
                visible: homePane.browser.places.length > 0
                columns: homePane.columns
                spacing: 12

                Repeater {
                    model: homePane.browser.places

                    HomeTile {
                        required property var modelData
                        width: homePane.tileWidth
                        glyph: homePane.glyphFor(modelData.kind)
                        text: modelData.name
                        onClicked: homePane.openFolder(modelData.path)
                    }
                }
            }

            Heading {
                text: qsTr("Drives")
                visible: driveGrid.visible
            }

            Grid {
                id: driveGrid
                visible: homePane.browser.drives.length > 0
                columns: Math.max(1, Math.floor(homePane.columns * 3 / 4))
                spacing: 12

                Repeater {
                    model: homePane.browser.drives

                    HomeTile {
                        required property var modelData
                        width: Math.floor((content.width - 12 * (driveGrid.columns - 1)) / driveGrid.columns)
                        implicitHeight: 84
                        glyph: homePane.driveGlyph(modelData.type)
                        text: modelData.name
                        detail: modelData.space
                        used: modelData.space === "" ? -1 : modelData.used
                        onClicked: homePane.openFolder(modelData.path)
                    }
                }
            }

            Heading {
                text: qsTr("Pinned")
                visible: pinGrid.visible
            }

            Grid {
                id: pinGrid
                visible: homePane.browser.pins.length > 0
                columns: homePane.columns
                spacing: 12

                Repeater {
                    model: homePane.browser.pins

                    HomeTile {
                        id: pinTile
                        required property var modelData
                        width: homePane.tileWidth
                        glyph: "pin"
                        text: modelData.name
                        detail: modelData.where
                        onClicked: homePane.openFolder(modelData.path)
                        onMenuAsked: function(x, y) {
                            pinMenu.initiator = pinTile
                            pinMenu.path = modelData.path
                            pinMenu.popup(pinTile, x, y)
                        }
                    }
                }
            }

            Item {
                width: parent.width
                height: recentHeading.height
                visible: recentGrid.visible

                Heading {
                    id: recentHeading
                    text: qsTr("Recently opened")
                }

                AbstractButton {
                    id: clearButton
                    Accessible.name: qsTr("Clear recently opened files")
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 6
                    focusPolicy: Qt.TabFocus
                    padding: 4
                    contentItem: Label {
                        text: qsTr("Clear")
                        font.pixelSize: 13
                        color: clearButton.hovered || clearButton.activeFocus ? window.cText : window.cMuted
                    }
                    onClicked: homePane.browser.clearRecents()
                    Keys.onReturnPressed: clicked()
                    Keys.onEnterPressed: clicked()
                }
            }

            Grid {
                id: recentGrid
                visible: homePane.browser.recents.length > 0
                columns: Math.max(2, Math.floor((content.width + 12) / (170 + 12)))
                spacing: 12

                Repeater {
                    model: homePane.browser.recents

                    HomeTile {
                        id: recentTile
                        required property var modelData
                        width: Math.floor((content.width - 12 * (recentGrid.columns - 1)) / recentGrid.columns)
                        tall: true
                        kindIcon: modelData.icon
                        thumb: modelData.thumb
                        text: modelData.name
                        detail: modelData.where
                        onClicked: homePane.openFile(modelData)
                        onMenuAsked: function(x, y) {
                            recentMenu.initiator = recentTile
                            recentMenu.file = modelData
                            recentMenu.popup(recentTile, x, y)
                        }
                    }
                }
            }
        }
    }

    FilesMenu {
        id: pinMenu
        property string path

        MenuRow {
            glyph: "folder"
            text: qsTr("Open")
            onTriggered: homePane.openFolder(pinMenu.path)
        }
        MenuRow {
            glyph: "close"
            text: qsTr("Remove pin")
            onTriggered: homePane.browser.setPinned(pinMenu.path, false)
        }
    }

    FilesMenu {
        id: recentMenu
        property var file: ({})

        MenuRow {
            glyph: "out"
            text: qsTr("Open")
            onTriggered: homePane.openFile(recentMenu.file)
        }
        MenuRow {
            glyph: "folder"
            text: qsTr("Go to its folder")
            onTriggered: homePane.openFolder(recentMenu.file.where)
        }
        MenuRow {
            glyph: "close"
            text: qsTr("Remove from this list")
            onTriggered: homePane.browser.dropRecent(recentMenu.file.path)
        }
    }
}
