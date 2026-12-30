import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl

Column {
    id: notice

    property string glyph: "folder"
    property string heading
    property string body: ""
    property string action: ""
    property string other: ""

    signal acted()
    signal otherActed()

    spacing: 8
    width: Math.min(420, parent ? parent.width - 48 : 420)

    function focusAction() {
        if (actionButton.visible) {
            actionButton.forceActiveFocus(Qt.TabFocusReason)
        }
    }

    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        width: 72
        height: 72
        radius: 24
        color: window.cCard

        IconImage {
            anchors.centerIn: parent
            width: 30
            height: 30
            sourceSize.width: 30
            sourceSize.height: 30
            source: "qrc:/res/files/" + notice.glyph + ".svg"
            color: window.cMuted
        }
    }

    Label {
        width: parent.width
        topPadding: 10
        text: notice.heading
        font.pixelSize: 20
        font.weight: Font.DemiBold
        color: window.cText
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
    }

    Label {
        width: parent.width
        visible: text !== ""
        text: notice.body
        font.pixelSize: 14
        lineHeight: 1.25
        color: window.cMuted
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
    }

    Row {
        anchors.horizontalCenter: parent.horizontalCenter
        topPadding: 12
        spacing: 10
        visible: notice.action !== "" || notice.other !== ""

        ActionButton {
            id: actionButton
            visible: notice.action !== ""
            primary: true
            text: notice.action
            onClicked: notice.acted()
        }

        ActionButton {
            visible: notice.other !== ""
            text: notice.other
            onClicked: notice.otherActed()
        }
    }
}
