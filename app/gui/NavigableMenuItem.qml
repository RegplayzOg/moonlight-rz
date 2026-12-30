import QtQuick 2.0
import QtQuick.Controls 2.2

MenuItem {
    id: menuItem

    // Ensure focus can't be given to an invisible item
    enabled: visible
    height: visible ? implicitHeight : 0
    focusPolicy: visible ? Qt.TabFocus : Qt.NoFocus

    background: Rectangle {
        implicitWidth: 200
        implicitHeight: 38
        radius: 8
        color: menuItem.highlighted ? window.cTrack : "transparent"
    }

    onTriggered: {
        // We must close the context menu first or
        // it can steal focus from any dialogs that
        // onTriggered may spawn.
        menu.close()
    }

    Keys.onReturnPressed: {
        triggered()
    }

    Keys.onEnterPressed: {
        triggered()
    }

    Keys.onEscapePressed: {
        menu.close()
    }
}
