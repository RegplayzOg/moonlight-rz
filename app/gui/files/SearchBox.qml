import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Controls.impl

Basic.TextField {
    id: searchBox

    property bool plain: false

    implicitHeight: 38
    leftPadding: plain ? 14 : 38
    rightPadding: plain ? 14 : 34
    font.pixelSize: 14
    color: window.cText
    placeholderTextColor: window.cActive
    selectionColor: window.cActive
    selectedTextColor: window.cText
    selectByMouse: true
    verticalAlignment: TextInput.AlignVCenter

    background: Rectangle {
        radius: 12
        color: searchBox.plain ? window.cBase : window.cCard
        border.width: searchBox.activeFocus ? 2 : 1
        border.color: searchBox.activeFocus ? window.cActive : window.cLine
    }

    IconImage {
        visible: !searchBox.plain
        x: 12
        anchors.verticalCenter: parent.verticalCenter
        width: 17
        height: 17
        source: "qrc:/res/files/search.svg"
        color: window.cMuted
    }

    IconButton {
        visible: !searchBox.plain && searchBox.text !== ""
        anchors.right: parent.right
        anchors.rightMargin: 4
        anchors.verticalCenter: parent.verticalCenter
        side: 28
        glyphSide: 15
        glyph: "close"
        tip: qsTr("Clear search")
        focusPolicy: Qt.NoFocus
        onClicked: searchBox.clear()
    }
}
