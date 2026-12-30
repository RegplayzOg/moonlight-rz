import QtQuick
import QtQuick.Controls

ToolButton {
    id: iconButton

    property string glyph
    property string tip
    property bool on: false
    property int side: 38
    property int glyphSide: 21
    property color tint: on ? window.cBase : window.cText
    property color rest: "transparent"

    implicitWidth: side
    implicitHeight: side
    focusPolicy: Qt.TabFocus
    activeFocusOnTab: true
    padding: 0
    icon.source: "qrc:/res/files/" + glyph + ".svg"
    icon.width: glyphSide
    icon.height: glyphSide
    icon.color: tint
    opacity: enabled ? 1 : 0.32

    Accessible.name: tip

    background: Rectangle {
        radius: Math.min(12, iconButton.side / 3)
        color: iconButton.on ? window.cLight
             : iconButton.pressed ? window.cTrack
             : iconButton.hovered || iconButton.activeFocus ? window.cRaised : iconButton.rest
        border.width: iconButton.visualFocus ? 2 : 0
        border.color: window.cLight
        Behavior on color { ColorAnimation { duration: 120 } }
    }

    ToolTip.delay: 500
    ToolTip.timeout: 4000
    ToolTip.visible: (hovered || visualFocus) && tip !== ""
    ToolTip.text: tip

    Keys.onReturnPressed: clicked()
    Keys.onEnterPressed: clicked()
}
