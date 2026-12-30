import QtQuick 2.9
import QtQuick.Controls 2.2

NavigableMenuItem {
    property string detail
    property bool chosen: false
    property bool available: true

    id: routeItem
    enabled: visible && available
    focusPolicy: enabled ? Qt.TabFocus : Qt.NoFocus
    implicitHeight: 38

    contentItem: Item {
        implicitWidth: routeText.x + routeText.implicitWidth + 24 + routeDetail.implicitWidth

        Rectangle {
            width: 8
            height: 8
            radius: 4
            anchors.verticalCenter: parent.verticalCenter
            visible: routeItem.chosen
            color: window.cLight
        }

        Label {
            id: routeText
            x: 20
            anchors.verticalCenter: parent.verticalCenter
            text: routeItem.text
            font.pixelSize: 14
            color: routeItem.enabled ? window.cText : window.cMuted
        }

        Label {
            id: routeDetail
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: routeItem.detail
            font.pixelSize: 13
            color: window.cMuted
        }
    }
}
