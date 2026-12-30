import QtQuick
import QtQuick.Controls.impl

IconImage {
    property string glyph

    anchors.verticalCenter: parent ? parent.verticalCenter : undefined
    width: 18
    height: 18
    source: "qrc:/res/files/" + glyph + ".svg"
    color: window.cText
}
