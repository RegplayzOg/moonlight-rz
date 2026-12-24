import QtQuick 2.9
import QtQuick.Controls 2.5

AbstractButton {
    property color accent: window.cLavender
    property bool lit: hovered || activeFocus
    property int hitMargin: 0

    id: pillButton
    focusPolicy: Qt.TabFocus
    topInset: hitMargin
    bottomInset: hitMargin
    leftInset: hitMargin
    rightInset: hitMargin
    leftPadding: hitMargin + 8
    rightPadding: hitMargin + 8
    implicitWidth: pillLabel.implicitWidth + leftPadding + rightPadding
    implicitHeight: 22 + 2 * hitMargin
    opacity: enabled ? 1.0 : 0.4

    contentItem: Label {
        id: pillLabel
        text: pillButton.text
        font.family: window.monoFamily
        font.pixelSize: 11
        color: pillButton.lit ? "#0b0c10" : pillButton.accent
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Rectangle {
        radius: 6
        color: pillButton.pressed ? Qt.darker(pillButton.accent, 1.15)
             : pillButton.lit ? pillButton.accent : window.cPillHover
        border.width: 1
        border.color: pillButton.lit ? pillButton.accent : window.cStroke
        Behavior on color { ColorAnimation { duration: 160 } }
    }

    Keys.onReturnPressed: {
        clicked()
    }

    Keys.onEnterPressed: {
        clicked()
    }
}
