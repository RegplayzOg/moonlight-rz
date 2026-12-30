import QtQuick 2.0
import QtQuick.Controls 2.5
import QtQuick.Controls.Material 2.2

Dialog {
    modal: true
    anchors.centerIn: Overlay.overlay

    Material.background: window.cCard

    background: Rectangle {
        radius: 20
        color: window.cCard
    }

    footer: DialogButtonBox {
        visible: count > 0
        background: Item {}
    }

    Overlay.modal: Rectangle {
        color: "#b8000000"
        Behavior on opacity { NumberAnimation { duration: 150 } }
    }

    onClosed: {
        // We must force focus back to the last item. If we don't,
        // gamepad and keyboard navigation will break after a
        // dialog appears.
        if (stackView.currentItem) {
            stackView.currentItem.forceActiveFocus()
        }
        else {
            stackView.forceActiveFocus()
        }
    }
}
