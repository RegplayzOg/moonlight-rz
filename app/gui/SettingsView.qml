import QtQuick 2.9
import QtQuick.Controls 2.2
import QtQuick.Layouts 1.2
import QtQuick.Window 2.2

import StreamingPreferences 1.0
import ComputerManager 1.0
import SdlGamepadKeyNavigation 1.0
import SystemProperties 1.0

Flickable {
    id: settingsPage
    objectName: qsTr("Settings")

    signal languageChanged()

    property bool expertOpen: false
    property bool anyPinned: false

    boundsBehavior: Flickable.OvershootBounds

    contentWidth: width
    contentHeight: settingsColumn.height

    function pinChanged() {
        anyPinned = false
        for (var i = 0; i < expertGroup.items.length; i++) {
            var item = expertGroup.items[i]
            if (item.changed !== undefined) {
                item.pinned = item.changed
                anyPinned = anyPinned || item.changed
            }
        }
    }

    function toggleExpert() {
        var fromKeyboard = expertButton.activeFocus
        pinChanged()
        expertOpen = !expertOpen
        expertGroup.settle()
        settingsColumn.forceLayout()
        if (expertOpen && fromKeyboard) {
            decoderComboBox.forceActiveFocus(Qt.TabFocusReason)
        }
        else if (!expertOpen) {
            Qt.callLater(returnToBounds)
        }
    }

    Component.onCompleted: pinChanged()

    ScrollBar.vertical: ScrollBar {
        anchors {
            left: parent.right
            leftMargin: -10
        }
    }

    function isChildOfFlickable(item) {
        while (item) {
            if (item.parent === contentItem) {
                return true
            }

            item = item.parent
        }
        return false
    }

    NumberAnimation on contentY {
        id: autoScrollAnimation
        duration: 100
    }

    Window.onActiveFocusItemChanged: {
        var item = Window.activeFocusItem
        if (item) {
            if (!isChildOfFlickable(item)) {
                return
            }

            var pos = item.mapToItem(contentItem, 0, 0)

            var scrollMargin = height > 100 ? 50 : 0

            if (pos.y - scrollMargin < contentY) {
                autoScrollAnimation.from = contentY
                autoScrollAnimation.to = Math.max(pos.y - scrollMargin, 0)
                autoScrollAnimation.start()
            }
            else if (pos.y + item.height + scrollMargin > contentY + height) {
                autoScrollAnimation.from = contentY
                autoScrollAnimation.to = Math.min(pos.y + item.height + scrollMargin - height, contentHeight - height)
                autoScrollAnimation.start()
            }
        }
    }

    StackView.onActivated: {
        SdlGamepadKeyNavigation.setUiNavMode(true)

        if (SdlGamepadKeyNavigation.getConnectedGamepads() > 0) {
            resolutionComboBox.forceActiveFocus(Qt.TabFocus)
        }
    }

    StackView.onDeactivating: {
        SdlGamepadKeyNavigation.setUiNavMode(false)

        StreamingPreferences.save()
    }

    Component.onDestruction: {
        StreamingPreferences.save()
    }

    Column {
        id: settingsColumn
        readonly property int margin: settingsPage.width >= 800 ? 32 : 16

        x: (settingsPage.width - width) / 2
        width: Math.min(720, settingsPage.width - 2 * margin)
        topPadding: 8
        bottomPadding: 40
        spacing: 36

        SettingsGroup {
            title: qsTr("Picture")

            SettingRow {
                title: qsTr("Resolution")
                note: qsTr("How sharp the picture is. Higher needs a faster PC and network.")

                AutoResizingComboBox {
                    property int lastIndexValue

                    function addDetectedResolution(friendlyNamePrefix, rect) {
                        var indexToAdd = 0
                        for (var j = 0; j < resolutionComboBox.count; j++) {
                            var existing_width = parseInt(resolutionListModel.get(j).video_width);
                            var existing_height = parseInt(resolutionListModel.get(j).video_height);

                            if (rect.width === existing_width && rect.height === existing_height) {
                                indexToAdd = -1
                                break
                            }
                            else if (rect.width * rect.height > existing_width * existing_height) {
                                indexToAdd = j + 1
                            }
                        }

                        if (indexToAdd >= 0) {
                            resolutionListModel.insert(indexToAdd,
                                                       {
                                                           "text": friendlyNamePrefix+" ("+rect.width+"x"+rect.height+")",
                                                           "video_width": ""+rect.width,
                                                           "video_height": ""+rect.height,
                                                           "is_custom": false
                                                       })
                        }
                    }

                    Component.onCompleted: {
                        SystemProperties.refreshDisplays()

                        var done = false
                        for (var displayIndex = 0; !done; displayIndex++) {
                            var screenRect = SystemProperties.getNativeResolution(displayIndex);
                            var safeAreaRect = SystemProperties.getSafeAreaResolution(displayIndex);

                            if (screenRect.width === 0) {
                                done = true
                                break
                            }

                            addDetectedResolution(qsTr("Native"), screenRect)
                            addDetectedResolution(qsTr("Native (Excluding Notch)"), safeAreaRect)
                        }

                        var max_pixels = SystemProperties.maximumResolution.width * SystemProperties.maximumResolution.height;
                        if (max_pixels > 0) {
                            for (var j = 0; j < resolutionComboBox.count; j++) {
                                var existing_width = parseInt(resolutionListModel.get(j).video_width);
                                var existing_height = parseInt(resolutionListModel.get(j).video_height);

                                if (existing_width * existing_height > max_pixels) {
                                    resolutionListModel.remove(j)
                                    j--
                                }
                            }
                        }

                        var saved_width = StreamingPreferences.width
                        var saved_height = StreamingPreferences.height
                        var index_set = false
                        for (var i = 0; i < resolutionListModel.count; i++) {
                            var el_width = parseInt(resolutionListModel.get(i).video_width);
                            var el_height = parseInt(resolutionListModel.get(i).video_height);

                            if (saved_width === el_width && saved_height === el_height) {
                                currentIndex = i
                                index_set = true
                                break
                            }
                        }

                        if (!index_set) {
                            resolutionListModel.append({
                                                           "text": qsTr("Custom")+" ("+StreamingPreferences.width+"x"+StreamingPreferences.height+")",
                                                           "video_width": ""+StreamingPreferences.width,
                                                           "video_height": ""+StreamingPreferences.height,
                                                           "is_custom": true
                                                       })
                            currentIndex = resolutionListModel.count - 1
                        }
                        else {
                            resolutionListModel.append({
                                                           "text": qsTr("Custom"),
                                                           "video_width": "",
                                                           "video_height": "",
                                                           "is_custom": true
                                                       })
                        }

                        recalculateWidth()

                        lastIndexValue = currentIndex
                    }

                    id: resolutionComboBox
                    textRole: "text"
                    model: ListModel {
                        id: resolutionListModel
                        ListElement {
                            text: qsTr("720p")
                            video_width: "1280"
                            video_height: "720"
                            is_custom: false
                        }
                        ListElement {
                            text: qsTr("1080p")
                            video_width: "1920"
                            video_height: "1080"
                            is_custom: false
                        }
                        ListElement {
                            text: qsTr("1440p")
                            video_width: "2560"
                            video_height: "1440"
                            is_custom: false
                        }
                        ListElement {
                            text: qsTr("4K")
                            video_width: "3840"
                            video_height: "2160"
                            is_custom: false
                        }
                    }

                    function updateBitrateForSelection() {
                        var selectedWidth = parseInt(resolutionListModel.get(currentIndex).video_width)
                        var selectedHeight = parseInt(resolutionListModel.get(currentIndex).video_height)

                        if (StreamingPreferences.width !== selectedWidth || StreamingPreferences.height !== selectedHeight) {
                            StreamingPreferences.width = selectedWidth
                            StreamingPreferences.height = selectedHeight

                            if (StreamingPreferences.autoAdjustBitrate) {
                                StreamingPreferences.bitrateKbps = StreamingPreferences.getDefaultBitrate(StreamingPreferences.width,
                                                                                                          StreamingPreferences.height,
                                                                                                          StreamingPreferences.fps,
                                                                                                          StreamingPreferences.enableYUV444);
                                slider.value = StreamingPreferences.bitrateKbps
                            }
                        }

                        lastIndexValue = currentIndex
                    }

                    onActivated : {
                        if (resolutionListModel.get(currentIndex).is_custom) {
                            customResolutionDialog.open()
                        }
                        else {
                            updateBitrateForSelection()
                        }
                    }

                    NavigableDialog {
                        id: customResolutionDialog
                        standardButtons: Dialog.Ok | Dialog.Cancel
                        onOpened: {
                            widthField.forceActiveFocus()

                            if (customResolutionDialog.standardButton) {
                                customResolutionDialog.standardButton(Dialog.Ok).enabled = customResolutionDialog.isInputValid()
                            }
                        }

                        onClosed: {
                            widthField.clear()
                            heightField.clear()
                        }

                        onRejected: {
                            resolutionComboBox.currentIndex = resolutionComboBox.lastIndexValue
                        }

                        function isInputValid() {
                            if ((!widthField.acceptableInput && widthField.text) ||
                                    (!heightField.acceptableInput && heightField.text)) {
                                return false
                            }

                            if ((!widthField.text && !widthField.placeholderText) ||
                                    (!heightField.text && !heightField.placeholderText)) {
                                return false
                            }

                            return true
                        }

                        onAccepted: {
                            if (!isInputValid()) {
                                reject()
                                return
                            }

                            var width = widthField.text ? widthField.text : widthField.placeholderText
                            var height = heightField.text ? heightField.text : heightField.placeholderText

                            for (var i = 0; i < resolutionListModel.count; i++) {
                                if (resolutionListModel.get(i).is_custom) {
                                    resolutionListModel.setProperty(i, "video_width", width)
                                    resolutionListModel.setProperty(i, "video_height", height)
                                    resolutionListModel.setProperty(i, "text", "Custom ("+width+"x"+height+")")

                                    resolutionComboBox.currentIndex = i
                                    resolutionComboBox.updateBitrateForSelection()

                                    resolutionComboBox.recalculateWidth()
                                    break
                                }
                            }
                        }

                        ColumnLayout {
                            Label {
                                text: qsTr("The stream may fail if one of the two PCs can't handle this size. You may also have to pick the same size on the other PC yourself.") + "\n"
                                    wrapMode: Label.WordWrap
                                Layout.maximumWidth: 300
                            }

                            Label {
                                text: qsTr("Enter a custom resolution:")
                                font.bold: true
                            }

                            RowLayout {
                                TextField {
                                    id: widthField
                                    maximumLength: 5
                                    inputMethodHints: Qt.ImhDigitsOnly
                                    placeholderText: resolutionListModel.get(resolutionComboBox.currentIndex).video_width
                                    validator: IntValidator{bottom:256; top:8192}
                                    focus: true

                                    onTextChanged: {
                                        if (customResolutionDialog.standardButton) {
                                            customResolutionDialog.standardButton(Dialog.Ok).enabled = customResolutionDialog.isInputValid()
                                        }
                                    }

                                    Keys.onReturnPressed: {
                                        customResolutionDialog.accept()
                                    }

                                    Keys.onEnterPressed: {
                                        customResolutionDialog.accept()
                                    }
                                }

                                Label {
                                    text: "x"
                                    font.bold: true
                                }

                                TextField {
                                    id: heightField
                                    maximumLength: 5
                                    inputMethodHints: Qt.ImhDigitsOnly
                                    placeholderText: resolutionListModel.get(resolutionComboBox.currentIndex).video_height
                                    validator: IntValidator{bottom:256; top:8192}

                                    onTextChanged: {
                                        if (customResolutionDialog.standardButton) {
                                            customResolutionDialog.standardButton(Dialog.Ok).enabled = customResolutionDialog.isInputValid()
                                        }
                                    }

                                    Keys.onReturnPressed: {
                                        customResolutionDialog.accept()
                                    }

                                    Keys.onEnterPressed: {
                                        customResolutionDialog.accept()
                                    }
                                }
                            }
                        }
                    }
                }
            }

            SettingRow {
                title: qsTr("Frames per second")
                note: qsTr("How smooth movement looks. Higher needs a faster PC and network.")

                AutoResizingComboBox {
                    property int lastIndexValue

                    function updateBitrateForSelection() {
                        var selectedFps = parseInt(model.get(fpsComboBox.currentIndex).video_fps)
                        if (StreamingPreferences.fps !== selectedFps) {
                            StreamingPreferences.fps = selectedFps

                            if (StreamingPreferences.autoAdjustBitrate) {
                                StreamingPreferences.bitrateKbps = StreamingPreferences.getDefaultBitrate(StreamingPreferences.width,
                                                                                                          StreamingPreferences.height,
                                                                                                          StreamingPreferences.fps,
                                                                                                          StreamingPreferences.enableYUV444);
                                slider.value = StreamingPreferences.bitrateKbps
                            }
                        }

                        lastIndexValue = currentIndex
                    }

                    NavigableDialog {
                        function isInputValid() {
                            if (!fpsField.acceptableInput && fpsField.text) {
                                return false
                            }

                            if (!fpsField.text && !fpsField.placeholderText) {
                                return false
                            }

                            return true
                        }

                        id: customFpsDialog
                        standardButtons: Dialog.Ok | Dialog.Cancel
                        onOpened: {
                            fpsField.forceActiveFocus()

                            if (customFpsDialog.standardButton) {
                                customFpsDialog.standardButton(Dialog.Ok).enabled = customFpsDialog.isInputValid()
                            }
                        }

                        onClosed: {
                            fpsField.clear()
                        }

                        onRejected: {
                            fpsComboBox.currentIndex = fpsComboBox.lastIndexValue
                        }

                        onAccepted: {
                            if (!isInputValid()) {
                                reject()
                                return
                            }

                            var fps = fpsField.text ? fpsField.text : fpsField.placeholderText

                            for (var i = 0; i < fpsListModel.count; i++) {
                                if (fpsListModel.get(i).is_custom) {
                                    fpsListModel.setProperty(i, "video_fps", fps)
                                    fpsListModel.setProperty(i, "text", qsTr("Custom (%1 FPS)").arg(fps))

                                    fpsComboBox.currentIndex = i
                                    fpsComboBox.updateBitrateForSelection()

                                    fpsComboBox.recalculateWidth()
                                    break
                                }
                            }
                        }

                        ColumnLayout {
                            Label {
                                text: qsTr("Enter a custom frame rate:")
                                font.bold: true
                            }

                            RowLayout {
                                TextField {
                                    id: fpsField
                                    maximumLength: 4
                                    inputMethodHints: Qt.ImhDigitsOnly
                                    placeholderText: fpsListModel.get(fpsComboBox.currentIndex).video_fps
                                    validator: IntValidator{bottom:10; top:9999}
                                    focus: true

                                    onTextChanged: {
                                        if (customFpsDialog.standardButton) {
                                            customFpsDialog.standardButton(Dialog.Ok).enabled = customFpsDialog.isInputValid()
                                        }
                                    }

                                    Keys.onReturnPressed: {
                                        customFpsDialog.accept()
                                    }

                                    Keys.onEnterPressed: {
                                        customFpsDialog.accept()
                                    }
                                }
                            }
                        }
                    }

                    function addRefreshRateOrdered(fpsListModel, refreshRate, description, custom) {
                        var indexToAdd = 0
                        for (var j = 0; j < fpsListModel.count; j++) {
                            var existing_fps = parseInt(fpsListModel.get(j).video_fps);

                            if (refreshRate === existing_fps || (custom && fpsListModel.get(j).is_custom)) {
                                indexToAdd = -1
                                break
                            }
                            else if (refreshRate > existing_fps) {
                                indexToAdd = j + 1
                            }
                        }

                        if (indexToAdd >= 0) {
                            if (custom) {
                                indexToAdd = fpsListModel.count
                            }

                            fpsListModel.insert(indexToAdd,
                                                {
                                                    "text": description,
                                                    "video_fps": ""+refreshRate,
                                                    "is_custom": custom
                                                })
                        }

                        return indexToAdd
                    }

                    function reinitialize() {
                        var done = false
                        for (var displayIndex = 0; !done; displayIndex++) {
                            var refreshRate = SystemProperties.getRefreshRate(displayIndex);
                            if (refreshRate === 0) {
                                done = true
                                break
                            }

                            addRefreshRateOrdered(fpsListModel, refreshRate, qsTr("%1 FPS").arg(refreshRate), false)
                        }

                        var saved_fps = StreamingPreferences.fps
                        var found = false
                        for (var i = 0; i < model.count; i++) {
                            var el_fps = parseInt(model.get(i).video_fps);

                            if (saved_fps === el_fps) {
                                currentIndex = i
                                found = true
                                break
                            }
                        }

                        if (!found) {
                            currentIndex = addRefreshRateOrdered(model, saved_fps, qsTr("Custom (%1 FPS)").arg(saved_fps), true)
                        }
                        else {
                            addRefreshRateOrdered(model, "", qsTr("Custom"), true)
                        }

                        recalculateWidth()

                        lastIndexValue = currentIndex
                    }

                    Component.onCompleted: {
                        reinitialize()
                        languageChanged.connect(reinitialize)
                    }

                    model: ListModel {
                        id: fpsListModel
                        ListElement {
                            text: qsTr("30 FPS")
                            video_fps: "30"
                            is_custom: false
                        }
                        ListElement {
                            text: qsTr("60 FPS")
                            video_fps: "60"
                            is_custom: false
                        }
                    }

                    id: fpsComboBox
                    textRole: "text"
                    onActivated : {
                        if (model.get(currentIndex).is_custom) {
                            customFpsDialog.open()
                        }
                        else {
                            updateBitrateForSelection()
                        }
                    }
                }
            }

            SettingRow {
                title: qsTr("Picture quality")
                note: qsTr("Higher looks better but needs a faster network. Also called bitrate.")

                Label {
                    id: bitrateTitle
                    font.pixelSize: 15
                    color: window.cText
                }

                footer: Row {
                    width: parent.width
                    spacing: 16

                    Slider {
                        id: slider

                        value: StreamingPreferences.bitrateKbps

                        stepSize: 500
                        from: 500
                        to: StreamingPreferences.unlockBitrate ? 500000 : 150000

                        snapMode: "SnapOnRelease"
                        leftPadding: 0
                        rightPadding: 0
                        implicitHeight: 38

                        handle: Rectangle {
                            x: slider.leftPadding + slider.visualPosition * (slider.availableWidth - width)
                            y: slider.topPadding + (slider.availableHeight - height) / 2
                            implicitWidth: 18
                            implicitHeight: 18
                            radius: 9
                            color: window.cLight

                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: -5
                                radius: width / 2
                                color: "transparent"
                                border.width: 2
                                border.color: window.cLight
                                visible: slider.visualFocus
                            }
                        }

                        background: Rectangle {
                            x: slider.leftPadding
                            y: slider.topPadding + (slider.availableHeight - height) / 2
                            width: slider.availableWidth
                            implicitWidth: 200
                            implicitHeight: 4
                            height: 4
                            radius: 2
                            color: window.cTrack

                            Rectangle {
                                width: slider.visualPosition * parent.width
                                height: parent.height
                                radius: 2
                                color: window.cLight
                            }
                        }
                        width: parent.width - (resetBitrateButton.visible ? resetBitrateButton.width + parent.spacing : 0)

                        onValueChanged: {
                            bitrateTitle.text = qsTr("%1 Mbps").arg(value / 1000.0)
                            StreamingPreferences.bitrateKbps = value
                        }

                        onMoved: {
                            StreamingPreferences.autoAdjustBitrate = false
                        }

                        Component.onCompleted: {
                            languageChanged.connect(valueChanged)
                        }
                    }

                    PillButton {
                        id: resetBitrateButton
                        solid: true
                        text: qsTr("Use Default (%1 Mbps)").arg(StreamingPreferences.getDefaultBitrate(StreamingPreferences.width, StreamingPreferences.height, StreamingPreferences.fps, StreamingPreferences.enableYUV444) / 1000.0)
                        visible: StreamingPreferences.bitrateKbps !== StreamingPreferences.getDefaultBitrate(StreamingPreferences.width, StreamingPreferences.height, StreamingPreferences.fps, StreamingPreferences.enableYUV444)
                        onClicked: {
                            var defaultBitrate = StreamingPreferences.getDefaultBitrate(StreamingPreferences.width, StreamingPreferences.height, StreamingPreferences.fps, StreamingPreferences.enableYUV444)
                            StreamingPreferences.bitrateKbps = defaultBitrate
                            StreamingPreferences.autoAdjustBitrate = true
                            slider.value = defaultBitrate
                        }
                    }
                }
            }

            SettingRow {
                title: qsTr("Display mode")
                note: windowModeComboBox.enabled ? qsTr("Fullscreen is usually fastest. Borderless works better with Alt+Tab and screenshots.") : qsTr("This PC always shows the stream in fullscreen.")
                visible: SystemProperties.hasDesktopEnvironment

                AutoResizingComboBox {
                    function createModel() {
                        var model = Qt.createQmlObject('import QtQuick 2.0; ListModel {}', parent, '')

                        model.append({
                                         text: qsTr("Fullscreen"),
                                         val: StreamingPreferences.WM_FULLSCREEN
                                     })

                        model.append({
                                         text: qsTr("Borderless windowed"),
                                         val: StreamingPreferences.WM_FULLSCREEN_DESKTOP
                                     })

                        model.append({
                                         text: qsTr("Windowed"),
                                         val: StreamingPreferences.WM_WINDOWED
                                     })

                        for (var i = 0; i < model.count; i++) {
                            var thisWm = model.get(i).val;
                            if (thisWm === StreamingPreferences.recommendedFullScreenMode) {
                                model.get(i).text += " " + qsTr("(Recommended)")
                                model.move(i, 0, 1)
                                break
                            }
                        }

                        return model
                    }

                    function reinitialize() {
                        if (!visible) {
                            return
                        }

                        model = createModel()
                        currentIndex = 0

                        var savedWm = StreamingPreferences.windowMode
                        for (var i = 0; i < model.count; i++) {
                             var thisWm = model.get(i).val;
                             if (savedWm === thisWm) {
                                 currentIndex = i
                                 break
                             }
                        }

                        activated(currentIndex)
                    }

                    Component.onCompleted: {
                        reinitialize()
                        languageChanged.connect(reinitialize)
                    }

                    id: windowModeComboBox
                    enabled: !SystemProperties.rendererAlwaysFullScreen
                    hoverEnabled: true
                    textRole: "text"
                    onActivated: {
                        StreamingPreferences.windowMode = model.get(currentIndex).val
                    }
                }
            }

            SettingSwitch {
                id: vsyncCheck
                text: qsTr("Stop screen tearing (V-Sync)")
                note: qsTr("Keeps the picture in one piece. Turning it off can lower the delay a little.")
                checked: StreamingPreferences.enableVsync
                onCheckedChanged: {
                    StreamingPreferences.enableVsync = checked
                }
            }

            SettingSwitch {
                id: framePacingCheck
                text: qsTr("Smoother motion (frame pacing)")
                note: qsTr("Holds frames that arrive too early, so movement stutters less. Needs V-Sync.")
                enabled: StreamingPreferences.enableVsync
                checked: StreamingPreferences.enableVsync && StreamingPreferences.framePacing
                onCheckedChanged: {
                    StreamingPreferences.framePacing = checked
                }
            }

            SettingSwitch {
                id: enableHdr
                text: qsTr("HDR")
                note: enabled ? qsTr("Brighter, richer colors. Some games need an HDR screen on the other PC.") : qsTr("This PC can't play HDR streams.")
                enabled: SystemProperties.supportsHdr
                checked: enabled && StreamingPreferences.enableHdr
                onCheckedChanged: {
                    StreamingPreferences.enableHdr = checked
                }
            }
        }

        SettingsGroup {
            title: qsTr("Sound")

            SettingRow {
                title: qsTr("Speakers")
                note: qsTr("Stereo is right for headphones and two speakers.")

                AutoResizingComboBox {
                    Component.onCompleted: {
                        var saved_audio = StreamingPreferences.audioConfig
                        currentIndex = 0
                        for (var i = 0; i < audioListModel.count; i++) {
                            var el_audio = audioListModel.get(i).val;
                            if (saved_audio === el_audio) {
                                currentIndex = i
                                break
                            }
                        }
                        activated(currentIndex)
                    }

                    id: audioComboBox
                    textRole: "text"
                    model: ListModel {
                        id: audioListModel
                        ListElement {
                            text: qsTr("Stereo")
                            val: StreamingPreferences.AC_STEREO
                        }
                        ListElement {
                            text: qsTr("5.1 surround sound")
                            val: StreamingPreferences.AC_51_SURROUND
                        }
                        ListElement {
                            text: qsTr("7.1 surround sound")
                            val: StreamingPreferences.AC_71_SURROUND
                        }
                    }
                    onActivated : {
                        StreamingPreferences.audioConfig = audioListModel.get(currentIndex).val
                    }
                }
            }

            SettingSwitch {
                id: audioPcCheck
                text: qsTr("Silence the other PC")
                note: qsTr("Sound plays only here while you stream. Restart a game that is already running.")
                checked: !StreamingPreferences.playAudioOnHost
                onCheckedChanged: {
                    StreamingPreferences.playAudioOnHost = !checked
                }
            }

            SettingSwitch {
                id: muteOnFocusLossCheck
                text: qsTr("Mute when you switch windows")
                note: qsTr("Turns the sound off while you use another window.")
                visible: SystemProperties.hasDesktopEnvironment
                checked: StreamingPreferences.muteOnFocusLoss
                onCheckedChanged: {
                    StreamingPreferences.muteOnFocusLoss = checked
                }
            }
        }

        SettingsGroup {
            title: qsTr("Mouse and keyboard")

            SettingSwitch {
                id: absoluteMouseCheck
                text: qsTr("Mouse for desktop work")
                note: qsTr("Moves the pointer like a normal mouse. Turn off for games, or press Ctrl+Alt+Shift+M while streaming.")
                checked: StreamingPreferences.absoluteMouseMode
                onCheckedChanged: {
                    StreamingPreferences.absoluteMouseMode = checked
                }
            }

            SettingSwitch {
                id: swapMouseButtonsCheck
                text: qsTr("Swap the mouse buttons")
                note: qsTr("Left click becomes right click, and the other way round.")
                checked: StreamingPreferences.swapMouseButtons
                onCheckedChanged: {
                    StreamingPreferences.swapMouseButtons = checked
                }
            }

            SettingSwitch {
                id: reverseScrollButtonsCheck
                text: qsTr("Reverse scrolling")
                note: qsTr("Turning the wheel moves the page the other way.")
                checked: StreamingPreferences.reverseScrollDirection
                onCheckedChanged: {
                    StreamingPreferences.reverseScrollDirection = checked
                }
            }

            SettingSwitch {
                id: captureSysKeysCheck
                text: qsTr("Send shortcuts like Alt+Tab to the other PC")
                note: qsTr("When off, this PC reacts to them instead. Windows always keeps Ctrl+Alt+Del for itself.")
                enabled: SystemProperties.hasDesktopEnvironment
                checked: StreamingPreferences.captureSysKeysMode !== StreamingPreferences.CSK_OFF || !SystemProperties.hasDesktopEnvironment
            }

            SettingRow {
                title: qsTr("When to send shortcuts")
                note: qsTr("In a window too, or only while the stream fills the screen.")
                active: captureSysKeysCombo.enabled

                AutoResizingComboBox {
                    id: captureSysKeysCombo
                    Component.onCompleted: {
                        if (!visible) {
                            return
                        }

                        var saved_syskeysmode = StreamingPreferences.captureSysKeysMode
                        currentIndex = 0
                        for (var i = 0; i < captureSysKeysModeListModel.count; i++) {
                            var el_syskeysmode = captureSysKeysModeListModel.get(i).val;
                            if (saved_syskeysmode === el_syskeysmode) {
                                currentIndex = i
                                break
                            }
                        }

                        activated(currentIndex)
                    }

                    enabled: captureSysKeysCheck.checked && captureSysKeysCheck.enabled
                    textRole: "text"
                    model: ListModel {
                        id: captureSysKeysModeListModel
                        ListElement {
                            text: qsTr("Only in fullscreen")
                            val: StreamingPreferences.CSK_FULLSCREEN
                        }
                        ListElement {
                            text: qsTr("Always")
                            val: StreamingPreferences.CSK_ALWAYS
                        }
                    }

                    function updatePref() {
                        if (!enabled) {
                            StreamingPreferences.captureSysKeysMode = StreamingPreferences.CSK_OFF
                        }
                        else {
                            StreamingPreferences.captureSysKeysMode = captureSysKeysModeListModel.get(currentIndex).val
                        }
                    }

                    onActivated: {
                        updatePref()
                    }

                    onEnabledChanged: {
                        updatePref()
                    }
                }
            }

            SettingSwitch {
                id: clipboardSyncCheck
                text: qsTr("Share copied text")
                note: qsTr("Copy on one PC and paste on the other. The other PC has to allow this device to use its clipboard.")
                checked: StreamingPreferences.clipboardSync
                onCheckedChanged: {
                    StreamingPreferences.clipboardSync = checked
                }
            }

            SettingSwitch {
                id: absoluteTouchCheck
                text: qsTr("Use the touchscreen like a trackpad")
                note: qsTr("Slide a finger to move the pointer. When off, you tap things directly.")
                checked: !StreamingPreferences.absoluteTouchMode
                onCheckedChanged: {
                    StreamingPreferences.absoluteTouchMode = !checked
                }
            }
        }

        SettingsGroup {
            title: qsTr("Controller")

            SettingSwitch {
                id: gamepadMouseCheck
                text: qsTr("Use the controller as a mouse")
                note: qsTr("Hold Start for a moment while streaming to switch it on or off.")
                checked: StreamingPreferences.gamepadMouse
                onCheckedChanged: {
                    StreamingPreferences.gamepadMouse = checked
                }
            }

            SettingSwitch {
                id: swapFaceButtonsCheck
                text: qsTr("Swap A with B and X with Y")
                note: qsTr("Matches the button layout of Nintendo controllers.")
                checked: StreamingPreferences.swapFaceButtons
                onCheckedChanged: {
                    StreamingPreferences.swapFaceButtons = checked
                }
            }

            SettingSwitch {
                id: singleControllerCheck
                text: qsTr("Always show a controller")
                note: qsTr("For games that only look for one when they start. All your controllers then count as one.")
                checked: !StreamingPreferences.multiController
                onCheckedChanged: {
                    StreamingPreferences.multiController = !checked
                }
            }

            SettingSwitch {
                id: backgroundGamepadCheck
                text: qsTr("Keep the controller working in the background")
                note: qsTr("The other PC still gets your button presses while you use another window.")
                visible: SystemProperties.hasDesktopEnvironment
                checked: StreamingPreferences.backgroundGamepad
                onCheckedChanged: {
                    StreamingPreferences.backgroundGamepad = checked
                }
            }
        }

        SettingsGroup {
            title: qsTr("This app")

            SettingRow {
                title: qsTr("Language")
                note: qsTr("The language of this app.")

                AutoResizingComboBox {
                    Component.onCompleted: {
                        var saved_language = StreamingPreferences.language
                        currentIndex = 0
                        for (var i = 0; i < languageListModel.count; i++) {
                            var el_language = languageListModel.get(i).val;
                            if (saved_language === el_language) {
                                currentIndex = i
                                break
                            }
                        }

                        activated(currentIndex)
                    }

                    id: languageComboBox
                    textRole: "text"
                    model: ListModel {
                        id: languageListModel
                        ListElement {
                            text: qsTr("Automatic")
                            val: StreamingPreferences.LANG_AUTO
                        }
                        ListElement {
                            text: "Deutsch"
                            val: StreamingPreferences.LANG_DE
                        }
                        ListElement {
                            text: "English"
                            val: StreamingPreferences.LANG_EN
                        }
                        ListElement {
                            text: "Français"
                            val: StreamingPreferences.LANG_FR
                        }
                        ListElement {
                            text: "简体中文"
                            val: StreamingPreferences.LANG_ZH_CN
                        }
                        ListElement {
                            text: "Norwegian Bokmål"
                            val: StreamingPreferences.LANG_NB_NO
                        }
                        ListElement {
                            text: "русский"
                            val: StreamingPreferences.LANG_RU
                        }
                        ListElement {
                            text: "Español"
                            val: StreamingPreferences.LANG_ES
                        }
                        ListElement {
                            text: "日本語"
                            val: StreamingPreferences.LANG_JA
                        }
                        ListElement {
                            text: "Tiếng Việt"
                            val: StreamingPreferences.LANG_VI
                        }
                        ListElement {
                            text: "ภาษาไทย"
                            val: StreamingPreferences.LANG_TH
                        }
                        ListElement {
                            text: "한국어"
                            val: StreamingPreferences.LANG_KO
                        }
                        ListElement {
                            text: "Magyar"
                            val: StreamingPreferences.LANG_HU
                        }
                        ListElement {
                            text: "Nederlands"
                            val: StreamingPreferences.LANG_NL
                        }
                        ListElement {
                            text: "Svenska"
                            val: StreamingPreferences.LANG_SV
                        }
                        ListElement {
                            text: "Türkçe"
                            val: StreamingPreferences.LANG_TR
                        }
                        ListElement {
                            text: "繁體中文"
                            val: StreamingPreferences.LANG_ZH_TW
                        }
                        ListElement {
                            text: "Português"
                            val: StreamingPreferences.LANG_PT
                        }
                        ListElement {
                            text: "Português do Brasil"
                            val: StreamingPreferences.LANG_PT_BR
                        }
                        ListElement {
                            text: "Ελληνικά"
                            val: StreamingPreferences.LANG_EL
                        }
                        ListElement {
                            text: "Italiano"
                            val: StreamingPreferences.LANG_IT
                        }
                        ListElement {
                            text: "Język polski"
                            val: StreamingPreferences.LANG_PL
                        }
                        ListElement {
                            text: "Čeština"
                            val: StreamingPreferences.LANG_CS
                        }
                        ListElement {
                            text: "Български"
                            val: StreamingPreferences.LANG_BG
                        }
                        ListElement {
                            text: "தமிழ்"
                            val: StreamingPreferences.LANG_TA
                        }
                    }
                    onActivated : {
                        var new_language = languageListModel.get(currentIndex).val
                        if (StreamingPreferences.language !== new_language) {
                            StreamingPreferences.language = languageListModel.get(currentIndex).val
                            if (!StreamingPreferences.retranslate()) {
                                ToolTip.show(qsTr("You must restart rzgc for this change to take effect"), 5000)
                            }
                            else {
                                window.clearOnBack = true

                                languageChanged()
                            }
                        }
                    }
                }
            }

            SettingRow {
                title: qsTr("Window size")
                note: qsTr("How this app opens.")
                visible: SystemProperties.hasDesktopEnvironment

                AutoResizingComboBox {
                    Component.onCompleted: {
                        if (!visible) {
                            return
                        }

                        var saved_uidisplaymode = StreamingPreferences.uiDisplayMode
                        currentIndex = 0
                        for (var i = 0; i < uiDisplayModeListModel.count; i++) {
                            var el_uidisplaymode = uiDisplayModeListModel.get(i).val;
                            if (saved_uidisplaymode === el_uidisplaymode) {
                                currentIndex = i
                                break
                            }
                        }

                        activated(currentIndex)
                    }

                    id: uiDisplayModeComboBox
                    textRole: "text"
                    model: ListModel {
                        id: uiDisplayModeListModel
                        ListElement {
                            text: qsTr("Windowed")
                            val: StreamingPreferences.UI_WINDOWED
                        }
                        ListElement {
                            text: qsTr("Maximized")
                            val: StreamingPreferences.UI_MAXIMIZED
                        }
                        ListElement {
                            text: qsTr("Fullscreen")
                            val: StreamingPreferences.UI_FULLSCREEN
                        }
                    }
                    onActivated : {
                        StreamingPreferences.uiDisplayMode = uiDisplayModeListModel.get(currentIndex).val
                    }
                }
            }

            SettingSwitch {
                id: enableMdns
                text: qsTr("Find PCs automatically")
                note: qsTr("Looks for PCs on your home network.")
                checked: StreamingPreferences.enableMdns
                onCheckedChanged: {
                    if (StreamingPreferences.enableMdns != checked) {
                        StreamingPreferences.enableMdns = checked

                        if (window.pollingActive) {
                            ComputerManager.stopPollingAsync()
                            ComputerManager.startPolling()
                        }
                    }
                }
            }

            SettingSwitch {
                id: keepAwakeCheck
                text: qsTr("Keep the screen on")
                note: qsTr("Stops the screen saver and sleep while you stream.")
                checked: StreamingPreferences.keepAwake
                onCheckedChanged: {
                    StreamingPreferences.keepAwake = checked
                }
            }

            SettingSwitch {
                id: showPerformanceOverlay
                text: qsTr("Show stream details")
                note: qsTr("Speed, delay and frame rate on top of the picture. Ctrl+Alt+Shift+S also switches it while streaming.")
                checked: StreamingPreferences.showPerformanceOverlay
                onCheckedChanged: {
                    StreamingPreferences.showPerformanceOverlay = checked
                }
            }

            SettingSwitch {
                id: connectionWarningsCheck
                text: qsTr("Warn about a slow connection")
                note: qsTr("Shows a message on the stream when the network can't keep up.")
                checked: StreamingPreferences.connectionWarnings
                onCheckedChanged: {
                    StreamingPreferences.connectionWarnings = checked
                }
            }

            SettingSwitch {
                id: configurationWarningsCheck
                text: qsTr("Warn about settings that may cause trouble")
                note: qsTr("Checks when this app opens and when a stream starts.")
                checked: StreamingPreferences.configurationWarnings
                onCheckedChanged: {
                    StreamingPreferences.configurationWarnings = checked
                }
            }

            SettingSwitch {
                id: discordPresenceCheck
                text: qsTr("Show your stream on Discord")
                note: qsTr("Your Discord status says what you are streaming.")
                visible: SystemProperties.hasDiscordIntegration
                checked: StreamingPreferences.richPresence
                onCheckedChanged: {
                    StreamingPreferences.richPresence = checked
                }
            }
        }

        SettingsGroup {
            id: expertGroup
            visible: settingsPage.expertOpen || settingsPage.anyPinned
            title: qsTr("Expert options")

            SettingRow {
                property bool pinned: false
                readonly property bool changed: StreamingPreferences.videoDecoderSelection !== StreamingPreferences.VDS_AUTO
                title: qsTr("Video decoding")
                note: qsTr("Automatic uses your graphics chip when it can.")
                visible: settingsPage.expertOpen || pinned

                AutoResizingComboBox {
                    Component.onCompleted: {
                        var saved_vds = StreamingPreferences.videoDecoderSelection
                        currentIndex = 0
                        for (var i = 0; i < decoderListModel.count; i++) {
                            var el_vds = decoderListModel.get(i).val;
                            if (saved_vds === el_vds) {
                                currentIndex = i
                                break
                            }
                        }
                        activated(currentIndex)
                    }

                    id: decoderComboBox
                    textRole: "text"
                    model: ListModel {
                        id: decoderListModel
                        ListElement {
                            text: qsTr("Automatic (Recommended)")
                            val: StreamingPreferences.VDS_AUTO
                        }
                        ListElement {
                            text: qsTr("Force software decoding")
                            val: StreamingPreferences.VDS_FORCE_SOFTWARE
                        }
                        ListElement {
                            text: qsTr("Force hardware decoding")
                            val: StreamingPreferences.VDS_FORCE_HARDWARE
                        }
                    }
                    onActivated: {
                        if (enabled) {
                            StreamingPreferences.videoDecoderSelection = decoderListModel.get(currentIndex).val
                        }
                    }
                }
            }

            SettingRow {
                property bool pinned: false
                readonly property bool changed: StreamingPreferences.videoCodecConfig !== StreamingPreferences.VCC_AUTO
                title: qsTr("Video format (codec)")
                note: qsTr("Automatic picks one that both PCs can handle.")
                visible: settingsPage.expertOpen || pinned

                AutoResizingComboBox {
                    Component.onCompleted: {
                        var saved_vcc = StreamingPreferences.videoCodecConfig

                        currentIndex = 0

                        for(var i = 0; i < codecListModel.count; i++) {
                            var el_vcc = codecListModel.get(i).val;
                            if (saved_vcc === el_vcc) {
                                currentIndex = i
                                break
                            }
                        }

                        activated(currentIndex)
                    }

                    id: codecComboBox
                    textRole: "text"
                    model: ListModel {
                        id: codecListModel
                        ListElement {
                            text: qsTr("Automatic (Recommended)")
                            val: StreamingPreferences.VCC_AUTO
                        }
                        ListElement {
                            text: qsTr("H.264")
                            val: StreamingPreferences.VCC_FORCE_H264
                        }
                        ListElement {
                            text: qsTr("HEVC (H.265)")
                            val: StreamingPreferences.VCC_FORCE_HEVC
                        }
                        ListElement {
                            text: qsTr("AV1")
                            val: StreamingPreferences.VCC_FORCE_AV1
                        }
                    }
                    onActivated : {
                        if (enabled) {
                            StreamingPreferences.videoCodecConfig = codecListModel.get(currentIndex).val
                        }
                    }
                }
            }

            SettingRow {
                property bool pinned: false
                readonly property bool changed: SystemProperties.isDarwin && StreamingPreferences.rendererSelection !== StreamingPreferences.RS_AUTO
                title: qsTr("Renderer")
                note: qsTr("How this Mac draws the picture.")
                visible: SystemProperties.isDarwin && (settingsPage.expertOpen || pinned)

                AutoResizingComboBox {
                    Component.onCompleted: {
                        var saved_rs = StreamingPreferences.rendererSelection

                        currentIndex = 0

                        for(var i = 0; i < rendererListModel.count; i++) {
                            var el_rs = rendererListModel.get(i).val;
                            if (saved_rs === el_rs) {
                                currentIndex = i
                                break
                            }
                        }

                        activated(currentIndex)
                    }

                    id: rendererComboBox
                    textRole: "text"
                    model: ListModel {
                        id: rendererListModel
                        ListElement {
                            text: qsTr("Automatic (Recommended)")
                            val: StreamingPreferences.RS_AUTO
                        }
                        ListElement {
                            text: "Vulkan"
                            val: StreamingPreferences.RS_VULKAN
                        }
                        ListElement {
                            text: "Metal"
                            val: StreamingPreferences.RS_METAL
                        }
                        ListElement {
                            text: "AVSampleBufferDisplayLayer"
                            val: StreamingPreferences.RS_AVSBDL
                        }
                    }
                    onActivated : {
                        StreamingPreferences.rendererSelection = rendererListModel.get(currentIndex).val
                    }
                }
            }

            SettingSwitch {
                property bool pinned: false
                readonly property bool changed: StreamingPreferences.enableYUV444
                id: enableYUV444
                text: qsTr("Sharper text (YUV 4:4:4)")
                note: qsTr("Good for desktop work and games with small text, not for fast games.")
                visible: settingsPage.expertOpen || pinned
                checked: StreamingPreferences.enableYUV444
                onCheckedChanged: {
                    if (StreamingPreferences.enableYUV444 != checked) {
                        StreamingPreferences.enableYUV444 = checked
                        if (StreamingPreferences.autoAdjustBitrate) {
                            StreamingPreferences.bitrateKbps = StreamingPreferences.getDefaultBitrate(StreamingPreferences.width,
                                                                                                      StreamingPreferences.height,
                                                                                                      StreamingPreferences.fps,
                                                                                                      StreamingPreferences.enableYUV444);
                            slider.value = StreamingPreferences.bitrateKbps
                        }
                    }
                }
            }

            SettingSwitch {
                property bool pinned: false
                readonly property bool changed: StreamingPreferences.unlockBitrate
                id: unlockBitrate
                text: qsTr("Raise the quality limit")
                note: qsTr("Allows up to 500 Mbps instead of 150. Only for wired home networks.")
                visible: settingsPage.expertOpen || pinned
                checked: StreamingPreferences.unlockBitrate
                onCheckedChanged: {
                    StreamingPreferences.unlockBitrate = checked
                    StreamingPreferences.bitrateKbps = Math.min(StreamingPreferences.bitrateKbps, slider.to)
                    slider.value = StreamingPreferences.bitrateKbps
                }
            }

            SettingSwitch {
                property bool pinned: false
                readonly property bool changed: !StreamingPreferences.gameOptimizations
                id: optimizeGameSettingsCheck
                text: qsTr("Let the other PC adjust itself")
                note: qsTr("It may change its resolution or game settings to fit the stream.")
                visible: settingsPage.expertOpen || pinned
                checked: StreamingPreferences.gameOptimizations
                onCheckedChanged: {
                    StreamingPreferences.gameOptimizations = checked
                }
            }

            SettingSwitch {
                property bool pinned: false
                readonly property bool changed: StreamingPreferences.quitAppAfter
                id: quitAppAfter
                text: qsTr("Close the app on the other PC when you stop")
                note: qsTr("Anything you did not save in it is lost.")
                visible: settingsPage.expertOpen || pinned
                checked: StreamingPreferences.quitAppAfter
                onCheckedChanged: {
                    StreamingPreferences.quitAppAfter = checked
                }
            }

            SettingSwitch {
                property bool pinned: false
                readonly property bool changed: !StreamingPreferences.detectNetworkBlocking
                id: detectNetworkBlocking
                text: qsTr("Check why a PC can't be added")
                note: qsTr("If adding one fails, a Moonlight test server checks whether your network blocks it.")
                visible: settingsPage.expertOpen || pinned
                checked: StreamingPreferences.detectNetworkBlocking
                onCheckedChanged: {
                    StreamingPreferences.detectNetworkBlocking = checked
                }
            }
        }

        PillButton {
            id: expertButton
            solid: true
            text: settingsPage.expertOpen ? qsTr("Fewer options") : qsTr("More options")
            onClicked: settingsPage.toggleExpert()
        }
    }
}
