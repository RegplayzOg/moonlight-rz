import QtQuick 2.9

Item {
    id: row

    property alias title: caption.title
    property alias note: caption.note
    property alias active: caption.active
    property alias footer: footerHolder.data
    default property alias content: holder.data
    readonly property bool stacked: width - holder.width - 24 < 220

    width: parent.width
    implicitHeight: (footerHolder.height > 0 ? footerHolder.y + footerHolder.height - 7
                                             : Math.max(caption.y + caption.height, holder.y + holder.height)) + 13

    Rectangle {
        width: parent.width
        height: 1
        color: window.cLine
        visible: row.y > 0
    }

    SettingText {
        id: caption
        y: 13
        width: row.stacked ? row.width : row.width - holder.width - 24
    }

    Item {
        id: holder
        x: row.stacked ? 0 : row.width - width
        y: row.stacked ? caption.y + caption.height + 10 : 13 + Math.max(0, (caption.height - height) / 2)
        width: childrenRect.width
        height: childrenRect.height
    }

    Item {
        id: footerHolder
        y: Math.max(caption.y + caption.height, holder.y + holder.height) + 6
        width: row.width
        height: childrenRect.height
    }
}
