import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import Usb

import ".."
import "../files"

FocusScope {
    id: usbView

    property string uuid

    objectName: qsTr("USB devices")
    focus: true

    UsbDesk {
        id: desk
        uuid: usbView.uuid
    }

    StackView.onActivated: settle()

    onActiveFocusChanged: if (activeFocus) settle()

    Component.onCompleted: Usb.access.allowed.connect(desk.retry)

    Component.onDestruction: Usb.access.allowed.disconnect(desk.retry)

    function settle() {
        if (desk.blocked) {
            blockedNotice.focusAction()
            return
        }
        if (accessCard.visible) {
            (copyButton.visible ? copyButton : allowButton).forceActiveFocus(Qt.TabFocusReason)
            return
        }
        for (var i = 0; i < rows.count; i++) {
            if (rows.itemAt(i) && rows.itemAt(i).focusAction()) {
                return
            }
        }
        if (othersButton.visible) {
            othersButton.forceActiveFocus(Qt.TabFocusReason)
        }
    }

    function holds(item) {
        for (var one = item; one; one = one.parent) {
            if (one === content) {
                return true
            }
        }
        return false
    }

    function reveal(item) {
        var top = item.mapToItem(content, 0, 0).y
        if (top < flick.contentY + 24) {
            flick.contentY = Math.max(0, top - 60)
        }
        else if (top + item.height > flick.contentY + flick.height - 24) {
            flick.contentY = Math.max(0, Math.min(content.height + 48 - flick.height, top + item.height - flick.height + 60))
        }
    }

    function move(event, forward) {
        var from = window.activeFocusItem
        var to = from ? from.nextItemInFocusChain(forward) : null
        if (to && holds(to)) {
            to.forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason)
            reveal(to)
        }
        else {
            event.accepted = forward
        }
    }

    function act(port, name, action) {
        if (action === "use") {
            desk.use(port)
        }
        else if (action === "allow") {
            desk.allow(port)
        }
        else if (action === "giveBack") {
            desk.giveBack(port, false)
        }
    }

    Keys.onDownPressed: function(event) { move(event, true) }
    Keys.onUpPressed: function(event) { move(event, false) }

    Notice {
        id: blockedNotice
        anchors.centerIn: parent
        anchors.verticalCenterOffset: -32
        visible: desk.blocked
        glyph: "usb"
        heading: desk.stateTitle
        body: desk.stateText
        action: qsTr("Try again")
        onActed: desk.retry()
    }

    Notice {
        anchors.centerIn: parent
        anchors.verticalCenterOffset: -32
        visible: !desk.blocked && desk.looked && desk.count === 0 && desk.others === 0
        glyph: "usb"
        heading: qsTr("Nothing is plugged in")
        body: qsTr("Plug a USB stick or a phone into this laptop. It shows up here, and you choose if %1 gets it.").arg(desk.pcName)
    }

    Timer {
        id: settleLater
        interval: 0
        onTriggered: {
            var item = window.activeFocusItem
            if (usbView.activeFocus && (!item || !item.visible || !usbView.holds(item))) {
                usbView.settle()
            }
        }
    }

    Connections {
        target: desk
        function onChanged() { settleLater.restart() }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        visible: !desk.blocked && (desk.count > 0 || desk.others > 0)
        contentWidth: width
        contentHeight: content.height + 48
        boundsBehavior: Flickable.StopAtBounds
        clip: true

        ScrollBar.vertical: ScrollBar {}

        Column {
            id: content
            x: Math.round((flick.width - width) / 2)
            y: 16
            width: Math.min(720, flick.width - 48)
            spacing: 12

            Label {
                width: parent.width
                bottomPadding: 6
                text: qsTr("Choose what shows up in Windows on %1, as if it was plugged in there.").arg(desk.pcName)
                textFormat: Text.PlainText
                font.pixelSize: 14
                lineHeight: 1.25
                color: window.cMuted
                wrapMode: Text.Wrap
            }

            Rectangle {
                id: accessCard
                width: parent.width
                height: accessContent.implicitHeight + 32
                visible: desk.needsAccess
                radius: 18
                color: window.cRaised

                ColumnLayout {
                    id: accessContent
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 16
                    spacing: 6

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Let apps use USB sticks and phones")
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                        color: window.cText
                        wrapMode: Text.Wrap
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Your laptop asks for your password once. From then on, apps you run can read and write any USB stick, USB disk or phone you plug in. Keyboards, mice and webcams are not included.")
                        font.pixelSize: 13
                        lineHeight: 1.25
                        color: window.cMuted
                        wrapMode: Text.Wrap
                    }

                    Label {
                        Layout.fillWidth: true
                        visible: text !== ""
                        text: Usb.access.problem
                        font.pixelSize: 13
                        lineHeight: 1.25
                        color: window.cWarn
                        wrapMode: Text.Wrap
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.topMargin: 6
                        Layout.preferredHeight: commandText.height + 24
                        visible: commandText.text !== ""
                        radius: 12
                        color: window.cBase

                        TextEdit {
                            id: commandText
                            x: 14
                            y: 12
                            width: parent.width - 28
                            text: Usb.access.byHand
                            textFormat: TextEdit.PlainText
                            readOnly: true
                            activeFocusOnPress: true
                            selectByMouse: true
                            selectByKeyboard: true
                            wrapMode: TextEdit.WrapAtWordBoundaryOrAnywhere
                            font.family: "monospace"
                            font.pixelSize: 13
                            color: window.cText
                            selectionColor: "#5c5c5c"
                            selectedTextColor: window.cText
                            Accessible.name: qsTr("Command to run in a terminal")
                            Keys.onTabPressed: copyButton.forceActiveFocus(Qt.TabFocusReason)

                            HoverHandler { cursorShape: Qt.IBeamCursor }
                        }
                    }

                    Flow {
                        Layout.fillWidth: true
                        Layout.topMargin: 8
                        spacing: 10

                        ActionButton {
                            id: copyButton
                            visible: commandText.text !== ""
                            primary: true
                            text: copiedTimer.running ? qsTr("Copied") : qsTr("Copy command")
                            onClicked: {
                                commandText.selectAll()
                                commandText.copy()
                                commandText.deselect()
                                copiedTimer.restart()
                            }
                            onVisibleChanged: {
                                if (visible && allowButton.activeFocus) {
                                    forceActiveFocus(Qt.TabFocusReason)
                                    revealLater.restart()
                                }
                            }
                        }

                        ActionButton {
                            id: allowButton
                            primary: !copyButton.visible
                            opacity: Usb.access.busy ? 0.4 : 1
                            text: Usb.access.asking ? qsTr("Waiting for your password...") : copyButton.visible ? qsTr("Try again") : qsTr("Allow")
                            onClicked: Usb.access.allow()
                        }
                    }

                    Timer {
                        id: copiedTimer
                        interval: 2000
                    }

                    Timer {
                        id: revealLater
                        interval: 50
                        onTriggered: if (copyButton.activeFocus) usbView.reveal(copyButton)
                    }
                }
            }

            Label {
                width: parent.width
                visible: desk.count === 0
                topPadding: 20
                bottomPadding: 12
                text: qsTr("No USB stick or phone is plugged in.")
                font.pixelSize: 15
                color: window.cText
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
            }

            Repeater {
                id: rows
                model: desk

                UsbRow {
                    width: content.width
                    port: model.port
                    name: model.name
                    detail: model.detail
                    glyph: model.glyph
                    stateText: model.stateText
                    active: model.active
                    busy: model.busy
                    action: model.action
                    actionText: model.actionText
                    canAlways: model.canAlways
                    always: model.always
                    hint: model.hint
                    problem: model.problem
                    offer: model.offer

                    onActed: function(action) { usbView.act(port, name, action) }
                    onAlwaysChosen: function(on) { desk.setAlways(port, on) }
                    onOffered: {
                        var which = port
                        askDialog.ask({
                            heading: qsTr("Take %1 back without ejecting?").arg(name),
                            body: qsTr("Windows may still be writing to it. Files that are not fully saved can be lost or damaged."),
                            yes: qsTr("Take back anyway"),
                            careful: true,
                            onYes: function() { desk.giveBack(which, true) }
                        })
                    }
                }
            }

            ActionButton {
                id: othersButton
                visible: desk.others > 0
                glyph: desk.showOthers ? "up" : "down"
                text: desk.showOthers ? qsTr("Hide other devices") : qsTr("Other devices (%1)").arg(desk.others)
                onClicked: desk.showOthers = !desk.showOthers
            }

            Label {
                width: parent.width
                visible: desk.count > 0
                topPadding: 8
                text: qsTr("While you stream, Ctrl+Alt+Shift+U does the same for the last device you plugged in.")
                font.pixelSize: 13
                lineHeight: 1.25
                color: window.cMuted
                wrapMode: Text.Wrap
            }
        }
    }

    AskDialog {
        id: askDialog
    }
}
