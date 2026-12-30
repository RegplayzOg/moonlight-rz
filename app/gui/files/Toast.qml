import QtQuick
import QtQuick.Controls

Rectangle {
    id: toast

    function say(text) {
        toastLabel.text = text
        shown = true
        hideLater.restart()
    }

    property bool shown: false

    width: Math.min(toastLabel.implicitWidth + 36, parent.width - 40)
    height: 40
    radius: 20
    color: window.cLight
    opacity: shown ? 1 : 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: 160 } }

    Label {
        id: toastLabel
        anchors.centerIn: parent
        width: Math.min(implicitWidth, toast.width - 36)
        font.pixelSize: 14
        font.weight: Font.DemiBold
        color: window.cBase
        elide: Text.ElideMiddle
    }

    Timer {
        id: hideLater
        interval: 2600
        onTriggered: toast.shown = false
    }
}
