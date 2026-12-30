import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl

AbstractButton {
    id: actionButton

    property bool primary: false
    property string glyph: ""
    property string tip: ""

    focusPolicy: Qt.TabFocus
    leftPadding: glyph !== "" ? 12 : 16
    rightPadding: text === "" ? leftPadding : 16
    implicitHeight: 38
    implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding
    opacity: enabled ? 1 : 0.4

    Accessible.name: text !== "" ? text : tip

    contentItem: Item {
        implicitWidth: row.implicitWidth
        implicitHeight: row.implicitHeight

        Row {
            id: row
            anchors.centerIn: parent
            spacing: 8

            IconImage {
                visible: actionButton.glyph !== ""
                anchors.verticalCenter: parent.verticalCenter
                width: 18
                height: 18
                source: actionButton.glyph === "" ? "" : "qrc:/res/files/" + actionButton.glyph + ".svg"
                color: actionButton.primary ? window.cBase : window.cText
            }

            Label {
                visible: actionButton.text !== ""
                anchors.verticalCenter: parent.verticalCenter
                text: actionButton.text
                font.pixelSize: 14
                font.weight: Font.DemiBold
                color: actionButton.primary ? window.cBase : window.cText
            }
        }
    }

    background: Rectangle {
        radius: 12
        color: actionButton.primary
               ? (actionButton.pressed ? "#c8c8c8" : actionButton.hovered ? "#ffffff" : window.cLight)
               : (actionButton.pressed || actionButton.hovered ? window.cTrack : window.cRaised)
        Behavior on color { ColorAnimation { duration: 120 } }

        Rectangle {
            anchors.fill: parent
            anchors.margins: -3
            radius: 15
            color: "transparent"
            border.width: actionButton.activeFocus ? 2 : 0
            border.color: window.cLight
        }
    }

    ToolTip.delay: 500
    ToolTip.timeout: 4000
    ToolTip.visible: hovered && tip !== ""
    ToolTip.text: tip

    Keys.onReturnPressed: clicked()
    Keys.onEnterPressed: clicked()
    Keys.onRightPressed: nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
    Keys.onLeftPressed: nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
}
