import QtQuick
import QtQuick.Dialogs

Item {
    id: folderPickers

    signal folder(url url)
    signal target(url url)
    signal always(url url)

    function askFolder() {
        sendFolder.open()
    }

    function askTarget() {
        saveFolder.open()
    }

    function askAlways() {
        alwaysFolder.open()
    }

    FolderDialog {
        id: sendFolder
        title: qsTr("Send a folder")
        onAccepted: folderPickers.folder(selectedFolder)
    }

    FolderDialog {
        id: saveFolder
        title: qsTr("Download to")
        onAccepted: folderPickers.target(selectedFolder)
    }

    FolderDialog {
        id: alwaysFolder
        title: qsTr("Folder for downloads")
        onAccepted: folderPickers.always(selectedFolder)
    }
}
