import QtQuick
import QtQuick.Controls

AbstractButton {
    id: chip

    property bool on: false

    focusPolicy: Qt.TabFocus
    leftPadding: 14
    rightPadding: 14
    implicitHeight: 34
    implicitWidth: chipLabel.implicitWidth + 28

    contentItem: Label {
        id: chipLabel
        text: chip.text
        font.pixelSize: 13
        font.weight: chip.on ? Font.DemiBold : Font.Normal
        color: chip.on ? window.cBase : chip.hovered || chip.activeFocus ? window.cText : window.cMuted
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }

    background: Rectangle {
        radius: height / 2
        color: chip.on ? window.cLight : chip.pressed || chip.hovered ? window.cRaised : window.cCard
        border.width: chip.visualFocus ? 2 : 0
        border.color: chip.on ? window.cActive : window.cLight
        Behavior on color { ColorAnimation { duration: 120 } }
    }

    Keys.onReturnPressed: clicked()
    Keys.onEnterPressed: clicked()
}
