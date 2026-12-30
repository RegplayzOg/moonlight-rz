import QtQuick 2.9
import QtQuick.Controls 2.5

Switch {
    property string note

    id: row
    width: parent.width
    hoverEnabled: true
    topPadding: 13
    bottomPadding: 13
    leftPadding: 0
    rightPadding: 64

    contentItem: SettingText {
        title: row.text
        note: row.note
        active: row.enabled
    }

    indicator: Rectangle {
        x: row.width - width
        y: (row.height - height) / 2
        implicitWidth: 40
        implicitHeight: 22
        radius: 11
        opacity: row.enabled ? 1.0 : 0.4
        color: row.checked ? window.cLight : window.cTrack
        Behavior on color { ColorAnimation { duration: 120 } }

        Rectangle {
            x: 3 + row.visualPosition * (parent.width - width - 6)
            anchors.verticalCenter: parent.verticalCenter
            width: 16
            height: 16
            radius: 8
            color: row.checked ? "#111111" : window.cMuted
            Behavior on x { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
        }

        Rectangle {
            anchors.fill: parent
            anchors.margins: -4
            radius: 15
            color: "transparent"
            border.width: 2
            border.color: window.cLight
            visible: row.visualFocus
        }
    }

    background: Item {
        Rectangle {
            anchors.fill: parent
            anchors.leftMargin: -12
            anchors.rightMargin: -12
            anchors.topMargin: 1
            radius: 10
            color: window.cCard
            visible: row.enabled && row.hovered
        }

        Rectangle {
            width: parent.width
            height: 1
            color: window.cLine
            visible: row.y > 0
        }
    }
}
