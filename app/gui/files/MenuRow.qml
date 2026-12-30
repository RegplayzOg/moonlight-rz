import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl

import ".."

NavigableMenuItem {
    id: menuRow

    property string glyph: ""
    property bool ticked: false
    property string keys: ""
    property bool usable: true

    enabled: visible && usable
    leftPadding: 12
    rightPadding: 12
    indicator: null
    arrow: null

    contentItem: Item {
        implicitWidth: 34 + label.implicitWidth + (keysLabel.visible ? keysLabel.implicitWidth + 28 : 8)
        implicitHeight: 24
        opacity: menuRow.usable ? 1 : 0.4

        IconImage {
            anchors.verticalCenter: parent.verticalCenter
            width: 18
            height: 18
            visible: menuRow.glyph !== "" || menuRow.ticked
            source: menuRow.glyph === "" && !menuRow.ticked ? "" : "qrc:/res/files/" + (menuRow.ticked ? "check" : menuRow.glyph) + ".svg"
            color: window.cText
        }

        Label {
            id: label
            x: 30
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - (keysLabel.visible ? keysLabel.implicitWidth + 16 : 0)
            text: menuRow.text
            font.pixelSize: 14
            color: window.cText
            elide: Text.ElideRight
        }

        Label {
            id: keysLabel
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            visible: menuRow.keys !== ""
            text: menuRow.keys
            font.pixelSize: 12
            color: window.cActive
        }
    }
}
