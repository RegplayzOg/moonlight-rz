import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl

Item {
    id: breadcrumbs

    property string pcName
    property var crumbs: []
    readonly property bool tight: row.implicitWidth > width

    signal leave()
    signal chosen(string path)
    signal droppedOn(string path)

    implicitHeight: 38
    clip: true

    component Crumb: AbstractButton {
        id: crumb

        property bool last: false

        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        focusPolicy: Qt.TabFocus
        height: 34
        leftPadding: 10
        rightPadding: 10
        implicitWidth: Math.min(240, crumbText.implicitWidth + 20)

        contentItem: Label {
            id: crumbText
            text: crumb.text
            font.pixelSize: 15
            font.weight: crumb.last ? Font.DemiBold : Font.Normal
            color: crumb.last || crumb.hovered || crumb.activeFocus ? window.cText : window.cMuted
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideMiddle
        }

        background: Rectangle {
            radius: 10
            color: crumb.pressed || crumb.hovered || crumb.activeFocus ? window.cRaised : "transparent"
            border.width: crumb.visualFocus ? 2 : 0
            border.color: window.cLight
        }

        ToolTip.delay: 700
        ToolTip.visible: hovered && crumbText.truncated
        ToolTip.text: text

        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
    }

    component Arrow: IconImage {
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        width: 14
        height: 14
        source: "qrc:/res/files/right.svg"
        color: window.cActive
    }

    IconButton {
        id: earlier
        visible: breadcrumbs.tight
        anchors.verticalCenter: parent.verticalCenter
        side: 34
        glyph: "more"
        glyphSide: 18
        tip: qsTr("Folders above this one")
        onClicked: earlierMenu.popup(earlier, 0, height + 4)
    }

    FilesMenu {
        id: earlierMenu
        initiator: earlier

        MenuRow {
            glyph: "pc"
            text: qsTr("Computers")
            onTriggered: breadcrumbs.leave()
        }
        MenuRow {
            glyph: "home"
            text: breadcrumbs.pcName
            onTriggered: breadcrumbs.chosen("")
        }

        Instantiator {
            model: breadcrumbs.crumbs.length > 1 ? breadcrumbs.crumbs.slice(0, breadcrumbs.crumbs.length - 1) : []
            delegate: MenuRow {
                required property var modelData
                glyph: "folder"
                text: modelData.name
                onTriggered: breadcrumbs.chosen(modelData.path)
            }
            onObjectAdded: function(index, object) { earlierMenu.insertItem(index + 2, object) }
            onObjectRemoved: function(index, object) { earlierMenu.removeItem(object) }
        }
    }

    Item {
        anchors.fill: parent
        anchors.leftMargin: breadcrumbs.tight ? 36 : 0
        clip: breadcrumbs.tight

        Row {
            id: row
            height: parent.height
            x: breadcrumbs.tight ? parent.width - width : 0

            Crumb {
                text: qsTr("Computers")
                onClicked: breadcrumbs.leave()
            }

            Arrow {}

            Crumb {
                text: breadcrumbs.pcName
                last: breadcrumbs.crumbs.length === 0
                onClicked: breadcrumbs.chosen("")
            }

            Repeater {
                model: breadcrumbs.crumbs

                Row {
                    required property var modelData
                    required property int index

                    height: row.height

                    Arrow {}

                    Crumb {
                        text: modelData.name
                        last: index === breadcrumbs.crumbs.length - 1
                        onClicked: breadcrumbs.chosen(modelData.path)
                    }
                }
            }
        }
    }
}
