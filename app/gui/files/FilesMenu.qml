import QtQuick
import QtQuick.Controls

import ".."

NavigableMenu {
    id: filesMenu

    property real wide: 220

    modal: true
    dim: false
    margins: 8
    padding: 6
    implicitWidth: wide + leftPadding + rightPadding

    onAboutToShow: {
        var most = 200
        for (var i = 0; i < count; i++) {
            var item = itemAt(i)
            if (item && item.visible) {
                most = Math.max(most, item.implicitContentWidth + item.leftPadding + item.rightPadding)
            }
        }
        wide = Math.min(most, 380)
    }

    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 90 }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 70 }
    }
}
