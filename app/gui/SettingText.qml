import QtQuick 2.9
import QtQuick.Controls 2.2

Column {
    property alias title: titleLabel.text
    property alias note: noteLabel.text
    property bool active: true

    spacing: 3

    Label {
        id: titleLabel
        width: parent.width
        font.pixelSize: 15
        color: parent.active ? window.cText : window.cMuted
        wrapMode: Text.Wrap
    }

    Label {
        id: noteLabel
        width: parent.width
        font.pixelSize: 13
        color: window.cMuted
        wrapMode: Text.Wrap
        visible: text !== ""
    }
}
