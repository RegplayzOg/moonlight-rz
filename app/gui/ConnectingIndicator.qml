import QtQuick 2.9
import QtQuick.Controls 2.2

Column {
    property alias text: indicatorLabel.text
    property bool spinning: true

    anchors.centerIn: parent
    anchors.verticalCenterOffset: toolBar.visible ? -toolBar.height / 2 : 0
    width: Math.max(0, parent.width - 40)
    spacing: 14

    BusyIndicator {
        anchors.horizontalCenter: parent.horizontalCenter
        width: 48
        height: 48
        opacity: parent.spinning ? 1 : 0
        running: parent.visible && parent.spinning
    }

    Label {
        id: indicatorLabel
        width: parent.width
        font.family: dotFont.name
        font.pixelSize: 20
        font.capitalization: Font.AllUppercase
        font.letterSpacing: 1.5
        color: window.cText
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
    }
}
