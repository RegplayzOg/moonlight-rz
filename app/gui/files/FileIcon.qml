import QtQuick

Item {
    id: fileIcon

    property string icon: "file"
    property string thumb: ""
    property bool faint: false
    property bool playMark: icon === "video"
    readonly property bool pictured: thumb !== "" && picture.status === Image.Ready && picture.implicitWidth > 1

    opacity: faint ? 0.5 : 1

    Image {
        id: kind
        anchors.centerIn: parent
        width: Math.min(parent.width, parent.height, 72)
        height: width
        sourceSize.width: 72
        sourceSize.height: 72
        source: "qrc:/res/files/kind-" + fileIcon.icon + ".svg"
        visible: !fileIcon.pictured
    }

    Image {
        id: picture
        anchors.fill: parent
        asynchronous: true
        cache: false
        fillMode: Image.PreserveAspectFit
        source: fileIcon.thumb
        sourceSize.width: fileIcon.width > 64 ? 320 : 96
        sourceSize.height: fileIcon.width > 64 ? 320 : 96
        opacity: fileIcon.pictured ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 140 } }
    }

    Rectangle {
        anchors.centerIn: parent
        visible: fileIcon.pictured && fileIcon.playMark
        width: Math.max(16, Math.min(38, fileIcon.width * 0.3))
        height: width
        radius: width / 2
        color: "#b0000000"

        Image {
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: parent.width * 0.03
            width: parent.width * 0.56
            height: width
            sourceSize.width: 24
            sourceSize.height: 24
            source: "qrc:/res/files/play.svg"
        }
    }
}
