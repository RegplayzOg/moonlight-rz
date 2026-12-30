import QtQuick 2.9
import QtQuick.Controls 2.2

Column {
    property alias text: indicatorLabel.text
    property bool spinning: true

    anchors.centerIn: parent
    anchors.verticalCenterOffset: toolBar.visible ? -toolBar.height / 2 : 0
    width: Math.max(0, parent.width - 40)
    spacing: 22

    StatusMark {
        anchors.horizontalCenter: parent.horizontalCenter
        width: 44
        height: 44
        opacity: parent.spinning ? 1 : 0
        status: parent.visible && parent.spinning ? "searching" : "off"
    }

    Label {
        id: indicatorLabel
        width: parent.width
        font.pixelSize: 22
        font.weight: Font.DemiBold
        color: window.cText
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
    }
}
