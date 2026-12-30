import QtQuick 2.9
import QtQuick.Controls 2.2

Column {
    property alias title: heading.text
    readonly property alias items: rows.children
    default property alias content: rows.data

    width: parent.width
    spacing: 4

    function settle() {
        rows.forceLayout()
        forceLayout()
    }

    Label {
        id: heading
        width: parent.width
        font.pixelSize: 19
        font.weight: Font.DemiBold
        color: window.cText
        wrapMode: Text.Wrap
    }

    Column {
        id: rows
        width: parent.width
    }
}
