import QtQuick 2.9
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.3
import QtQuick.Window 2.2
import QtQuick.Controls.Material 2.2

import ComputerManager 1.0
import AutoUpdateChecker 1.0
import StreamingPreferences 1.0
import SystemProperties 1.0
import SdlGamepadKeyNavigation 1.0

ApplicationWindow {
    property bool pollingActive: false

    // Set by SettingsView to force the back operation to pop all
    // pages except the initial view. This is required when doing
    // a retranslate() because AppView breaks for some reason.
    property bool clearOnBack: false

    id: window
    width: 1280
    height: 720

    readonly property color cBase: "#07080d"
    readonly property color cPill: "#e6101116"
    readonly property color cPillHover: "#1a1c24"
    readonly property color cStroke: "#22252f"
    readonly property color cText: "#ecebf3"
    readonly property color cMuted: "#8b8ea0"
    readonly property color cLavender: "#e7d6f5"
    readonly property color cPink: "#f3d3e6"
    readonly property color cIce: "#d5dcf6"
    readonly property color cBlue: "#5b8cff"
    readonly property color cGood: "#a8e6c1"
    readonly property color cWarn: "#f3b8c8"
    readonly property int pillRadius: 10
    readonly property string monoFamily: {
        var installed = Qt.fontFamilies()
        var wanted = ["JetBrains Mono", "JetBrainsMono Nerd Font", "Fira Code", "FiraCode Nerd Font", "DejaVu Sans Mono", "Consolas"]
        for (var i = 0; i < wanted.length; i++) {
            if (installed.indexOf(wanted[i]) >= 0) {
                return wanted[i]
            }
        }
        return "monospace"
    }

    Material.theme: Material.Dark
    Material.background: cBase
    Material.foreground: cText
    Material.accent: cLavender
    Material.primary: "#101116"

    FontLoader {
        id: dotFont
        source: "qrc:/data/ModeSeven.ttf"
    }

    background: Rectangle {
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#121a33" }
            GradientStop { position: 0.45; color: "#0a0d1a" }
            GradientStop { position: 1.0; color: "#05060a" }
        }

        Rectangle {
            width: Math.max(parent.width, parent.height) * 0.55
            height: width
            radius: width / 2
            x: parent.width * 0.18 - width / 2
            y: -height * 0.35
            opacity: 0.10
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#e9e4ff" }
                GradientStop { position: 1.0; color: "#00e9e4ff" }
            }
        }
    }

    // This function runs prior to creation of the initial StackView item
    function doEarlyInit() {
        // Override the background color to Material 2 colors for Qt 6.5+
        // in order to improve contrast between GFE's placeholder box art
        // and the background of the app grid.
        SdlGamepadKeyNavigation.enable()
    }

    Component.onCompleted: {
        ToolTip.toolTip.background = tooltipBackground.createObject(window)

        // Show the window according to the user's preferences
        if (SystemProperties.hasDesktopEnvironment) {
            if (StreamingPreferences.uiDisplayMode == StreamingPreferences.UI_MAXIMIZED) {
                window.showMaximized()
            }
            else if (StreamingPreferences.uiDisplayMode == StreamingPreferences.UI_FULLSCREEN) {
                window.showFullScreen()
            }
            else {
                window.show()
            }
        } else {
            window.showFullScreen()
        }

        if (isGuiLaunch) {
            // Display any modal dialogs for configuration warnings
            if (StreamingPreferences.configurationWarnings) {
                if (SystemProperties.isWow64) {
                    wow64Dialog.open()
                }

                // Hardware acceleration and unmapped gamepads are checked asynchronously
                SystemProperties.hasHardwareAccelerationChanged.connect(hasHardwareAccelerationChanged)
                SystemProperties.unmappedGamepadsChanged.connect(hasUnmappedGamepadsChanged)
            }

            // We still need to load the remaining properties even if config warnings are disabled,
            // since some of them are used by the SettingsView to enable/disable certain options.
            SystemProperties.startAsyncLoad()
        }
    }

    function hasHardwareAccelerationChanged() {
        if (!SystemProperties.hasHardwareAcceleration && StreamingPreferences.videoDecoderSelection !== StreamingPreferences.VDS_FORCE_SOFTWARE) {
            noHwDecoderDialog.open()
        }
    }

    function hasUnmappedGamepadsChanged() {
        if (SystemProperties.unmappedGamepads) {
            unmappedGamepadDialog.unmappedGamepads = SystemProperties.unmappedGamepads
            unmappedGamepadDialog.open()
        }
    }

    // It would be better to use TextMetrics here, but it always lays out
    // the text slightly more compactly than real Text does in ToolTip,
    // causing unexpected line breaks to be inserted
    Text {
        id: tooltipTextLayoutHelper
        visible: false
        font: ToolTip.toolTip.font
        text: ToolTip.toolTip.text
    }

    // This configures the maximum width of the singleton attached QML ToolTip. If left unconstrained,
    // it will never insert a line break and just extend on forever.
    ToolTip.toolTip.contentWidth: Math.min(tooltipTextLayoutHelper.width, 400)

    Component {
        id: tooltipBackground

        Rectangle {
            radius: 8
            color: "#1a1c24"
            border.width: 1
            border.color: "#3a3e4d"
        }
    }

    function dialogHasFocus() {
        if (streamSegueErrorDialog.visible) {
            return true
        }
        for (var item = activeFocusItem; item; item = item.parent) {
            if (item === Overlay.overlay) {
                return true
            }
        }
        return false
    }

    function goBack() {
        if (clearOnBack) {
            // Pop all items except the first one
            stackView.pop(null)
            clearOnBack = false
        }
        else {
            stackView.pop()
        }
    }

    StackView {
        id: stackView
        anchors.fill: parent
        focus: true

        pushEnter: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 260; easing.type: Easing.OutCubic }
                NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: 320; easing.type: Easing.OutCubic }
            }
        }
        pushExit: Transition {
            NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 180; easing.type: Easing.InCubic }
        }
        popEnter: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 260; easing.type: Easing.OutCubic }
                NumberAnimation { property: "scale"; from: 1.03; to: 1; duration: 320; easing.type: Easing.OutCubic }
            }
        }
        popExit: Transition {
            NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 180; easing.type: Easing.InCubic }
        }
        replaceEnter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 220; easing.type: Easing.OutCubic }
        }
        replaceExit: Transition {
            NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 160 }
        }

        Component.onCompleted: {
            // Perform our early initialization before constructing
            // the initial view and pushing it to the StackView
            doEarlyInit()
            push(initialView)
        }

        onCurrentItemChanged: {
            // Ensure focus travels to the next view when going back
            if (currentItem && !dialogHasFocus()) {
                currentItem.forceActiveFocus()
            }
        }

        Keys.onEscapePressed: {
            if (depth > 1) {
                goBack()
            }
            else {
                quitConfirmationDialog.open()
            }
        }

        Keys.onBackPressed: {
            if (depth > 1) {
                goBack()
            }
            else {
                quitConfirmationDialog.open()
            }
        }

        Keys.onMenuPressed: {
            settingsButton.clicked()
        }

        // This is a keypress we've reserved for letting the
        // SdlGamepadKeyNavigation object tell us to show settings
        // when Menu is consumed by a focused control.
        Keys.onHangupPressed: {
            settingsButton.clicked()
        }
    }

    // This timer keeps us polling for 5 minutes of inactivity
    // to allow the user to work with Moonlight on a second display
    // while dealing with configuration issues. This will ensure
    // machines come online even if the input focus isn't on Moonlight.
    Timer {
        id: inactivityTimer
        interval: 5 * 60000
        onTriggered: {
            if (!active && pollingActive) {
                ComputerManager.stopPollingAsync()
                pollingActive = false
            }
        }
    }

    onVisibleChanged: {
        // Polling is only managed from the window for a normal GUI launch;
        // CLI commands (stream/quit/pair) manage it via the ComputerSeeker.
        if (isGuiLaunch) {
            // When we become invisible while streaming is going on,
            // stop polling immediately.
            if (!visible) {
                inactivityTimer.stop()

                if (pollingActive) {
                    ComputerManager.stopPollingAsync()
                    pollingActive = false
                }
            }
            else if (active) {
                // When we become visible and active again, start polling
                inactivityTimer.stop()

                // Restart polling if it was stopped
                if (!pollingActive) {
                    ComputerManager.startPolling()
                    pollingActive = true
                }
            }
        }

        // Poll for gamepad input only when the window is in focus
        SdlGamepadKeyNavigation.notifyWindowFocus(visible && active)
    }

    onActiveChanged: {
        // Polling is only managed from the window for a normal GUI launch;
        // CLI commands (stream/quit/pair) manage it via the ComputerSeeker.
        if (isGuiLaunch) {
            if (active) {
                // Stop the inactivity timer
                inactivityTimer.stop()

                // Restart polling if it was stopped
                if (!pollingActive) {
                    ComputerManager.startPolling()
                    pollingActive = true
                }
            }
            else {
                // Start the inactivity timer to stop polling
                // if focus does not return within a few minutes.
                inactivityTimer.restart()
            }
        }

        // Poll for gamepad input only when the window is in focus
        SdlGamepadKeyNavigation.notifyWindowFocus(visible && active)
    }

    function navigateTo(url, objectType)
    {
        var existingItem = stackView.find(function(item, index) {
            return item instanceof objectType
        })

        if (existingItem !== null) {
            // Pop to the existing item
            stackView.pop(existingItem)
        }
        else {
            // Create a new item
            stackView.push(url)
        }
    }

    header: ToolBar {
        id: toolBar
        height: 64
        background: Item {}

        Rectangle {
            id: leftPill
            anchors.left: parent.left
            anchors.leftMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            height: 40
            radius: window.pillRadius
            color: window.cPill
            width: leftRow.implicitWidth + 12

            Behavior on width { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

            RowLayout {
                id: leftRow
                anchors.left: parent.left
                anchors.leftMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6

                NavigableToolButton {
                    visible: stackView.depth > 1
                    iconSource: "qrc:/res/arrow_left.svg"
                    onClicked: goBack()
                    Keys.onDownPressed: {
                        stackView.currentItem.forceActiveFocus(Qt.TabFocus)
                    }
                }

                Label {
                    text: stackView.currentItem ? stackView.currentItem.objectName.toUpperCase() : ""
                    font.family: dotFont.name
                    font.pixelSize: 17
                    font.letterSpacing: 1.5
                    color: window.cText
                    leftPadding: stackView.depth > 1 ? 0 : 8
                    rightPadding: 8
                    Layout.maximumWidth: Math.max(0, Math.min(toolBar.width / 2, toolBar.width - rightRow.implicitWidth - 60 - (stackView.depth > 1 ? 38 : 0)))
                    elide: Label.ElideRight
                }
            }
        }

        Rectangle {
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            height: 40
            radius: window.pillRadius
            color: window.cPill
            width: rightRow.implicitWidth + 12

            Behavior on width { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

            RowLayout {
                id: rightRow
                anchors.right: parent.right
                anchors.rightMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6

                Label {
                    id: versionLabel
                    visible: stackView.currentItem instanceof SettingsView
                    text: "v" + SystemProperties.versionString
                    font.family: window.monoFamily
                    font.pixelSize: 12
                    color: window.cMuted
                    leftPadding: 8
                }

                NavigableToolButton {
                    id: addPcButton
                    visible: stackView.currentItem instanceof PcView
                    iconSource: "qrc:/res/ic_add_to_queue_white_48px.svg"
                    accent: window.cBlue

                    ToolTip.delay: 800
                    ToolTip.timeout: 3000
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Add PC manually") + (newPcShortcut.nativeText ? (" ("+newPcShortcut.nativeText+")") : "")

                    Shortcut {
                        id: newPcShortcut
                        sequence: StandardKey.New
                        onActivated: addPcButton.clicked()
                    }

                    onClicked: addPcDialog.open()

                    Keys.onDownPressed: {
                        stackView.currentItem.forceActiveFocus(Qt.TabFocus)
                    }
                }

                NavigableToolButton {
                    id: settingsButton
                    iconSource: "qrc:/res/settings.svg"
                    accent: window.cLavender

                    onClicked: navigateTo("qrc:/gui/SettingsView.qml", SettingsView)

                    Keys.onDownPressed: {
                        stackView.currentItem.forceActiveFocus(Qt.TabFocus)
                    }

                    Shortcut {
                        id: settingsShortcut
                        sequence: StandardKey.Preferences
                        onActivated: settingsButton.clicked()
                    }

                    ToolTip.delay: 800
                    ToolTip.timeout: 3000
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Settings") + (settingsShortcut.nativeText ? (" ("+settingsShortcut.nativeText+")") : "")
                }
            }
        }
    }

    ErrorMessageDialog {
        id: noHwDecoderDialog
        text: qsTr("No functioning hardware accelerated video decoder was detected by Moonlight. " +
                   "Your streaming performance may be severely degraded in this configuration.")
        helpText: qsTr("Click the Help button for more information on solving this problem.")
        helpUrl: "https://github.com/moonlight-stream/moonlight-docs/wiki/Fixing-Hardware-Decoding-Problems"
    }

    NavigableMessageDialog {
        id: wow64Dialog
        standardButtons: Dialog.Ok | Dialog.Cancel
        text: qsTr("This version of Moonlight isn't optimized for your PC. Please download the '%1' version of Moonlight for the best streaming performance.").arg(SystemProperties.friendlyNativeArchName)
        onAccepted: {
            Qt.openUrlExternally("https://github.com/moonlight-stream/moonlight-qt/releases");
        }
    }

    ErrorMessageDialog {
        id: unmappedGamepadDialog
        property string unmappedGamepads : ""
        text: qsTr("Moonlight detected gamepads without a mapping:") + "\n" + unmappedGamepads
        helpTextSeparator: "\n\n"
        helpText: qsTr("Click the Help button for information on how to map your gamepads.")
        helpUrl: "https://github.com/moonlight-stream/moonlight-docs/wiki/Gamepad-Mapping"
    }

    // This dialog appears when quitting via keyboard or gamepad button
    NavigableMessageDialog {
        id: quitConfirmationDialog
        standardButtons: Dialog.Yes | Dialog.No
        text: qsTr("Are you sure you want to quit?")
        // For keyboard/gamepad navigation
        onAccepted: Qt.quit()
    }

    // HACK: This belongs in StreamSegue but keeping a dialog around after the parent
    // dies can trigger bugs in Qt 5.12 that cause the app to crash. For now, we will
    // host this dialog in a QML component that is never destroyed.
    //
    // To repro: Start a stream, cut the network connection to trigger the "Connection
    // terminated" dialog, wait until the app grid times out back to the PC grid, then
    // try to dismiss the dialog.
    ErrorMessageDialog {
        id: streamSegueErrorDialog

        property bool quitAfter: false

        onClosed: {
            if (quitAfter) {
                Qt.quit()
            }

            // StreamSegue assumes its dialog will be re-created each time we
            // start streaming, so fake it by wiping out the text each time.
            text = ""
        }
    }

    NavigableDialog {
        id: addPcDialog
        property string label: qsTr("Enter the IP address of your host PC:")

        standardButtons: Dialog.Ok | Dialog.Cancel

        onOpened: {
            // Force keyboard focus on the textbox so keyboard navigation works
            editText.forceActiveFocus()
        }

        onClosed: {
            editText.clear()
        }

        onAccepted: {
            if (editText.text) {
                ComputerManager.addNewHostManually(editText.text.trim())
            }
        }

        ColumnLayout {
            Label {
                text: addPcDialog.label
                font.bold: true
            }

            TextField {
                id: editText
                Layout.fillWidth: true
                focus: true

                Keys.onReturnPressed: {
                    addPcDialog.accept()
                }

                Keys.onEnterPressed: {
                    addPcDialog.accept()
                }
            }
        }
    }
}
