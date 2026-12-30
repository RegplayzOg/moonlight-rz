import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import ".."

NavigableDialog {
    id: askDialog

    property string heading
    property string body
    property string yes
    property string other: ""
    property string no: qsTr("Cancel")
    property bool careful: false
    property var yesDone: null
    property var otherDone: null

    function ask(options) {
        heading = options.heading
        body = options.body || ""
        yes = options.yes || ""
        other = options.other || ""
        no = options.no || qsTr("Cancel")
        careful = options.careful === true
        yesDone = options.onYes || null
        otherDone = options.onOther || null
        open()
    }

    padding: 24
    topPadding: 24
    width: Math.min(440, window.width - 40)

    onOpened: (yesButton.visible && !careful ? yesButton : noButton).forceActiveFocus(Qt.TabFocusReason)

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        Label {
            Layout.fillWidth: true
            text: askDialog.heading
            font.pixelSize: 18
            font.weight: Font.DemiBold
            color: window.cText
            wrapMode: Text.Wrap
            maximumLineCount: 4
            elide: Text.ElideRight
        }

        Label {
            Layout.fillWidth: true
            visible: text !== ""
            text: askDialog.body
            font.pixelSize: 14
            lineHeight: 1.25
            color: window.cMuted
            wrapMode: Text.Wrap
        }

        Flow {
            Layout.fillWidth: true
            Layout.topMargin: 12
            layoutDirection: Qt.RightToLeft
            spacing: 10

            ActionButton {
                id: yesButton
                visible: askDialog.yes !== ""
                primary: true
                text: askDialog.yes
                onClicked: {
                    var then = askDialog.yesDone
                    askDialog.close()
                    if (then) {
                        then()
                    }
                }
            }

            ActionButton {
                visible: askDialog.other !== ""
                text: askDialog.other
                onClicked: {
                    var then = askDialog.otherDone
                    askDialog.close()
                    if (then) {
                        then()
                    }
                }
            }

            ActionButton {
                id: noButton
                text: askDialog.no
                onClicked: askDialog.close()
            }
        }
    }
}
