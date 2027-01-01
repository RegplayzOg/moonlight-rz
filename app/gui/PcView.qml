import QtQuick 2.9
import QtQuick.Controls 2.2
import QtQuick.Layouts 1.3

import ComputerModel 1.0

import ComputerManager 1.0
import StreamingPreferences 1.0
import SystemProperties 1.0
import SdlGamepadKeyNavigation 1.0

CenteredGridView {
    property ComputerModel computerModel : createModel()

    id: pcGrid
    focus: true
    activeFocusOnTab: true
    topMargin: 28
    bottomMargin: 10
    cellWidth: 280; cellHeight: 148;
    cellGap: 16
    objectName: qsTr("Computers")

    Component.onCompleted: {
        // Don't show any highlighted item until interacting with them.
        // We do this here instead of onActivated to avoid losing the user's
        // selection when backing out of a different page of the app.
        currentIndex = -1
    }

    // Note: Any initialization done here that is critical for streaming must
    // also be done in CliStartStreamSegue.qml, since this code does not run
    // for command-line initiated streams.
    StackView.onActivated: {
        // Setup signals on CM
        ComputerManager.computerAddCompleted.connect(addComplete)

        // Highlight the first item if a gamepad is connected
        if (currentIndex === -1 && SdlGamepadKeyNavigation.getConnectedGamepads() > 0) {
            currentIndex = 0
        }
    }

    StackView.onDeactivating: {
        ComputerManager.computerAddCompleted.disconnect(addComplete)
    }

    function pairingComplete(error)
    {
        // Close the PIN dialog
        pairDialog.close()

        // Display a failed dialog if we got an error
        if (error !== undefined) {
            errorDialog.text = error
            errorDialog.helpText = ""
            errorDialog.open()
        }
    }

    function addComplete(success, detectedPortBlocking)
    {
        if (!success) {
            errorDialog.text = qsTr("Unable to connect to the specified PC.")

            if (detectedPortBlocking) {
                errorDialog.text += "\n\n" + qsTr("This PC's Internet connection is blocking rzgc. Streaming over the Internet may not work while connected to this network.")
            }
            else {
                errorDialog.helpText = qsTr("Click the Help button for possible solutions.")
            }

            errorDialog.open()
        }
    }

    function createModel()
    {
        var model = Qt.createQmlObject('import ComputerModel 1.0; ComputerModel {}', parent, '')
        model.initialize(ComputerManager)
        model.pairingCompleted.connect(pairingComplete)
        model.connectionTestCompleted.connect(testConnectionDialog.connectionTestComplete)
        model.addressCheckCompleted.connect(addressDialog.checkCompleted)
        model.dataChanged.connect(addressDialog.refresh)
        return model
    }

    function routeName(kind)
    {
        switch (kind) {
        case "home":
            return qsTr("Home")
        case "tailscale":
            return qsTr("Tailscale")
        case "internet":
            return qsTr("Internet")
        default:
            return qsTr("Auto")
        }
    }

    Column {
        anchors.centerIn: parent
        anchors.verticalCenterOffset: -toolBar.height / 2
        width: Math.max(0, parent.width - 48)
        spacing: 8
        visible: pcGrid.count === 0

        StatusMark {
            id: searchSpinner
            anchors.horizontalCenter: parent.horizontalCenter
            width: 40
            height: 40
            visible: StreamingPreferences.enableMdns
            status: "searching"
        }

        Label {
            width: parent.width
            topPadding: searchSpinner.visible ? 14 : 0
            text: searchSpinner.visible ? qsTr("Looking for PCs on your network") : qsTr("No PCs yet")
            font.pixelSize: 20
            font.weight: Font.DemiBold
            color: window.cText
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
        }

        Label {
            width: parent.width
            text: qsTr("You can also add one by its address with the + button.")
            font.pixelSize: 14
            color: window.cMuted
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
        }
    }

    model: computerModel

    delegate: NavigableItemDelegate {
        id: pcTile
        width: 264; height: 132;
        grid: pcGrid
        padding: 0

        property alias pcContextMenu : pcContextMenuLoader.item
        property bool lit: hovered || highlighted
        property bool pinnedDown: !model.online && !model.statusUnknown && model.routeChoice !== "auto"
        property bool hasFiles: filesAvailable && model.online && model.paired
        property bool hasUsb: usbAvailable && model.online && model.paired
        property string routeLabel: model.routeChoice === "auto" && model.activeRouteKind !== ""
                                    ? pcGrid.routeName("auto") + " · " + pcGrid.routeName(model.activeRouteKind)
                                    : pcGrid.routeName(model.routeChoice)

        innerItem: routePill

        function openFiles() {
            stackView.push("qrc:/gui/files/FilesView.qml", {"uuid": model.uuid})
        }

        function askDelete() {
            if (usbShell.item && usbShell.item.holdsPc(model.uuid, model.name)) {
                return
            }
            deletePcDialog.pcIndex = index
            deletePcDialog.pcName = model.name
            deletePcDialog.open()
        }

        function openUsb() {
            stackView.push("qrc:/gui/usb/UsbView.qml", {"uuid": model.uuid})
        }

        onHasUsbChanged: {
            if (!hasUsb && usbButton.focus) {
                pcTile.focus = true
            }
        }

        onHasFilesChanged: {
            if (!hasFiles && filesButton.focus) {
                pcTile.focus = true
            }
        }

        onPinnedDownChanged: {
            if (!pinnedDown && useAutoButton.focus) {
                pcTile.focus = true
            }
        }

        opacity: 0
        Component.onCompleted: opacity = 1
        Behavior on opacity { NumberAnimation { duration: 300; easing.type: Easing.OutCubic } }

        scale: pressed ? 0.98 : 1.0
        Behavior on scale { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }

        background: Rectangle {
            radius: 18
            color: pcTile.lit ? window.cHover : window.cCard
            border.width: pcTile.highlighted ? 2 : 0
            border.color: window.cLight
            Behavior on color { ColorAnimation { duration: 180 } }
        }

        PillButton {
            id: routePill
            anchors.left: parent.left
            anchors.leftMargin: 4
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 4
            hitMargin: 6
            width: Math.min(implicitWidth, parent.width - 8 - (useAutoButton.visible ? useAutoButton.width : (filesButton.visible ? filesButton.width : 0) + (usbButton.visible ? usbButton.width : 0)))
            focusPolicy: pcGrid.currentIndex === index ? Qt.TabFocus : Qt.NoFocus
            arrow: true
            text: pcTile.routeLabel

            onClicked: routeMenu.open()

            Keys.onUpPressed: pcTile.forceActiveFocus(Qt.TabFocusReason)
            Keys.onEscapePressed: pcTile.forceActiveFocus(Qt.TabFocusReason)
            Keys.onDownPressed: {
                if (pcTile.pinnedDown) {
                    useAutoButton.forceActiveFocus(Qt.TabFocusReason)
                }
                else {
                    pcGrid.moveCurrentIndexDown()
                }
            }
            Keys.onRightPressed: function(event) {
                event.accepted = pcTile.pinnedDown || pcTile.hasFiles || pcTile.hasUsb
                if (pcTile.pinnedDown) {
                    useAutoButton.forceActiveFocus(Qt.TabFocusReason)
                }
                else if (pcTile.hasUsb) {
                    usbButton.forceActiveFocus(Qt.TabFocusReason)
                }
                else if (pcTile.hasFiles) {
                    filesButton.forceActiveFocus(Qt.TabFocusReason)
                }
            }

            NavigableMenu {
                id: routeMenu
                initiator: routePill.focus ? routePill : pcTile
                y: routePill.height
                padding: 6
                modal: true
                dim: false

                background: Rectangle {
                    implicitWidth: 270
                    radius: 12
                    color: window.cRaised
                    border.width: 1
                    border.color: window.cTrack
                }

                RouteMenuItem {
                    text: pcGrid.routeName("auto")
                    chosen: model.routeChoice === "auto"
                    detail: chosen && model.activeRouteKind !== "" ? qsTr("using %1").arg(pcGrid.routeName(model.activeRouteKind)) : ""
                    onTriggered: computerModel.setRouteChoice(index, "auto")
                }
                RouteMenuItem {
                    text: pcGrid.routeName("home")
                    chosen: model.routeChoice === "home"
                    available: model.knownRouteKinds.indexOf("home") >= 0
                    detail: !available ? qsTr("no address") : model.activeRouteKind === "home" ? qsTr("in use") : ""
                    onTriggered: computerModel.setRouteChoice(index, "home")
                }
                RouteMenuItem {
                    text: pcGrid.routeName("tailscale")
                    chosen: model.routeChoice === "tailscale"
                    available: model.knownRouteKinds.indexOf("tailscale") >= 0
                    detail: !available ? qsTr("no address") : model.activeRouteKind === "tailscale" ? qsTr("in use") : ""
                    onTriggered: computerModel.setRouteChoice(index, "tailscale")
                }
                RouteMenuItem {
                    text: pcGrid.routeName("internet")
                    chosen: model.routeChoice === "internet"
                    available: model.knownRouteKinds.indexOf("internet") >= 0
                    detail: !available ? qsTr("no address") : model.activeRouteKind === "internet" ? qsTr("in use") : ""
                    onTriggered: computerModel.setRouteChoice(index, "internet")
                }
                RouteMenuItem {
                    text: qsTr("Add or remove address")
                    onTriggered: addressDialog.show(model.uuid, model.name)
                }
            }
        }

        PillButton {
            id: useAutoButton
            anchors.right: parent.right
            anchors.rightMargin: 4
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 4
            hitMargin: 6
            visible: pcTile.pinnedDown
            accent: window.cText
            focusPolicy: pcGrid.currentIndex === index ? Qt.TabFocus : Qt.NoFocus
            text: qsTr("Use Auto")
            onClicked: computerModel.setRouteChoice(index, "auto")

            Keys.onUpPressed: routePill.forceActiveFocus(Qt.TabFocusReason)
            Keys.onLeftPressed: routePill.forceActiveFocus(Qt.TabFocusReason)
            Keys.onEscapePressed: pcTile.forceActiveFocus(Qt.TabFocusReason)
            Keys.onDownPressed: pcGrid.moveCurrentIndexDown()
        }

        PillButton {
            id: usbButton
            anchors.right: filesButton.visible ? filesButton.left : parent.right
            anchors.rightMargin: filesButton.visible ? 0 : 6
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 4
            hitMargin: 6
            visible: pcTile.hasUsb && !pcTile.pinnedDown
            accent: window.cText
            focusPolicy: pcGrid.currentIndex === index ? Qt.TabFocus : Qt.NoFocus
            text: qsTr("USB")
            onClicked: pcTile.openUsb()

            ToolTip.delay: 800
            ToolTip.timeout: 3000
            ToolTip.visible: hovered
            ToolTip.text: qsTr("Use a USB stick or phone on %1").arg(model.name)

            Keys.onUpPressed: pcTile.forceActiveFocus(Qt.TabFocusReason)
            Keys.onLeftPressed: routePill.forceActiveFocus(Qt.TabFocusReason)
            Keys.onRightPressed: function(event) {
                event.accepted = pcTile.hasFiles
                if (pcTile.hasFiles) {
                    filesButton.forceActiveFocus(Qt.TabFocusReason)
                }
            }
            Keys.onEscapePressed: pcTile.forceActiveFocus(Qt.TabFocusReason)
            Keys.onDownPressed: pcGrid.moveCurrentIndexDown()
        }

        PillButton {
            id: filesButton
            anchors.right: parent.right
            anchors.rightMargin: 6
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 4
            hitMargin: 6
            visible: pcTile.hasFiles
            accent: window.cText
            focusPolicy: pcGrid.currentIndex === index ? Qt.TabFocus : Qt.NoFocus
            text: qsTr("Files")
            onClicked: pcTile.openFiles()

            ToolTip.delay: 800
            ToolTip.timeout: 3000
            ToolTip.visible: hovered
            ToolTip.text: qsTr("See the files on %1").arg(model.name)

            Keys.onUpPressed: pcTile.forceActiveFocus(Qt.TabFocusReason)
            Keys.onLeftPressed: (usbButton.visible ? usbButton : routePill).forceActiveFocus(Qt.TabFocusReason)
            Keys.onEscapePressed: pcTile.forceActiveFocus(Qt.TabFocusReason)
            Keys.onDownPressed: pcGrid.moveCurrentIndexDown()
        }

        Label {
            id: pcNameText
            text: model.name

            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.leftMargin: 18
            anchors.rightMargin: 18
            anchors.topMargin: 16
            font.pixelSize: 20
            font.weight: Font.DemiBold
            color: window.cText
            elide: Text.ElideRight
        }

        StatusMark {
            id: statusMark
            anchors.left: pcNameText.left
            anchors.verticalCenter: statusText.verticalCenter
            width: 10
            height: 10
            status: model.statusUnknown ? "searching"
                  : !model.online ? "off"
                  : !model.paired ? "found"
                  : "ready"
        }

        Label {
            id: statusText
            anchors.left: statusMark.right
            anchors.leftMargin: 9
            anchors.right: pcNameText.right
            anchors.top: pcNameText.bottom
            anchors.topMargin: 5
            font.pixelSize: 14
            color: pcTile.pinnedDown ? window.cWarn : window.cMuted
            elide: Text.ElideRight
            text: model.statusUnknown ? qsTr("Checking if it is on")
                : pcTile.pinnedDown ? (model.knownRouteKinds.indexOf(model.routeChoice) >= 0
                                       ? qsTr("No answer on %1").arg(pcGrid.routeName(model.routeChoice))
                                       : qsTr("No %1 address").arg(pcGrid.routeName(model.routeChoice)))
                : !model.online ? qsTr("Off or out of reach")
                : !model.paired ? qsTr("Not paired yet")
                : qsTr("Ready")
        }

        // Display a tooltip with the full name if it's truncated
        ToolTip.text: model.name
        ToolTip.delay: 1000
        ToolTip.timeout: 5000
        ToolTip.visible: (hovered || highlighted) && pcNameText.truncated

        Loader {
            id: pcContextMenuLoader
            asynchronous: true
            sourceComponent: NavigableMenu {
                id: pcContextMenu
                initiator: pcContextMenuLoader.parent
                MenuItem {
                    text: pcTile.pinnedDown ? qsTr("Offline on %1").arg(pcGrid.routeName(model.routeChoice))
                                            : qsTr("PC Status: %1").arg(model.online ? qsTr("Online") : qsTr("Offline"))
                    id: statusItem
                    enabled: false
                    contentItem: Label {
                        text: statusItem.text
                        font.pixelSize: 13
                        color: window.cMuted
                        verticalAlignment: Text.AlignVCenter
                    }
                }
                NavigableMenuItem {
                    text: qsTr("Route: %1").arg(pcTile.routeLabel)
                    onTriggered: routeMenu.open()
                }
                NavigableMenuItem {
                    text: qsTr("Files")
                    onTriggered: pcTile.openFiles()
                    visible: pcTile.hasFiles
                }
                NavigableMenuItem {
                    text: qsTr("USB devices")
                    onTriggered: pcTile.openUsb()
                    visible: pcTile.hasUsb
                }
                NavigableMenuItem {
                    text: qsTr("View All Apps")
                    onTriggered: {
                        var component = Qt.createComponent("AppView.qml")
                        var appView = component.createObject(stackView, {"computerIndex": index, "objectName": model.name, "showHiddenGames": true})
                        stackView.push(appView)
                    }
                    visible: model.online && model.paired
                }
                NavigableMenuItem {
                    text: qsTr("Wake PC")
                    onTriggered: computerModel.wakeComputer(index)
                    visible: !model.online && model.wakeable
                }
                NavigableMenuItem {
                    text: qsTr("Test Network")
                    onTriggered: {
                        computerModel.testConnectionForComputer(index)
                        testConnectionDialog.open()
                    }
                }

                NavigableMenuItem {
                    text: qsTr("Rename PC")
                    onTriggered: {
                        renamePcDialog.pcIndex = index
                        renamePcDialog.originalName = model.name
                        renamePcDialog.open()
                    }
                }
                NavigableMenuItem {
                    text: qsTr("Delete PC")
                    onTriggered: {
                        pcTile.askDelete()
                    }
                }
                NavigableMenuItem {
                    text: qsTr("View Details")
                    onTriggered: {
                        showPcDetailsDialog.pcDetails = model.details
                        showPcDetailsDialog.open()
                    }
                }
            }
        }

        onClicked: {
            if (model.online) {
                if (!model.serverSupported) {
                    errorDialog.text = qsTr("The version of GeForce Experience on %1 is not supported by this build of rzgc. You must update rzgc to stream from %1.").arg(model.name)
                    errorDialog.helpText = ""
                    errorDialog.open()
                }
                else if (model.paired) {
                    var component = Qt.createComponent("AppView.qml")
                    var appView = component.createObject(stackView, {"computerIndex": index, "objectName": model.name, "autoDesktop": true})
                    stackView.push(appView)
                }
                else {
                    var pin = computerModel.generatePinString()

                    // Kick off pairing in the background
                    computerModel.pairComputer(index, pin)

                    // Display the pairing dialog
                    pairDialog.pin = pin
                    pairDialog.open()
                }
            } else if (!model.online) {
                // Using open() here because it may be activated by keyboard
                pcContextMenu.open()
            }
        }

        onPressAndHold: {
            // popup() ensures the menu appears under the mouse cursor
            if (pcContextMenu.popup) {
                pcContextMenu.popup()
            }
            else {
                // Qt 5.9 doesn't have popup()
                pcContextMenu.open()
            }
        }

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.RightButton;
            onClicked: {
                parent.pressAndHold()
            }
        }

        Keys.onMenuPressed: {
            // We must use open() here so the menu is positioned on
            // the ItemDelegate and not where the mouse cursor is
            pcContextMenu.open()
        }

        Keys.onDeletePressed: {
            pcTile.askDelete()
        }
    }

    ErrorMessageDialog {
        id: errorDialog

        // Using Setup-Guide here instead of Troubleshooting because it's likely that users
        // will arrive here by forgetting to enable GameStream or not forwarding ports.
        helpUrl: "https://github.com/moonlight-stream/moonlight-docs/wiki/Setup-Guide"
    }

    NavigableMessageDialog {
        id: pairDialog
        closePolicy: Popup.CloseOnEscape

        // don't allow edits to the rest of the window while open
        property string pin : "0000"
        text:qsTr("Please enter %1 on your host PC. This dialog will close when pairing is completed.").arg(pin)+"\n\n"+
             qsTr("If your host PC is running Sunshine, navigate to the Sunshine web UI to enter the PIN.")
        standardButtons: Dialog.Cancel
        onRejected: {
            // FIXME: We should interrupt pairing here
        }
    }

    NavigableMessageDialog {
        id: deletePcDialog
        // don't allow edits to the rest of the window while open
        property int pcIndex : -1
        property string pcName : ""
        text: qsTr("Are you sure you want to remove '%1'?").arg(pcName)
        standardButtons: Dialog.Yes | Dialog.No

        onAccepted: {
            computerModel.deleteComputer(pcIndex)
        }
    }

    NavigableMessageDialog {
        id: testConnectionDialog
        closePolicy: Popup.CloseOnEscape
        standardButtons: Dialog.Ok

        onAboutToShow: {
            testConnectionDialog.text = qsTr("rzgc is testing your network connection to determine if any required ports are blocked.") + "\n\n" + qsTr("This may take a few seconds…")
            showSpinner = true
        }

        function connectionTestComplete(result, blockedPorts)
        {
            if (result === -1) {
                text = qsTr("The network test could not be performed because none of rzgc's connection testing servers were reachable from this PC. Check your Internet connection or try again later.")
                imageSrc = "qrc:/res/baseline-warning-24px.svg"
            }
            else if (result === 0) {
                text = qsTr("This network does not appear to be blocking rzgc. If you still have trouble connecting, check your PC's firewall settings.") + "\n\n" + qsTr("If you are trying to stream over the Internet, install the rzgc Internet Hosting Tool on your gaming PC and run the included Internet Streaming Tester to check your gaming PC's Internet connection.")
                imageSrc = "qrc:/res/baseline-check_circle_outline-24px.svg"
            }
            else {
                text = qsTr("Your PC's current network connection seems to be blocking rzgc. Streaming over the Internet may not work while connected to this network.") + "\n\n" + qsTr("The following network ports were blocked:") + "\n"
                text += blockedPorts
                imageSrc = "qrc:/res/baseline-error_outline-24px.svg"
            }

            // Stop showing the spinner and show the image instead
            showSpinner = false
        }
    }

    NavigableDialog {
        id: renamePcDialog
        property string label: qsTr("Enter the new name for this PC:")
        property string originalName
        property int pcIndex : -1;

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
                computerModel.renameComputer(pcIndex, editText.text)
            }
        }

        ColumnLayout {
            Label {
                text: renamePcDialog.label
                font.bold: true
            }

            TextField {
                id: editText
                placeholderText: renamePcDialog.originalName
                Layout.fillWidth: true
                focus: true

                Keys.onReturnPressed: {
                    renamePcDialog.accept()
                }

                Keys.onEnterPressed: {
                    renamePcDialog.accept()
                }
            }
        }
    }

    NavigableDialog {
        id: addressDialog
        property string uuid
        property string pcName
        property var addresses: []
        property string pending
        property string unanswered
        property string message

        function show(pcUuid, name)
        {
            uuid = pcUuid
            pcName = name
            addresses = computerModel.knownAddresses(uuid)
            open()
        }

        function refresh()
        {
            if (!visible) {
                return
            }

            var latest = computerModel.knownAddresses(uuid)
            if (JSON.stringify(latest) !== JSON.stringify(addresses)) {
                var rowFocused = window.activeFocusItem && window.activeFocusItem.isAddressRow === true
                addresses = latest
                if (rowFocused) {
                    addressText.forceActiveFocus()
                }
            }
        }

        function submit()
        {
            var typed = addressText.text.trim()
            if (!typed || pending) {
                return
            }

            unanswered = ""
            message = qsTr("Checking %1...").arg(typed)
            pending = typed
            computerModel.checkAddress(uuid, typed)
        }

        function save(typed)
        {
            unanswered = ""
            if (computerModel.addAddress(uuid, typed)) {
                message = qsTr("Saved %1.").arg(typed)
                addressText.clear()
                refresh()
            }
            else {
                message = qsTr("%1 is not an address rzgc can use.").arg(typed)
            }
            addressText.forceActiveFocus()
        }

        function remove(entry)
        {
            message = ""
            unanswered = ""
            addressText.forceActiveFocus()
            computerModel.removeAddress(uuid, entry.address, entry.port)
            refresh()
        }

        function checkCompleted(pcUuid, typed, result)
        {
            if (!visible || pcUuid !== uuid || typed !== pending) {
                return
            }

            pending = ""
            switch (result) {
            case "ok":
                save(typed)
                break
            case "otherpc":
                message = qsTr("%1 is a different PC, so it was not saved here.").arg(typed)
                break
            case "unpaired":
                message = qsTr("%1 did not accept the saved pairing, so it was not saved. Your pairing is unchanged.").arg(typed)
                break
            case "unreachable":
                message = qsTr("No answer from %1. Check the address, and that this device is on that network.").arg(typed)
                unanswered = typed
                break
            default:
                message = qsTr("%1 is not an address rzgc can use.").arg(typed)
                break
            }
        }

        function formatAddress(entry)
        {
            if (entry.port === 47989) {
                return entry.address
            }
            return (entry.address.indexOf(":") >= 0 ? "[" + entry.address + "]" : entry.address) + ":" + entry.port
        }

        function moveFocus(forward)
        {
            window.activeFocusItem.nextItemInFocusChain(forward).forceActiveFocus(Qt.TabFocusReason)
        }

        onOpened: {
            addressText.forceActiveFocus()
        }

        onClosed: {
            addressText.clear()
            message = ""
            pending = ""
            unanswered = ""
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 10

            Keys.onUpPressed: addressDialog.moveFocus(false)
            Keys.onDownPressed: addressDialog.moveFocus(true)
            Keys.onRightPressed: addressDialog.moveFocus(true)
            Keys.onLeftPressed: {
                if (!addressText.activeFocus) {
                    addressDialog.moveFocus(false)
                }
            }

            Label {
                Layout.fillWidth: true
                Layout.preferredWidth: Math.min(460, window.width - 100)
                text: qsTr("Addresses for %1").arg(addressDialog.pcName)
                font.bold: true
                elide: Text.ElideRight
            }

            Repeater {
                model: addressDialog.addresses

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    Label {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 0
                        text: addressDialog.formatAddress(modelData)
                        font.pixelSize: 14
                        elide: Text.ElideMiddle
                    }

                    Label {
                        text: modelData.active ? qsTr("%1, in use").arg(pcGrid.routeName(modelData.kind))
                                               : pcGrid.routeName(modelData.kind)
                        font.pixelSize: 13
                        color: window.cMuted
                    }

                    PillButton {
                        readonly property bool isAddressRow: true

                        text: qsTr("Remove")
                        accent: window.cWarn
                        litAccent: window.cWarn
                        visible: addressDialog.addresses.length > 1
                        onClicked: addressDialog.remove(modelData)
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 6
                spacing: 10

                TextField {
                    id: addressText
                    Layout.fillWidth: true
                    focus: true
                    placeholderText: qsTr("IP address or name.ts.net")

                    Keys.onReturnPressed: {
                        addressDialog.submit()
                    }

                    Keys.onEnterPressed: {
                        addressDialog.submit()
                    }
                }

                PillButton {
                    solid: true
                    text: qsTr("Add")
                    enabled: addressText.text.trim() !== "" && addressDialog.pending === ""
                    onClicked: addressDialog.submit()
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                visible: addressDialog.message !== ""

                Label {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 0
                    text: addressDialog.message
                    color: window.cMuted
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                }

                PillButton {
                    visible: addressDialog.unanswered !== ""
                    solid: true
                    text: qsTr("Save anyway")
                    onClicked: addressDialog.save(addressDialog.unanswered)
                }
            }
        }

        footer: DialogButtonBox {
            standardButtons: Dialog.Close
            background: Item {}

            delegate: Button {
                flat: true

                Keys.onReturnPressed: clicked()
                Keys.onEnterPressed: clicked()
                Keys.onUpPressed: addressDialog.moveFocus(false)
                Keys.onLeftPressed: addressDialog.moveFocus(false)
            }
        }
    }

    NavigableMessageDialog {
        id: showPcDetailsDialog
        property string pcDetails : "";
        text: showPcDetailsDialog.pcDetails
        imageSrc: "qrc:/res/baseline-help_outline-24px.svg"
        standardButtons: Dialog.Ok
    }

    ScrollBar.vertical: ScrollBar {}
}
