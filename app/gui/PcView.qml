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
    cellWidth: 264; cellHeight: 204;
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
                errorDialog.text += "\n\n" + qsTr("This PC's Internet connection is blocking Moonlight. Streaming over the Internet may not work while connected to this network.")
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

    function routeAccent(kind)
    {
        switch (kind) {
        case "tailscale":
            return window.cIce
        case "internet":
            return window.cPink
        default:
            return window.cLavender
        }
    }

    Row {
        anchors.centerIn: parent
        spacing: 5
        visible: pcGrid.count === 0

        BusyIndicator {
            id: searchSpinner
            visible: StreamingPreferences.enableMdns
            running: visible
        }

        Label {
            width: Math.min(implicitWidth, pcGrid.width - (searchSpinner.visible ? searchSpinner.width : 0) - 45)
            height: searchSpinner.height
            elide: Label.ElideRight
            text: StreamingPreferences.enableMdns ? qsTr("searching for hosts...")
                                                  : qsTr("no hosts. add one with the + button.")
            font.family: window.monoFamily
            font.pixelSize: 15
            color: window.cMuted
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.Wrap
        }
    }

    model: computerModel

    delegate: NavigableItemDelegate {
        id: pcTile
        width: 248; height: 188;
        grid: pcGrid
        padding: 0

        property alias pcContextMenu : pcContextMenuLoader.item
        property bool lit: hovered || highlighted
        property bool pinnedDown: !model.online && !model.statusUnknown && model.routeChoice !== "auto"
        property string routeLabel: model.routeChoice === "auto" && model.activeRouteKind !== ""
                                    ? pcGrid.routeName("auto") + " · " + pcGrid.routeName(model.activeRouteKind)
                                    : pcGrid.routeName(model.routeChoice)

        innerItem: routePill

        onPinnedDownChanged: {
            if (!pinnedDown && useAutoButton.focus) {
                pcTile.focus = true
            }
        }

        opacity: 0
        Component.onCompleted: opacity = 1
        Behavior on opacity { NumberAnimation { duration: 300; easing.type: Easing.OutCubic } }

        scale: pressed ? 0.97 : (lit ? 1.03 : 1.0)
        Behavior on scale { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }

        background: Rectangle {
            radius: 14
            color: pcTile.lit ? "#f0151720" : window.cPill
            border.width: 1
            border.color: pcTile.lit ? window.cLavender : window.cStroke
            Behavior on color { ColorAnimation { duration: 180 } }
            Behavior on border.color { ColorAnimation { duration: 180 } }
        }

        Rectangle {
            id: statusChip
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.margins: 12
            height: 22
            radius: 6
            width: statusText.implicitWidth + 16
            color: model.statusUnknown ? "#1a1c24"
                 : !model.online ? window.cWarn
                 : !model.paired ? window.cIce
                 : window.cLavender

            Label {
                id: statusText
                anchors.centerIn: parent
                font.family: window.monoFamily
                font.pixelSize: 11
                color: model.statusUnknown ? window.cMuted : "#0b0c10"
                text: model.statusUnknown ? "..."
                    : !model.online ? qsTr("offline")
                    : !model.paired ? qsTr("pair")
                    : qsTr("online")
            }
        }

        PillButton {
            id: routePill
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.margins: 6
            hitMargin: 6
            width: Math.min(implicitWidth, parent.width - statusChip.width - 20)
            focusPolicy: pcGrid.currentIndex === index ? Qt.TabFocus : Qt.NoFocus
            accent: pcGrid.routeAccent(model.routeChoice === "auto" ? model.activeRouteKind : model.routeChoice)
            text: pcTile.routeLabel + " ▾"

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

            NavigableMenu {
                id: routeMenu
                initiator: routePill.focus ? routePill : pcTile
                y: routePill.height
                padding: 6
                modal: true
                dim: false

                background: Rectangle {
                    implicitWidth: 270
                    radius: window.pillRadius
                    color: "#151720"
                    border.width: 1
                    border.color: window.cStroke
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
                    accent: pcGrid.routeAccent("home")
                    onTriggered: computerModel.setRouteChoice(index, "home")
                }
                RouteMenuItem {
                    text: pcGrid.routeName("tailscale")
                    chosen: model.routeChoice === "tailscale"
                    available: model.knownRouteKinds.indexOf("tailscale") >= 0
                    detail: !available ? qsTr("no address") : model.activeRouteKind === "tailscale" ? qsTr("in use") : ""
                    accent: pcGrid.routeAccent("tailscale")
                    onTriggered: computerModel.setRouteChoice(index, "tailscale")
                }
                RouteMenuItem {
                    text: pcGrid.routeName("internet")
                    chosen: model.routeChoice === "internet"
                    available: model.knownRouteKinds.indexOf("internet") >= 0
                    detail: !available ? qsTr("no address") : model.activeRouteKind === "internet" ? qsTr("in use") : ""
                    accent: pcGrid.routeAccent("internet")
                    onTriggered: computerModel.setRouteChoice(index, "internet")
                }
                RouteMenuItem {
                    text: qsTr("Add or remove address")
                    onTriggered: addressDialog.show(model.uuid, model.name)
                }
            }
        }

        Image {
            id: pcIcon
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.topMargin: 38
            source: "qrc:/res/desktop_windows-48px.svg"
            sourceSize {
                width: 84
                height: 84
            }
            opacity: model.online ? 0.95 : 0.4
            Behavior on opacity { NumberAnimation { duration: 200 } }
        }

        Image {
            id: stateIcon
            anchors.horizontalCenter: pcIcon.horizontalCenter
            anchors.verticalCenter: pcIcon.verticalCenter
            anchors.verticalCenterOffset: -7
            visible: !model.statusUnknown && (!model.online || !model.paired)
            source: !model.online ? "qrc:/res/warning_FILL1_wght300_GRAD200_opsz24.svg" : "qrc:/res/baseline-lock-24px.svg"
            sourceSize {
                width: 30
                height: 30
            }
        }

        BusyIndicator {
            id: statusUnknownSpinner
            anchors.horizontalCenter: pcIcon.horizontalCenter
            anchors.verticalCenter: pcIcon.verticalCenter
            anchors.verticalCenterOffset: -7
            width: 34
            height: 34
            visible: model.statusUnknown
            running: visible
        }

        RowLayout {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 12
            anchors.rightMargin: 6
            anchors.bottom: pcNameText.top
            anchors.bottomMargin: -2
            spacing: 0
            visible: pcTile.pinnedDown

            Label {
                Layout.fillWidth: true
                text: model.knownRouteKinds.indexOf(model.routeChoice) >= 0
                      ? qsTr("No answer on %1").arg(pcGrid.routeName(model.routeChoice))
                      : qsTr("No %1 address").arg(pcGrid.routeName(model.routeChoice))
                font.family: window.monoFamily
                font.pixelSize: 11
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 9
                color: window.cWarn
                elide: Text.ElideRight
            }

            PillButton {
                id: useAutoButton
                hitMargin: 6
                focusPolicy: pcGrid.currentIndex === index ? Qt.TabFocus : Qt.NoFocus
                text: qsTr("Use Auto")
                onClicked: computerModel.setRouteChoice(index, "auto")

                Keys.onUpPressed: routePill.forceActiveFocus(Qt.TabFocusReason)
                Keys.onEscapePressed: pcTile.forceActiveFocus(Qt.TabFocusReason)
                Keys.onDownPressed: pcGrid.moveCurrentIndexDown()
            }
        }

        Label {
            id: pcNameText
            text: model.name.toUpperCase()

            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: 14
            anchors.rightMargin: 14
            anchors.bottomMargin: 16
            font.family: dotFont.name
            font.pixelSize: 19
            font.letterSpacing: 1.5
            color: window.cText
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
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
                    font.bold: true
                    enabled: false
                }
                NavigableMenuItem {
                    text: qsTr("Route: %1").arg(pcTile.routeLabel)
                    onTriggered: routeMenu.open()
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
                        deletePcDialog.pcIndex = index
                        deletePcDialog.pcName = model.name
                        deletePcDialog.open()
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
                    errorDialog.text = qsTr("The version of GeForce Experience on %1 is not supported by this build of Moonlight. You must update Moonlight to stream from %1.").arg(model.name)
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
            deletePcDialog.pcIndex = index
            deletePcDialog.pcName = model.name
            deletePcDialog.open()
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
            testConnectionDialog.text = qsTr("Moonlight is testing your network connection to determine if any required ports are blocked.") + "\n\n" + qsTr("This may take a few seconds…")
            showSpinner = true
        }

        function connectionTestComplete(result, blockedPorts)
        {
            if (result === -1) {
                text = qsTr("The network test could not be performed because none of Moonlight's connection testing servers were reachable from this PC. Check your Internet connection or try again later.")
                imageSrc = "qrc:/res/baseline-warning-24px.svg"
            }
            else if (result === 0) {
                text = qsTr("This network does not appear to be blocking Moonlight. If you still have trouble connecting, check your PC's firewall settings.") + "\n\n" + qsTr("If you are trying to stream over the Internet, install the Moonlight Internet Hosting Tool on your gaming PC and run the included Internet Streaming Tester to check your gaming PC's Internet connection.")
                imageSrc = "qrc:/res/baseline-check_circle_outline-24px.svg"
            }
            else {
                text = qsTr("Your PC's current network connection seems to be blocking Moonlight. Streaming over the Internet may not work while connected to this network.") + "\n\n" + qsTr("The following network ports were blocked:") + "\n"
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
                message = qsTr("%1 is not an address Moonlight can use.").arg(typed)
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
                message = qsTr("%1 is not an address Moonlight can use.").arg(typed)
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
                        font.family: window.monoFamily
                        font.pixelSize: 13
                        elide: Text.ElideMiddle
                    }

                    Label {
                        text: modelData.active ? qsTr("%1, in use").arg(pcGrid.routeName(modelData.kind))
                                               : pcGrid.routeName(modelData.kind)
                        font.family: window.monoFamily
                        font.pixelSize: 11
                        color: pcGrid.routeAccent(modelData.kind)
                    }

                    PillButton {
                        readonly property bool isAddressRow: true

                        text: qsTr("Remove")
                        accent: window.cWarn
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
                    implicitHeight: 32
                    leftPadding: 14
                    rightPadding: 14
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
                    text: qsTr("Save anyway")
                    onClicked: addressDialog.save(addressDialog.unanswered)
                }
            }
        }

        footer: DialogButtonBox {
            standardButtons: Dialog.Close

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
