import QtQuick
import QtQuick.Dialogs

Item {
    id: pickers

    signal files(var urls)

    function askFiles() {
        sendFiles.open()
    }

    FileDialog {
        id: sendFiles
        title: qsTr("Send files")
        fileMode: FileDialog.OpenFiles
        onAccepted: pickers.files(selectedFiles)
    }
}
