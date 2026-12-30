import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl

AbstractButton {
    id: homeTile

    property string glyph: ""
    property string kindIcon: ""
    property string thumb: ""
    property string detail: ""
    property real used: -1
    property bool tall: false

    signal menuAsked(real x, real y)

    focusPolicy: Qt.TabFocus
    implicitHeight: tall ? 168 : 64
    Accessible.name: text

    background: Rectangle {
        radius: 16
        color: homeTile.pressed ? window.cRaised : homeTile.hovered || homeTile.activeFocus ? window.cHover : window.cCard
        border.width: homeTile.activeFocus ? 2 : 0
        border.color: window.cLight
        Behavior on color { ColorAnimation { duration: 120 } }
    }

    contentItem: Item {
        Rectangle {
            id: badge
            visible: !homeTile.tall
            x: 14
            anchors.verticalCenter: parent.verticalCenter
            width: 38
            height: 38
            radius: 12
            color: window.cRaised

            IconImage {
                anchors.centerIn: parent
                width: 20
                height: 20
                source: homeTile.glyph === "" ? "" : "qrc:/res/files/" + homeTile.glyph + ".svg"
                color: window.cText
            }
        }

        Column {
            visible: !homeTile.tall
            anchors.left: badge.right
            anchors.leftMargin: 12
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4

            Label {
                width: parent.width
                text: homeTile.text
                font.pixelSize: 15
                font.weight: Font.DemiBold
                color: window.cText
                elide: Text.ElideRight
            }

            ProgressLine {
                width: parent.width
                visible: homeTile.used >= 0
                value: homeTile.used
                fill: window.cLight
            }

            Label {
                width: parent.width
                visible: text !== ""
                text: homeTile.detail
                font.pixelSize: 12
                color: window.cMuted
                elide: Text.ElideMiddle
            }
        }

        FileIcon {
            id: big
            visible: homeTile.tall
            x: 12
            y: 12
            width: parent.width - 24
            height: 98
            icon: homeTile.kindIcon === "" ? "file" : homeTile.kindIcon
            thumb: homeTile.tall ? homeTile.thumb : ""
        }

        Column {
            visible: homeTile.tall
            anchors.top: big.bottom
            anchors.topMargin: 10
            x: 14
            width: parent.width - 28
            spacing: 2

            Label {
                width: parent.width
                text: homeTile.text
                font.pixelSize: 13
                font.weight: Font.DemiBold
                color: window.cText
                elide: Text.ElideMiddle
            }

            Label {
                width: parent.width
                text: homeTile.detail
                font.pixelSize: 12
                color: window.cMuted
                elide: Text.ElideMiddle
            }
        }
    }

    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: function(point) { homeTile.menuAsked(point.position.x, point.position.y) }
    }

    Keys.onReturnPressed: clicked()
    Keys.onEnterPressed: clicked()
    Keys.onMenuPressed: menuAsked(width / 2, height / 2)
}
