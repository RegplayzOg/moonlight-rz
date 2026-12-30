import QtQuick
import QtQuick.Controls.impl

import Files

Rectangle {
    id: coverArt

    property bool pressable: false

    color: picture.status === Image.Ready ? "transparent" : window.cRaised
    radius: Math.max(6, width * 0.06)
    clip: true

    IconImage {
        anchors.centerIn: parent
        width: parent.width * 0.4
        height: width
        sourceSize.width: 96
        sourceSize.height: 96
        source: "qrc:/res/files/music.svg"
        color: window.cActive
        visible: picture.status !== Image.Ready
    }

    Image {
        id: picture
        anchors.fill: parent
        source: Files.player.cover
        sourceSize.width: 640
        sourceSize.height: 640
        cache: false
        fillMode: Image.PreserveAspectCrop
        visible: status === Image.Ready
    }
}
