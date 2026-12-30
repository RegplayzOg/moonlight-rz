import QtQuick 2.9
import QtQuick.Controls 2.5

AbstractButton {
    property bool solid: false
    property bool arrow: false
    property color accent: solid ? window.cText : window.cMuted
    property color litAccent: window.cText
    property bool lit: hovered || activeFocus
    property int hitMargin: 0

    id: pillButton
    focusPolicy: Qt.TabFocus
    topInset: hitMargin
    bottomInset: hitMargin
    leftInset: hitMargin
    rightInset: hitMargin
    leftPadding: hitMargin + (solid ? 18 : 8)
    rightPadding: hitMargin + (solid ? 18 : 8)
    implicitWidth: pillLabel.implicitWidth + leftPadding + rightPadding
    implicitHeight: (solid ? 38 : 26) + 2 * hitMargin
    opacity: enabled ? 1.0 : 0.4

    contentItem: Label {
        id: pillLabel
        text: pillButton.text
        font.pixelSize: 13
        font.weight: pillButton.solid ? Font.DemiBold : Font.Normal
        color: pillButton.lit ? pillButton.litAccent : pillButton.accent
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        rightPadding: pillButton.arrow ? 18 : 0

        Image {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.verticalCenterOffset: 1
            visible: pillButton.arrow
            source: "qrc:/res/chevron.svg"
            sourceSize {
                width: 14
                height: 14
            }
        }
    }

    background: Rectangle {
        radius: pillButton.solid ? 12 : 8
        color: pillButton.pressed || pillButton.hovered ? window.cTrack
             : pillButton.solid ? window.cRaised : "transparent"
        border.width: pillButton.activeFocus ? 2 : 0
        border.color: window.cLight
        Behavior on color { ColorAnimation { duration: 160 } }
    }

    Keys.onReturnPressed: {
        clicked()
    }

    Keys.onEnterPressed: {
        clicked()
    }
}
