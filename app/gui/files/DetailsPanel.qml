import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import Files

Rectangle {
    id: detailsPanel

    property var browser
    readonly property var files: browser.files
    property var item: ({})
    readonly property int chosen: files.selectedCount
    readonly property bool one: chosen === 1 && item.path !== undefined

    signal openAsked()
    signal downloadAsked()

    function refresh() {
        item = files.selectedCount === 1 ? files.describe(files.firstSelected) : ({})
    }

    radius: 18
    color: window.cCard

    Component.onCompleted: refresh()

    Timer {
        id: settle
        interval: 60
        onTriggered: detailsPanel.refresh()
    }

    Connections {
        target: detailsPanel.files
        function onSelectionChanged() { settle.restart() }
        function onShownChanged() { settle.restart() }
    }

    component Fact: Column {
        property alias heading: factHeading.text
        property alias value: factValue.text

        width: parent ? parent.width : 0
        spacing: 2
        visible: value !== ""

        Label {
            id: factHeading
            font.pixelSize: 12
            color: window.cActive
        }

        Label {
            id: factValue
            width: parent.width
            font.pixelSize: 13
            color: window.cText
            wrapMode: Text.WrapAnywhere
            maximumLineCount: 4
            elide: Text.ElideRight
        }
    }

    Flickable {
        anchors.fill: parent
        anchors.margins: 18
        contentHeight: column.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: column
            width: parent.width
            spacing: 14

            Rectangle {
                width: parent.width
                height: Math.round(width * 0.72)
                radius: 14
                color: window.cBase

                FileIcon {
                    anchors.fill: parent
                    anchors.margins: 10
                    icon: detailsPanel.one ? detailsPanel.item.icon : detailsPanel.chosen > 1 ? "file" : "folder"
                    thumb: detailsPanel.one ? detailsPanel.item.thumb : ""
                }
            }

            Label {
                width: parent.width
                text: detailsPanel.one ? detailsPanel.item.name
                    : detailsPanel.chosen > 1 ? qsTr("%1 selected").arg(detailsPanel.chosen)
                    : detailsPanel.browser.title
                font.pixelSize: 16
                font.weight: Font.DemiBold
                color: window.cText
                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                maximumLineCount: 3
                elide: Text.ElideRight
            }

            Column {
                width: parent.width
                spacing: 8
                visible: detailsPanel.one

                ActionButton {
                    width: parent.width
                    primary: true
                    text: qsTr("Open")
                    onClicked: detailsPanel.openAsked()
                }

                ActionButton {
                    width: parent.width
                    glyph: "download"
                    text: qsTr("Download")
                    onClicked: detailsPanel.downloadAsked()
                }
            }

            Fact {
                heading: qsTr("Type")
                value: detailsPanel.one ? detailsPanel.item.word : ""
            }

            Fact {
                heading: qsTr("Size")
                value: detailsPanel.one ? detailsPanel.item.sizeText : detailsPanel.chosen > 1 ? detailsPanel.files.selectedSize : ""
            }

            Fact {
                heading: qsTr("Changed")
                value: detailsPanel.one ? detailsPanel.item.dateText : ""
            }

            Fact {
                heading: qsTr("Where")
                value: detailsPanel.one ? detailsPanel.item.folder : detailsPanel.chosen === 0 ? detailsPanel.browser.path : ""
            }

            Fact {
                heading: qsTr("In this folder")
                value: detailsPanel.chosen === 0 && !detailsPanel.browser.busy ? qsTr("%1 items").arg(detailsPanel.files.count) : ""
            }

            Fact {
                heading: qsTr("Stored online")
                value: detailsPanel.one && detailsPanel.item.cloud ? qsTr("This file must first be fetched from the cloud by the PC, so it can take longer to open.") : ""
            }

            Label {
                width: parent.width
                visible: detailsPanel.chosen === 0 && detailsPanel.browser.canWrite && detailsPanel.browser.query === ""
                text: qsTr("Drop files into this window to send them here.")
                font.pixelSize: 13
                lineHeight: 1.2
                color: window.cMuted
                wrapMode: Text.Wrap
            }
        }
    }
}
