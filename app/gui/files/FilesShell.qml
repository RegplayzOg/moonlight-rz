import QtQuick
import QtQuick.Controls

import Files

Item {
    id: filesShell

    property bool letGo: false

    implicitHeight: bar.wanted ? bar.implicitHeight : 0
    visible: implicitHeight > 0

    function holdsQuit() {
        if (letGo || Files.transfers.active === 0) {
            return false
        }
        quitDialog.ask({
            heading: qsTr("Files are still being copied"),
            body: qsTr("You can continue downloads the next time you open rzgc. Files you are sending stop."),
            yes: qsTr("Quit anyway"),
            no: qsTr("Keep going"),
            onYes: function() {
                filesShell.letGo = true
                Qt.quit()
            }
        })
        return true
    }

    MusicBar {
        id: bar
        anchors.fill: parent
        onOpened: stackView.push("MusicView.qml", { uuid: player.uuid })
    }

    AskDialog {
        id: quitDialog
    }
}
