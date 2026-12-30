import QtQuick
import QtMultimedia

VideoOutput {
    id: videoSurface
    fillMode: VideoOutput.PreserveAspectFit

    readonly property var sink: videoSink
}
