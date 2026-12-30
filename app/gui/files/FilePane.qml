import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl

FocusScope {
    id: filePane

    property var browser
    readonly property var files: browser.files
    readonly property bool grid: browser.grid
    readonly property var view: grid ? gridView : listView
    readonly property bool wide: width > 620
    property int current: -1
    property bool byKeys: false
    property string typed: ""

    signal openRow(int row)
    signal menuAsked(int row, var item, real x, real y)
    signal upFromTop()

    function show(row) {
        current = row
        view.positionViewAtIndex(row, grid ? GridView.Contain : ListView.Contain)
    }

    function goTo(path) {
        var row = path === "" ? -1 : files.rowOf(path)
        if (row >= 0) {
            files.pick(row, false, false)
            current = row
            view.positionViewAtIndex(row, grid ? GridView.Center : ListView.Center)
        }
        else {
            current = -1
            view.positionViewAtBeginning()
        }
    }

    function pressed(row, mouse) {
        byKeys = false
        filePane.forceActiveFocus(Qt.MouseFocusReason)
        if (mouse.button === Qt.RightButton) {
            if (!files.isSelected(row)) {
                files.pick(row, false, false)
            }
        }
        else {
            files.pick(row, mouse.modifiers & Qt.ControlModifier, mouse.modifiers & Qt.ShiftModifier)
        }
        current = row
    }

    function clickedEmpty(mouse, item) {
        filePane.forceActiveFocus(Qt.MouseFocusReason)
        files.clearSelection()
        current = -1
        if (mouse.button === Qt.RightButton) {
            menuAsked(-1, item, mouse.x, mouse.y)
        }
    }

    function step(key) {
        var across = grid ? gridView.across : 1
        var page = grid ? across * Math.max(1, Math.floor(gridView.height / gridView.cellHeight))
                        : Math.max(1, Math.floor(listView.height / 46) - 1)
        switch (key) {
        case Qt.Key_Up: return -across
        case Qt.Key_Down: return across
        case Qt.Key_Left: return grid ? -1 : 0
        case Qt.Key_Right: return grid ? 1 : 0
        case Qt.Key_PageUp: return -page
        case Qt.Key_PageDown: return page
        case Qt.Key_Home: return -1e6
        case Qt.Key_End: return 1e6
        default: return 0
        }
    }

    onActiveFocusChanged: {
        if (activeFocus && byKeys && current < 0 && files.count > 0) {
            files.pick(0, false, false)
            show(0)
        }
    }

    Keys.onPressed: function(event) {
        var by = step(event.key)
        if (by !== 0 && !(event.modifiers & Qt.AltModifier)) {
            event.accepted = true
            if (files.count === 0) {
                if (event.key === Qt.Key_Up) {
                    upFromTop()
                }
                return
            }
            byKeys = true
            var to
            if (current < 0) {
                to = by === 1e6 ? files.count - 1 : 0
            }
            else if (by < 0 && by > -1e6 && current + by < 0) {
                if (event.key === Qt.Key_Up) {
                    upFromTop()
                    return
                }
                to = 0
            }
            else {
                to = Math.max(0, Math.min(files.count - 1, current + by))
            }
            if (event.modifiers & Qt.ShiftModifier) {
                files.pick(to, false, true)
            }
            else if (!(event.modifiers & Qt.ControlModifier)) {
                files.pick(to, false, false)
            }
            show(to)
            return
        }
        if (event.key === Qt.Key_Space && typed === "") {
            event.accepted = true
            if (current >= 0) {
                byKeys = true
                files.pick(current, true, false)
            }
            return
        }
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            event.accepted = true
            if (current >= 0) {
                openRow(current)
            }
            return
        }
        if (event.key === Qt.Key_Menu) {
            event.accepted = true
            var item = current >= 0 ? view.itemAtIndex(current) : null
            if (item) {
                if (!files.isSelected(current)) {
                    files.pick(current, false, false)
                }
                menuAsked(current, item, Math.min(120, item.width / 2), item.height / 2)
            }
            else {
                menuAsked(-1, filePane, 40, 20)
            }
            return
        }
        if (event.text.length === 1 && event.text > " " && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier))) {
            typed += event.text
            typedLater.restart()
            var row = files.findFrom(typed.length > 1 ? current : current + 1, typed)
            if (row >= 0) {
                byKeys = true
                files.pick(row, false, false)
                show(row)
            }
            event.accepted = true
        }
    }

    Timer {
        id: typedLater
        interval: 900
        onTriggered: filePane.typed = ""
    }

    Connections {
        target: filePane.files
        function onShownChanged() {
            if (filePane.current >= filePane.files.count) {
                filePane.current = -1
            }
        }
    }

    component HeadCell: AbstractButton {
        id: headCell

        property bool on: false
        property bool upward: false
        property bool atRight: false

        height: 32
        focusPolicy: Qt.NoFocus
        Accessible.name: text

        contentItem: Row {
            spacing: 4
            layoutDirection: headCell.atRight ? Qt.RightToLeft : Qt.LeftToRight

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: headCell.text
                font.pixelSize: 12
                color: headCell.on || headCell.hovered ? window.cText : window.cMuted
            }

            IconImage {
                anchors.verticalCenter: parent.verticalCenter
                visible: headCell.on
                width: 12
                height: 12
                source: headCell.upward ? "qrc:/res/files/up.svg" : "qrc:/res/files/down.svg"
                color: window.cText
            }
        }
    }

    Item {
        id: head
        visible: !filePane.grid && filePane.files.count > 0
        x: 20
        width: parent.width - 40
        height: visible ? 32 : 0

        HeadCell {
            x: 56
            text: qsTr("Name")
            on: filePane.browser.order === 0
            upward: true
            onClicked: filePane.browser.order = 0
        }

        HeadCell {
            visible: filePane.wide
            x: parent.width - 250
            width: 130
            text: qsTr("Changed")
            on: filePane.browser.order === 1 || filePane.browser.order === 2
            upward: filePane.browser.order === 2
            onClicked: filePane.browser.order = filePane.browser.order === 1 ? 2 : 1
        }

        HeadCell {
            x: parent.width - 116
            width: 100
            atRight: true
            text: qsTr("Size")
            on: filePane.browser.order === 3
            onClicked: filePane.browser.order = 3
        }
    }

    ListView {
        id: listView
        visible: !filePane.grid
        anchors.top: head.bottom
        anchors.bottom: parent.bottom
        x: 20
        width: parent.width - 40
        clip: true
        model: filePane.grid ? null : filePane.files
        reuseItems: true
        cacheBuffer: 400
        boundsBehavior: Flickable.StopAtBounds
        footer: endNote
        ScrollBar.vertical: ScrollBar {
            parent: filePane
            anchors.right: parent.right
            anchors.top: listView.top
            anchors.bottom: listView.bottom
        }

        MouseArea {
            z: -1
            parent: listView
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onClicked: function(mouse) { filePane.clickedEmpty(mouse, this) }
        }

        delegate: Item {
            id: rowItem

            required property int index
            required property string name
            required property string icon
            required property string thumb
            required property string sizeText
            required property string dateText
            required property string word
            required property string where
            required property bool selected
            required property bool faint
            required property bool cloud
            required property bool isFolder

            width: listView.width
            height: 46
            Accessible.role: Accessible.ListItem
            Accessible.name: name

            Rectangle {
                anchors.fill: parent
                anchors.topMargin: 1
                anchors.bottomMargin: 1
                radius: 10
                color: rowItem.selected ? "#303030" : rowMouse.containsMouse ? window.cCard : "transparent"
                border.width: filePane.current === rowItem.index && filePane.byKeys && filePane.activeFocus ? 1.5 : 0
                border.color: window.cActive
            }

            FileIcon {
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                width: 34
                height: 34
                icon: rowItem.icon
                thumb: rowItem.thumb
                faint: rowItem.faint
            }

            Column {
                anchors.verticalCenter: parent.verticalCenter
                x: 56
                width: parent.width - x - (filePane.wide ? 262 : 120)
                spacing: 1

                Label {
                    id: nameLabel
                    width: parent.width
                    text: rowItem.name
                    font.pixelSize: 14
                    color: rowItem.faint ? window.cMuted : window.cText
                    elide: Text.ElideMiddle
                }

                Label {
                    width: parent.width
                    visible: rowItem.where !== ""
                    text: rowItem.where
                    font.pixelSize: 11
                    color: window.cActive
                    elide: Text.ElideMiddle
                }
            }

            IconImage {
                visible: rowItem.cloud
                anchors.verticalCenter: parent.verticalCenter
                x: parent.width - (filePane.wide ? 282 : 140)
                width: 15
                height: 15
                source: "qrc:/res/files/cloud.svg"
                color: window.cActive
            }

            Label {
                visible: filePane.wide
                x: parent.width - 250
                anchors.verticalCenter: parent.verticalCenter
                text: rowItem.dateText
                font.pixelSize: 13
                color: window.cMuted
            }

            Label {
                x: parent.width - 116
                width: 100
                anchors.verticalCenter: parent.verticalCenter
                horizontalAlignment: Text.AlignRight
                text: rowItem.sizeText
                font.pixelSize: 13
                color: window.cMuted
            }

            MouseArea {
                id: rowMouse
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onPressed: function(mouse) { filePane.pressed(rowItem.index, mouse) }
                onClicked: function(mouse) {
                    if (mouse.button === Qt.RightButton) {
                        filePane.menuAsked(rowItem.index, rowItem, mouse.x, mouse.y)
                    }
                }
                onDoubleClicked: function(mouse) {
                    if (mouse.button === Qt.LeftButton) {
                        filePane.openRow(rowItem.index)
                    }
                }
                ToolTip.delay: 900
                ToolTip.visible: containsMouse && nameLabel.truncated
                ToolTip.text: rowItem.name
            }
        }
    }

    GridView {
        id: gridView

        readonly property int across: Math.max(2, Math.floor(width / 152))

        visible: filePane.grid
        anchors.fill: parent
        anchors.leftMargin: 20
        anchors.rightMargin: 20
        clip: true
        model: filePane.grid ? filePane.files : null
        cellWidth: Math.floor(width / across)
        cellHeight: Math.round(cellWidth * 0.72) + 58
        reuseItems: true
        cacheBuffer: 400
        boundsBehavior: Flickable.StopAtBounds
        footer: endNote
        ScrollBar.vertical: ScrollBar {
            parent: filePane
            anchors.right: parent.right
            anchors.top: gridView.top
            anchors.bottom: gridView.bottom
        }

        MouseArea {
            z: -1
            parent: gridView
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onClicked: function(mouse) { filePane.clickedEmpty(mouse, this) }
        }

        delegate: Item {
            id: cellItem

            required property int index
            required property string name
            required property string icon
            required property string thumb
            required property string sizeText
            required property string word
            required property bool selected
            required property bool faint
            required property bool isFolder

            width: gridView.cellWidth
            height: gridView.cellHeight
            Accessible.role: Accessible.ListItem
            Accessible.name: name

            Rectangle {
                anchors.fill: parent
                anchors.margins: 4
                radius: 14
                color: cellItem.selected ? "#303030" : cellMouse.containsMouse ? window.cCard : "transparent"
                border.width: filePane.current === cellItem.index && filePane.byKeys && filePane.activeFocus ? 1.5 : 0
                border.color: window.cActive
            }

            FileIcon {
                x: 14
                y: 14
                width: parent.width - 28
                height: parent.height - 72
                icon: cellItem.icon
                thumb: cellItem.thumb
                faint: cellItem.faint
            }

            Label {
                id: cellName
                x: 14
                y: parent.height - 52
                width: parent.width - 28
                height: 38
                text: cellItem.name
                font.pixelSize: 13
                color: cellItem.faint ? window.cMuted : window.cText
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                maximumLineCount: 2
                elide: Text.ElideRight
            }

            MouseArea {
                id: cellMouse
                anchors.fill: parent
                anchors.margins: 4
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onPressed: function(mouse) { filePane.pressed(cellItem.index, mouse) }
                onClicked: function(mouse) {
                    if (mouse.button === Qt.RightButton) {
                        filePane.menuAsked(cellItem.index, cellItem, mouse.x, mouse.y)
                    }
                }
                onDoubleClicked: function(mouse) {
                    if (mouse.button === Qt.LeftButton) {
                        filePane.openRow(cellItem.index)
                    }
                }
                ToolTip.delay: 900
                ToolTip.visible: containsMouse && cellName.truncated
                ToolTip.text: cellItem.name
            }
        }
    }

    Component {
        id: endNote

        Label {
            width: filePane.view.width
            height: implicitHeight
            topPadding: 14
            bottomPadding: 18
            horizontalAlignment: Text.AlignHCenter
            font.pixelSize: 12
            color: window.cActive
            wrapMode: Text.Wrap
            text: filePane.browser.more && filePane.files.count > 0
                  ? qsTr("Only the first %1 are shown. Search to find the others.").arg(filePane.files.total) : ""
        }
    }
}
