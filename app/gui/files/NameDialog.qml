import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import ".."

NavigableDialog {
    id: nameDialog

    property string heading
    property string yes
    property var check: null
    property var yesDone: null
    property string first
    property bool touched: false
    readonly property string trouble: check && field.text !== first ? check(field.text) : ""

    function ask(options) {
        heading = options.heading
        yes = options.yes
        check = options.check
        yesDone = options.onYes
        first = options.keepable ? "" : options.name
        field.text = options.name
        open()
        field.forceActiveFocus()
        var dot = options.folder ? -1 : options.name.lastIndexOf(".")
        if (dot > 0) {
            field.select(0, dot)
        }
        else {
            field.selectAll()
        }
    }

    function finish() {
        if (yesButton.enabled) {
            var name = field.text.trim()
            var then = yesDone
            close()
            then(name)
        }
    }

    padding: 24
    topPadding: 24
    width: Math.min(440, window.width - 40)

    ColumnLayout {
        anchors.fill: parent
        spacing: 12

        Label {
            Layout.fillWidth: true
            text: nameDialog.heading
            font.pixelSize: 18
            font.weight: Font.DemiBold
            color: window.cText
        }

        SearchBox {
            id: field
            Layout.fillWidth: true
            plain: true
            onAccepted: nameDialog.finish()
        }

        Label {
            Layout.fillWidth: true
            Layout.preferredHeight: 18
            text: nameDialog.trouble
            font.pixelSize: 13
            color: window.cWarn
            elide: Text.ElideRight
        }

        Row {
            Layout.alignment: Qt.AlignRight
            spacing: 10

            ActionButton {
                text: qsTr("Cancel")
                onClicked: nameDialog.close()
            }

            ActionButton {
                id: yesButton
                primary: true
                enabled: field.text.trim() !== "" && nameDialog.trouble === "" && field.text !== nameDialog.first
                text: nameDialog.yes
                onClicked: nameDialog.finish()
            }
        }
    }
}
