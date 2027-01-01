import QtQuick
import QtQuick.Controls

import Usb

import "../files"

Item {
    id: usbShell

    property bool letGo: false
    property bool leaving: false
    property string clearing: ""

    function quit() {
        letGo = true
        leaving = false
        Qt.quit()
    }

    function holdsQuit() {
        if (letGo || Usb.onPcs.length === 0) {
            return false
        }
        if (leaving) {
            return true
        }
        quitDialog.ask({
            heading: Usb.onPcs.length === 1 ? qsTr("%1 is still on the PC").arg(Usb.onPcs[0]) : qsTr("USB devices are still on the PC"),
            body: qsTr("rzgc ejects safely first, then closes."),
            yes: qsTr("Give back and quit"),
            no: qsTr("Stay"),
            onYes: usbShell.leave
        })
        return true
    }

    function holdsPc(uuid, name) {
        var held = Usb.heldBy(uuid)
        if (held.length === 0) {
            return false
        }
        keepDialog.ask({
            heading: held.length === 1 ? qsTr("%1 is still on %2").arg(held[0]).arg(name) : qsTr("USB devices are still on %1").arg(name),
            body: held.length === 1 ? qsTr("Give it back first, so no files are lost. Then delete the PC.") : qsTr("Give them back first, so no files are lost. Then delete the PC."),
            yes: qsTr("Give back"),
            no: qsTr("Cancel"),
            onYes: function() { usbShell.clear(uuid) }
        })
        return true
    }

    function clear(uuid) {
        clearing = uuid
        Usb.giveBackFrom(uuid)
        lookAtPc()
    }

    function lookAtPc() {
        if (clearing === "") {
            return
        }
        var uuid = clearing
        var problem = Usb.stuck(uuid)
        if (Usb.heldBy(uuid).length === 0) {
            clearing = ""
        }
        else if (problem !== "") {
            clearing = ""
            keepDialog.ask({
                heading: qsTr("Not ejected yet"),
                body: problem,
                yes: qsTr("Try again"),
                no: qsTr("Cancel"),
                onYes: function() { usbShell.clear(uuid) }
            })
        }
    }

    function leave() {
        leaving = true
        Usb.giveAllBack(false)
        waitDialog.ask({
            heading: qsTr("Ejecting safely..."),
            body: qsTr("rzgc closes by itself when this is done."),
            no: qsTr("Stay")
        })
        look()
    }

    function look() {
        if (!leaving) {
            return
        }
        if (Usb.onPcs.length === 0) {
            quit()
            return
        }
        var problem = Usb.stuck()
        if (problem !== "") {
            leaving = false
            waitDialog.close()
            quitDialog.ask({
                heading: qsTr("Not ejected yet"),
                body: problem + " " + qsTr("If you quit anyway, files that are not fully saved can be lost or damaged."),
                yes: qsTr("Try again"),
                other: qsTr("Quit anyway"),
                no: qsTr("Stay"),
                careful: true,
                onYes: usbShell.leave,
                onOther: function() {
                    Usb.giveAllBack(true)
                    usbShell.quit()
                }
            })
        }
    }

    Connections {
        target: Usb
        function onChanged() {
            usbShell.look()
            usbShell.lookAtPc()
        }
    }

    AskDialog {
        id: quitDialog
    }

    AskDialog {
        id: keepDialog
    }

    AskDialog {
        id: waitDialog
        onClosed: usbShell.leaving = false
    }
}
