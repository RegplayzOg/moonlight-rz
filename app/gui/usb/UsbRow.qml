import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Layouts

import ".."
import "../files"

Rectangle {
    id: usbRow

    property string port
    property string name
    property string detail
    property string glyph: "usb"
    property string stateText
    property bool active: false
    property bool busy: false
    property string action
    property string actionText
    property bool canAlways: false
    property bool always: false
    property string hint
    property string problem
    property string offer

    signal acted(string action)
    signal offered()
    signal alwaysChosen(bool on)

    function focusAction() {
        if (mainButton.visible) {
            mainButton.forceActiveFocus(Qt.TabFocusReason)
            return true
        }
        return false
    }

    implicitHeight: content.implicitHeight + 32
    radius: 18
    color: window.cCard

    ColumnLayout {
        id: content
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 16
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            spacing: 14

            Rectangle {
                Layout.preferredWidth: 46
                Layout.preferredHeight: 46
                radius: 14
                color: usbRow.active ? window.cLight : window.cRaised
                Behavior on color { ColorAnimation { duration: 180 } }

                IconImage {
                    anchors.centerIn: parent
                    width: 24
                    height: 24
                    source: "qrc:/res/files/" + usbRow.glyph + ".svg"
                    color: usbRow.active ? window.cBase : window.cText
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3

                Label {
                    Layout.fillWidth: true
                    text: usbRow.name
                    textFormat: Text.PlainText
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                    color: window.cText
                    elide: Text.ElideRight
                }

                Label {
                    Layout.fillWidth: true
                    text: usbRow.detail
                    textFormat: Text.PlainText
                    font.pixelSize: 13
                    color: window.cMuted
                    elide: Text.ElideRight
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    StatusMark {
                        Layout.preferredWidth: 10
                        Layout.preferredHeight: 10
                        status: usbRow.busy ? "searching" : usbRow.active ? "ready" : "off"
                    }

                    Label {
                        Layout.fillWidth: true
                        text: usbRow.stateText
                        textFormat: Text.PlainText
                        font.pixelSize: 13
                        color: usbRow.active ? window.cText : window.cMuted
                        elide: Text.ElideRight
                    }
                }
            }

            ActionButton {
                id: mainButton
                Layout.alignment: Qt.AlignVCenter
                visible: usbRow.actionText !== ""
                primary: usbRow.action === "use"
                opacity: usbRow.action === "" ? 0.4 : 1
                text: usbRow.actionText
                Accessible.description: usbRow.name
                onClicked: {
                    if (usbRow.action !== "") {
                        usbRow.acted(usbRow.action)
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 12
            spacing: 14
            visible: usbRow.problem !== "" || usbRow.hint !== ""

            Label {
                Layout.fillWidth: true
                text: usbRow.problem !== "" ? usbRow.problem : usbRow.hint
                textFormat: Text.PlainText
                font.pixelSize: 13
                lineHeight: 1.25
                color: usbRow.problem !== "" ? window.cWarn : window.cMuted
                wrapMode: Text.Wrap
            }

            ActionButton {
                Layout.alignment: Qt.AlignBottom
                visible: usbRow.offer !== ""
                text: usbRow.offer
                onClicked: usbRow.offered()
            }
        }

        SettingSwitch {
            Layout.fillWidth: true
            Layout.topMargin: 14
            Layout.bottomMargin: -8
            visible: usbRow.canAlways
            text: qsTr("Always use on this PC")
            note: qsTr("Goes to the PC by itself when you plug it in.")
            checked: usbRow.always
            onToggled: {
                usbRow.alwaysChosen(checked)
                checked = Qt.binding(function() { return usbRow.always })
            }
        }
    }
}
