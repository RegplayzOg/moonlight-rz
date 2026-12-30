import QtQuick 2.9
import QtQuick.Controls 2.2

import SdlGamepadKeyNavigation 1.0

ComboBox {
    id: comboBox

    property int textWidth
    property int desiredWidth: Math.max(180, leftPadding + textWidth + 4 + rightPadding)
    property int maximumWidth: Math.max(180, Math.min(360, window.width - 32))

    implicitWidth: Math.min(desiredWidth, maximumWidth)
    implicitHeight: 38
    leftPadding: 14
    rightPadding: 40
    topPadding: 0
    bottomPadding: 0
    font.pixelSize: 14
    opacity: enabled ? 1.0 : 0.5

    TextMetrics {
        id: popupMetrics
    }

    TextMetrics {
        id: textMetrics
    }

    function recalculateWidth() {
        textMetrics.font = font
        popupMetrics.font = popup.font
        textWidth = 0
        for (var i = 0; i < count; i++){
            textMetrics.text = textAt(i)
            popupMetrics.text = textAt(i)
            textWidth = Math.max(textMetrics.width, textWidth)
            textWidth = Math.max(popupMetrics.width, textWidth)
        }
    }

    onActivated: recalculateWidth()

    contentItem: Label {
        text: comboBox.displayText
        font: comboBox.font
        color: window.cText
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    indicator: Image {
        x: comboBox.width - width - 14
        y: (comboBox.height - height) / 2 + 1
        source: "qrc:/res/chevron.svg"
        sourceSize {
            width: 14
            height: 14
        }
    }

    background: Rectangle {
        radius: 8
        color: comboBox.enabled && (comboBox.hovered || comboBox.pressed) ? window.cTrack : window.cRaised
        border.width: comboBox.visualFocus && !comboBox.popup.visible ? 2 : 0
        border.color: window.cLight
    }

    delegate: ItemDelegate {
        width: comboBox.width - 12
        height: 38
        leftPadding: 10
        rightPadding: 10
        topPadding: 0
        bottomPadding: 0
        highlighted: comboBox.highlightedIndex === index
        hoverEnabled: comboBox.hoverEnabled
        text: model[comboBox.textRole]

        contentItem: Label {
            text: parent.text
            font.pixelSize: 14
            font.weight: comboBox.currentIndex === index ? Font.DemiBold : Font.Normal
            color: window.cText
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }

        background: Rectangle {
            radius: 6
            color: parent.highlighted ? window.cTrack : "transparent"
        }
    }

    popup.leftPadding: 6
    popup.rightPadding: 6
    popup.background: Rectangle {
        radius: 10
        color: window.cRaised
        border.width: 1
        border.color: window.cTrack
    }

    popup.onAboutToShow: {
        SdlGamepadKeyNavigation.setUiNavMode(false)
    }

    popup.onAboutToHide: {
        SdlGamepadKeyNavigation.setUiNavMode(true)
    }

    Keys.onLeftPressed: {
        decrementCurrentIndex()
    }

    Keys.onRightPressed: {
        incrementCurrentIndex()
    }
}
