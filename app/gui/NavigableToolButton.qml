import QtQuick 2.0
import QtQuick.Controls 2.2
import QtQuick.Layouts 1.3

ToolButton {
    property string iconSource

    id: btn
    activeFocusOnTab: true

    icon.source: iconSource
    icon.width: 22
    icon.height: 22
    icon.color: window.cText

    implicitWidth: 38
    implicitHeight: 38
    Layout.preferredWidth: 38
    Layout.preferredHeight: 38

    background: Rectangle {
        radius: 12
        color: btn.pressed ? window.cTrack
             : (btn.hovered || btn.activeFocus) ? window.cRaised : "transparent"
        border.width: btn.activeFocus ? 2 : 0
        border.color: window.cLight
        Behavior on color { ColorAnimation { duration: 160 } }
    }

    scale: pressed ? 0.94 : 1.0
    Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }

    Keys.onReturnPressed: {
        clicked()
    }

    Keys.onEnterPressed: {
        clicked()
    }

    Keys.onRightPressed: {
        nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocus)
    }

    Keys.onLeftPressed: {
        nextItemInFocusChain(false).forceActiveFocus(Qt.TabFocus)
    }
}
