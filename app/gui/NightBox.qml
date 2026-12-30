import QtQuick 2.9
import QtQuick.Controls 2.2

GroupBox {
    id: box

    background: Rectangle {
        y: box.topPadding - box.bottomPadding
        width: parent.width
        height: parent.height - box.topPadding + box.bottomPadding
        radius: 14
        color: "#ee121b38"
        border.width: 1
        border.color: window.cStroke
    }
}
