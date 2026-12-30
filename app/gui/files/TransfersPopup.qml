import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Layouts

import Files

Popup {
    id: transfersPopup

    readonly property var transfers: Files.transfers

    padding: 8
    width: Math.min(460, window.width - 40)
    height: Math.min(list.contentHeight + 66, window.height - 200, 420)
    modal: true
    dim: false
    focus: true

    background: Rectangle {
        radius: 18
        color: window.cRaised
        border.width: 1
        border.color: window.cTrack
    }

    onClosed: if (stackView.currentItem) stackView.currentItem.forceActiveFocus()

    Item {
        id: top
        width: parent.width
        height: 44

        Label {
            x: 10
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Downloads and uploads")
            font.pixelSize: 15
            font.weight: Font.DemiBold
            color: window.cText
        }

        ActionButton {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            implicitHeight: 32
            text: qsTr("Clear finished")
            visible: transfersPopup.transfers.clearable
            onClicked: transfersPopup.transfers.clearFinished()
        }
    }

    ListView {
        id: list
        anchors.top: top.bottom
        anchors.topMargin: 6
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        clip: true
        model: transfersPopup.transfers
        spacing: 4
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        onCountChanged: if (count === 0) transfersPopup.close()

        delegate: Rectangle {
            id: line

            required property int batch
            required property string title
            required property bool upload
            required property string phase
            required property real progress
            required property bool counting
            required property string detail
            required property bool canShow
            required property bool canRetry
            required property string retryWord
            readonly property bool over: phase === "done" || phase === "failed" || phase === "paused"

            width: list.width
            height: Math.max(62, words.implicitHeight + 24)
            radius: 12
            color: window.cCard

            IconImage {
                x: 14
                anchors.verticalCenter: parent.verticalCenter
                width: 20
                height: 20
                source: "qrc:/res/files/" + (line.phase === "done" ? "check" : line.phase === "failed" ? "warning" : line.upload ? "upload" : "download") + ".svg"
                color: line.phase === "failed" ? window.cWarn : window.cText
            }

            Column {
                id: words
                x: 48
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - buttons.width - 20
                spacing: 4

                Label {
                    width: parent.width
                    text: line.title
                    font.pixelSize: 14
                    color: window.cText
                    elide: Text.ElideMiddle
                }

                ProgressLine {
                    width: parent.width
                    visible: line.phase === "running" || line.phase === "paused"
                    value: line.progress
                    unknown: line.counting
                    fill: line.phase === "paused" ? window.cActive : window.cLight
                }

                Label {
                    width: parent.width
                    text: line.detail
                    font.pixelSize: 12
                    color: window.cMuted
                    wrapMode: Text.Wrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                }
            }

            Row {
                id: buttons
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4

                ActionButton {
                    visible: line.canRetry
                    implicitHeight: 32
                    text: line.retryWord
                    onClicked: transfersPopup.transfers.retry(line.batch)
                }

                ActionButton {
                    visible: line.canShow
                    implicitHeight: 32
                    text: qsTr("Show in folder")
                    onClicked: transfersPopup.transfers.showInFolder(line.batch)
                }

                IconButton {
                    side: 32
                    glyphSide: 17
                    glyph: "close"
                    tip: line.over ? qsTr("Remove from this list") : qsTr("Stop")
                    onClicked: line.over ? transfersPopup.transfers.dismiss(line.batch) : transfersPopup.transfers.cancel(line.batch)
                }
            }
        }
    }
}
