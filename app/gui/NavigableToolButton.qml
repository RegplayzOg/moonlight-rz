import QtQuick 2.0
import QtQuick.Controls 2.2
import QtQuick.Layouts 1.3

ToolButton {
    property string iconSource
    property color accent: "#e7d6f5"

    id: btn
    activeFocusOnTab: true

    icon.source: iconSource
    icon.width: 18
    icon.height: 18
    icon.color: (hovered || activeFocus) ? "#0b0c10" : "#ecebf3"

    implicitWidth: 32
    implicitHeight: 28
    Layout.preferredWidth: 32
    Layout.preferredHeight: 28

    background: Rectangle {
        radius: 7
        color: btn.pressed ? Qt.darker(btn.accent, 1.15)
             : (btn.hovered || btn.activeFocus) ? btn.accent : "#1a1c24"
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
