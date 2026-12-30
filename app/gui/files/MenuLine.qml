import QtQuick
import QtQuick.Controls

MenuSeparator {
    padding: 0
    topPadding: 5
    bottomPadding: 5
    height: visible ? implicitHeight : 0

    contentItem: Rectangle {
        implicitHeight: 1
        color: window.cTrack
    }
}
