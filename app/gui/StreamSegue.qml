import QtQuick 2.0
import QtQuick.Controls 2.2
import QtQuick.Window 2.2

import SdlGamepadKeyNavigation 1.0
import Session 1.0
import SystemProperties 1.0

Item {
    id: streamSegue

    property Session session
    property string appName
    property string stageText : isResume ? qsTr("Resuming %1...").arg(appName) :
                                           qsTr("Starting %1...").arg(appName)
    property bool isResume : false
    property bool quitAfter : false
    property bool retrying: false
    property bool retryPending: false
    property bool stopped: false
    property real retryUntil: 0
    property real startedAt: 0
    property int quickDrops: 0

    function shouldRetry()
    {
        if (stopped || !session) {
            return false
        }
        if (session.wasDropped()) {
            return quickDrops < 5
        }
        return retrying && Date.now() < retryUntil
    }

    function beginRetry()
    {
        var now = Date.now()
        if (startedAt > 0) {
            quickDrops = now - startedAt >= 10000 ? 0 : quickDrops + 1
        }
        if (!retrying) {
            retryUntil = now + 60000
        }
        startedAt = 0
        retrying = true
        retryPending = true
        streamSegueErrorDialog.text = ""
        stageText = qsTr("Reconnecting")
        hintText.text = qsTr("The connection dropped. Getting you back to your PC…")
        hintText.visible = true
        stageIndicator.visible = true
        stageIndicator.spinning = true
        SdlGamepadKeyNavigation.enable()
        window.visible = true
    }

    function stopRetrying()
    {
        if (stopped) {
            return
        }
        stopped = true
        stageText = qsTr("Stopping")
        hintText.visible = false
        if (retryTimer.running) {
            retryTimer.stop()
            sessionFinished(0)
            sessionReadyForDeletion()
        }
        else if (session) {
            session.interrupt()
        }
    }

    function stageStarting(stage)
    {
        if (retrying) {
            return
        }

        // Update the spinner text
        stageText = qsTr("Starting %1...").arg(stage)
    }

    function stageFailed(stage, errorCode, failingPorts)
    {
        // Display the error dialog after Session::exec() returns
        streamSegueErrorDialog.text = qsTr("Starting %1 failed: Error %2").arg(stage).arg(errorCode)

        if (failingPorts) {
            streamSegueErrorDialog.text += "\n\n" + qsTr("Check your firewall and port forwarding rules for port(s): %1").arg(failingPorts)
        }
    }

    function connectionStarted()
    {
        startedAt = Date.now()
        retrying = false

        // Hide the UI contents so the user doesn't
        // see them briefly when we pop off the StackView
        stageIndicator.visible = false
        hintText.visible = false

        // Hide the window now that streaming has begun
        window.visible = false
    }

    function displayLaunchError(text)
    {
        // Display the error dialog after Session::exec() returns
        streamSegueErrorDialog.text = text
        console.error(text)
    }

    function quitStarting()
    {
        // Avoid the push transition animation
        var component = Qt.createComponent("QuitSegue.qml")
        stackView.replace(stackView.currentItem, component.createObject(stackView, {"appName": appName}), StackView.Immediate)

        // Show the Qt window again to show quit segue
        window.visible = true
    }

    function sessionFinished(portTestResult)
    {
        if (shouldRetry()) {
            beginRetry()
            return
        }
        if (stopped) {
            streamSegueErrorDialog.text = ""
        }

        if (portTestResult !== 0 && portTestResult !== -1 && streamSegueErrorDialog.text) {
            streamSegueErrorDialog.text += "\n\n" + qsTr("This PC's Internet connection is blocking rzgc. Streaming over the Internet may not work while connected to this network.")
        }

        // Re-enable GUI gamepad usage now
        SdlGamepadKeyNavigation.enable()

        // Pop the StreamSegue off the stack if this is a GUI-based app launch
        if (!quitAfter) {
            stackView.pop()
        }

        if (quitAfter && !streamSegueErrorDialog.text) {
            // If this was a CLI launch without errors, exit now
            Qt.quit()
        }
        else {
            // Show the Qt window again after streaming
            window.visible = true

            // Display any launch errors. We do this after
            // the Qt UI is visible again to prevent losing
            // focus on the dialog which would impact gamepad
            // users.
            if (streamSegueErrorDialog.text) {
                streamSegueErrorDialog.quitAfter = quitAfter
                streamSegueErrorDialog.open()
            }
        }
    }

    function sessionReadyForDeletion()
    {
        if (retryPending) {
            retryPending = false
            var next = session.again(Math.max(3000, retryUntil - Date.now()))
            session = next
            gc()
            connectSession()
            retryTimer.start()
            return
        }

        // Garbage collect the Session object since it's pretty heavyweight
        // and keeps other libraries (like SDL_TTF) around until it is deleted.
        session = null
        gc()
    }

    function connectSession()
    {
        session.stageStarting.connect(stageStarting)
        session.stageFailed.connect(stageFailed)
        session.connectionStarted.connect(connectionStarted)
        session.displayLaunchError.connect(displayLaunchError)
        session.quitStarting.connect(quitStarting)
        session.sessionFinished.connect(sessionFinished)
        session.readyForDeletion.connect(sessionReadyForDeletion)
    }

    Keys.onEscapePressed: function(event) {
        event.accepted = retrying
        if (retrying) {
            stopRetrying()
        }
    }

    StackView.onDeactivating: {
        // Show the toolbar again when popped off the stack
        toolBar.visible = true

        // Re-enable GUI gamepad usage now
        SdlGamepadKeyNavigation.enable()
    }

    StackView.onActivated: {
        // Hide the toolbar before we start loading
        toolBar.visible = false

        // Hook up our signals
        connectSession()

        // Ensure the SystemProperties async thread is finished,
        // since it may currently be using the SDL video subsystem
        SystemProperties.waitForAsyncLoad()

        // Kick off the stream
        streamLoader.active = true
    }

    Timer {
        id: retryTimer
        interval: 1000
        onTriggered: {
            streamLoader.active = false
            streamLoader.active = true
        }
    }

    Timer {
        id: startSessionTimer
        onTriggered: {
            // Garbage collect QML stuff before we start streaming,
            // since we'll probably be streaming for a while and we
            // won't be able to GC during the stream.
            gc()

            // Run the streaming session to completion
            session.start()
        }
    }

    Loader {
        id: streamLoader
        active: false
        asynchronous: true

        onLoaded: {
            // Set the hint text. We do this here rather than
            // in the hintText control itself to synchronize
            // with Session.exec() which requires no concurrent
            // gamepad usage.
            if (!retrying) {
                hintText.text = qsTr("Tip:") + " " + qsTr("Press %1 to disconnect your session").arg(SdlGamepadKeyNavigation.getConnectedGamepads() > 0 ?
                                                  qsTr("Start+Select+L1+R1") : qsTr("Ctrl+Alt+Shift+Q"))
            }

            // Stop GUI gamepad usage now
            SdlGamepadKeyNavigation.disable()

            // Initialize the session and probe for host/client capabilities
            if (!session.initialize(window)) {
                sessionFinished(0);
                sessionReadyForDeletion();
                return;
            }

            // This spinner is shown only after session.initialize() has completed
            // to prevent active animations from running during decoder probing,
            // which causes re-entrant event loop livelocks with libdecor-gtk.
            stageIndicator.spinning = true

            // Don't wait unless we have toasts to display
            startSessionTimer.interval = 0

            // Display the toasts together in a vertical centered arrangement
            var yOffset = 12
            for (var i = 0; !retrying && i < session.launchWarnings.length; i++) {
                var text = session.launchWarnings[i]
                console.warn(text)

                // Show the tooltip for 3 seconds
                var toast = toastComponent.createObject(streamSegue, {"text": text, "y": yOffset})
                toast.visible = true

                // Offset the next toast below the previous one
                yOffset = toast.y + toast.height + 8

                // Allow an extra 500 ms for the tooltip's fade-out animation to finish
                startSessionTimer.interval = toast.timeout + 500;
            }

            // Start the timer to wait for toasts (or start the session immediately)
            startSessionTimer.start()
        }

        sourceComponent: Item {}
    }

    Component {
        id: toastComponent

        ToolTip {
            x: (streamSegue.width - width) / 2
            width: Math.min(implicitWidth, streamSegue.width - 40)
            timeout: 3000

            background: Rectangle {
                radius: window.pillRadius
                color: "#121b38"
                border.width: 1
                border.color: window.cStroke
            }
        }
    }

    ConnectingIndicator {
        id: stageIndicator
        text: stageText
        spinning: false
    }

    Label {
        id: hintText
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 28
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.max(0, parent.width - 40)
        font.family: window.monoFamily
        font.pixelSize: 14
        color: window.cMuted
        horizontalAlignment: Text.AlignHCenter

        wrapMode: Text.Wrap
    }

    PillButton {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: stageIndicator.bottom
        anchors.topMargin: 24
        hitMargin: 6
        visible: streamSegue.retrying && !streamSegue.stopped
        text: qsTr("Stop trying")
        onClicked: streamSegue.stopRetrying()
    }
}
