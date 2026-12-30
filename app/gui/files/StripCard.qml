import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Layouts

Rectangle {
    id: stripCard

    property string glyph
    property string heading
    property string detail: ""
    property real value: -1
    property bool unknown: false
    default property alias buttons: buttonRow.data

    signal tapped()

    implicitHeight: 56
    radius: 14
    color: window.cRaised

    MouseArea {
        anchors.fill: parent
        onClicked: stripCard.tapped()
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 10
        spacing: 14

        IconImage {
            Layout.preferredWidth: 20
            Layout.preferredHeight: 20
            source: "qrc:/res/files/" + stripCard.glyph + ".svg"
            color: window.cText
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Label {
                    Layout.maximumWidth: Math.ceil(implicitWidth) + 1
                    Layout.fillWidth: true
                    text: stripCard.heading
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    color: window.cText
                    elide: Text.ElideMiddle
                }

                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: Math.min(implicitWidth, 120)
                    text: stripCard.detail
                    font.pixelSize: 13
                    color: window.cMuted
                    elide: Text.ElideRight
                }
            }

            ProgressLine {
                Layout.fillWidth: true
                Layout.topMargin: 3
                visible: stripCard.value >= 0 || stripCard.unknown
                value: stripCard.value
                unknown: stripCard.unknown
            }
        }

        Row {
            id: buttonRow
            spacing: 6
        }
    }
}
