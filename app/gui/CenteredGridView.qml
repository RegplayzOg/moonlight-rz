import QtQuick 2.9
import QtQuick.Controls 2.2

GridView {
    property int minMargin: 14
    property int cellGap: 0
    property real availableWidth: (parent.width - 2 * minMargin + cellGap)
    property int itemsPerRow: availableWidth / cellWidth
    property real horizontalMargin: itemsPerRow < count && availableWidth >= cellWidth ?
                                        Math.floor((parent.width - itemsPerRow * cellWidth + cellGap) / 2) : minMargin

    function updateMargins() {
        leftMargin = horizontalMargin
        rightMargin = horizontalMargin - cellGap
        contentX = -leftMargin
    }

    onHorizontalMarginChanged: {
        updateMargins()
    }

    Component.onCompleted: {
        updateMargins()
    }

    boundsBehavior: Flickable.OvershootBounds
}
