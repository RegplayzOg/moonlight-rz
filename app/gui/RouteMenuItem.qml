import QtQuick 2.9
import QtQuick.Controls 2.2

NavigableMenuItem {
    property string detail
    property bool chosen: false
    property bool available: true
    property color accent: window.cLavender

    id: routeItem
    enabled: visible && available
    focusPolicy: enabled ? Qt.TabFocus : Qt.NoFocus
    implicitHeight: 34

    contentItem: Item {
        implicitWidth: routeText.x + routeText.implicitWidth + 24 + routeDetail.implicitWidth

        Rectangle {
            width: 8
            height: 8
            radius: 4
            anchors.verticalCenter: parent.verticalCenter
            visible: routeItem.chosen
            color: routeItem.accent
        }

        Label {
            id: routeText
            x: 20
            anchors.verticalCenter: parent.verticalCenter
            text: routeItem.text
            font.family: window.monoFamily
            font.pixelSize: 13
            color: routeItem.enabled ? window.cText : window.cMuted
        }

        Label {
            id: routeDetail
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: routeItem.detail
            font.family: window.monoFamily
            font.pixelSize: 11
            color: routeItem.enabled ? routeItem.accent : window.cMuted
        }
    }

    background: Rectangle {
        radius: 7
        color: routeItem.highlighted ? "#262a36" : "transparent"
    }
}
