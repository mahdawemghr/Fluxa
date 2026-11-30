// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Fluxa Home: your consoles as a row of large poster cards, like a game console's own home screen.
//
// Taken as ideas from Chiaki-ng's Home (not its layout): controller-first navigation, a controller
// button hint for each action, the console states, an empty "looking for your PlayStation" state.
// The actions themselves (connect, wake, hide, PIN) call the same Chiaki backend functions.
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

Pane {
    id: consolePane
    padding: 0
    background: Rectangle { color: FluxaTheme.background }

    // Put the window on the screen chosen in the Fluxa settings (once, when Home first shows)
    Component.onCompleted: {
        if (Fluxa.preferredScreen !== "")
            Chiaki.window.moveToScreen(Fluxa.preferredScreen);
    }

    // First time the Home screen shows: the same one-off questions Chiaki-ng asks (Steam shortcut, PSN)
    StackView.onActivated: {
        forceActiveFocus(Qt.TabFocusReason);
        if (!Chiaki.autoConnect && !root.initialAsk && !Chiaki.window.directStream) {
            root.initialAsk = true;
            if (Chiaki.settings.addSteamShortcutAsk && (typeof Chiaki.createSteamShortcut === "function"))
                root.showRemindDialog(qsTr("Official Steam artwork + controller layout"), qsTr("Would you like to either create a new non-Steam game for chiaki-ng\nor update an existing non-Steam game with the official artwork and controller layout?") + "\n\n" + qsTr("(Note: If you select no now and want to do this later, click the button or press R3 from the main menu.)"), false, () => root.showSteamShortcutDialog(true));
            else if (Chiaki.settings.remotePlayAsk) {
                if (!Chiaki.settings.psnRefreshToken || !Chiaki.settings.psnAuthToken || !Chiaki.settings.psnAuthTokenExpiry || !Chiaki.settings.psnAccountId)
                    root.showRemindDialog(qsTr("Remote Play via PSN"), qsTr("Would you like to connect to PSN?\nThis enables:\n- Automatic registration\n- Playing outside of your home network without port forwarding?") + "\n\n" + qsTr("(Note: If you select no now and want to do this later, go to the Config section of the settings.)"), true, () => root.showPSNTokenDialog(false));
                else
                    Chiaki.settings.remotePlayAsk = false;
            }
        }
    }

    FluxaSettings { id: fluxaSettings }

    // Moves the selection one console, skipping hidden ones
    function selectNext(step) {
        if (!hostsView.currentItem)
            return;
        const move = () => step > 0 ? hostsView.incrementCurrentIndex() : hostsView.decrementCurrentIndex();
        let guard = hostsView.count;
        move();
        while (hostsView.currentItem && !hostsView.currentItem.visible && guard-- > 0)
            move();
    }

    Keys.onLeftPressed: selectNext(-1)
    Keys.onUpPressed: selectNext(-1)
    Keys.onRightPressed: selectNext(1)
    Keys.onDownPressed: selectNext(1)
    Keys.onMenuPressed: settingsButton.clicked()
    Keys.onReturnPressed: if (hostsView.currentItem) hostsView.currentItem.connectToHost()
    Keys.onYesPressed: if (hostsView.currentItem) hostsView.currentItem.wakeUpHost()
    Keys.onNoPressed: if (hostsView.currentItem) hostsView.currentItem.deleteHost()
    Keys.onEscapePressed: root.showConfirmDialog(qsTr("Quit"), qsTr("Are you sure you want to quit?"), () => Qt.quit())
    Keys.onPressed: (event) => {
        if (event.modifiers)
            return;
        switch (event.key) {
        case Qt.Key_PageUp:
            if (hostsView.currentItem) hostsView.currentItem.setConsolePin();
            event.accepted = true;
            break;
        case Qt.Key_PageDown:
            if (Chiaki.settings.psnAuthToken) Chiaki.refreshPsnToken();
            event.accepted = true;
            break;
        case Qt.Key_F1:
            if (typeof Chiaki.createSteamShortcut === "function") root.showSteamShortcutDialog(false);
            event.accepted = true;
            break;
        case Qt.Key_F2:
            root.showManualHostDialog();
            event.accepted = true;
            break;
        }
    }

    // Soft colour wash at the bottom: depth without any image or effect
    Rectangle {
        anchors {
            left: parent.left
            right: parent.right
            bottom: parent.bottom
        }
        height: parent.height * 0.6
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#00000000" }
            GradientStop { position: 1.0; color: "#554b2aa0" } // Qt colour order is #AARRGGBB: violet at about 33% strength
        }
    }

    // ---- top bar ----
    ToolBar {
        id: toolBar
        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
        }
        height: 84
        background: Rectangle {
            color: FluxaTheme.surface1
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: FluxaTheme.border
            }
        }

        RowLayout {
            anchors {
                fill: parent
                leftMargin: 20
                rightMargin: 20
            }
            spacing: 14

            FluxaButton {
                flat: true
                text: "×"
                fontSize: 40
                implicitWidth: 64
                leftPadding: 0
                rightPadding: 0
                Accessible.name: qsTr("Quit")
                onClicked: Qt.quit()
            }

            Rectangle {
                Layout.preferredWidth: 44
                Layout.preferredHeight: 44
                radius: 14
                gradient: FluxaTheme.brand
                Accessible.ignored: true

                Label {
                    anchors.centerIn: parent
                    text: "F"
                    color: "white"
                    font.pixelSize: 26
                    font.weight: Font.Black
                }
            }

            Label {
                text: "Fluxa"
                color: FluxaTheme.textPrimary
                font.pixelSize: 32
                font.weight: Font.Bold
                font.letterSpacing: 2
            }

            Item { Layout.fillWidth: true }

            FluxaButton {
                primary: true
                text: qsTr("Fluxa")
                onClicked: fluxaSettings.open()
            }

            FluxaButton {
                text: qsTr("Create Steam Shortcut")
                hintSource: "qrc:/icons/l3.svg"
                hintVisible: true
                visible: typeof Chiaki.createSteamShortcut === "function"
                onClicked: root.showSteamShortcutDialog(false)
            }

            FluxaButton {
                text: qsTr("Refresh PSN Hosts")
                hintSource: "qrc:/icons/r1.svg"
                hintVisible: true
                visible: Chiaki.settings.psnAuthToken
                onClicked: Chiaki.refreshPsnToken()
            }

            FluxaButton {
                text: qsTr("Add Manual Host")
                hintSource: "qrc:/icons/r3.svg"
                hintVisible: true
                onClicked: root.showManualHostDialog()
            }

            FluxaButton {
                id: settingsButton
                icon.source: "qrc:/icons/settings-20px.svg"
                icon.width: 34
                icon.height: 34
                implicitWidth: 64
                leftPadding: 0
                rightPadding: 0
                Accessible.name: qsTr("Settings")
                onClicked: root.showSettingsDialog()
            }
        }
    }

    // ---- first launch: suggest a preset for this PC ----
    Rectangle {
        id: firstRunBanner
        anchors {
            top: toolBar.bottom
            left: parent.left
            right: parent.right
            margins: 24
            topMargin: 20
        }
        height: visible ? 72 : 0
        visible: !Fluxa.gpuCheckDone
        radius: FluxaTheme.radius
        gradient: FluxaTheme.brandDeep
        border.width: 1
        border.color: FluxaTheme.border

        RowLayout {
            anchors {
                fill: parent
                leftMargin: 24
                rightMargin: 12
            }
            spacing: 16

            Label {
                Layout.fillWidth: true
                elide: Text.ElideRight
                color: FluxaTheme.textPrimary
                font.pixelSize: 20
                text: qsTr("New here? %1. Let Fluxa suggest a preset for your PC.").arg(FluxaPresets.gpuDescription())
            }

            FluxaButton {
                primary: true
                implicitHeight: 48
                fontSize: 18
                text: qsTr("Choose a preset")
                onClicked: fluxaSettings.open()
            }

            FluxaButton {
                flat: true
                implicitHeight: 48
                fontSize: 18
                text: qsTr("Not now")
                onClicked: Fluxa.gpuCheckDone = true
            }
        }
    }

    // ---- console cards ----
    ListView {
        id: hostsView

        readonly property int cardWidth: Math.max(360, Math.min(560, width * 0.32))

        orientation: ListView.Horizontal
        spacing: 48
        anchors {
            top: firstRunBanner.bottom
            left: parent.left
            right: parent.right
            bottom: footer.top
        }
        leftMargin: (width - cardWidth) / 2
        rightMargin: (width - cardWidth) / 2
        highlightRangeMode: ListView.StrictlyEnforceRange
        preferredHighlightBegin: (width - cardWidth) / 2
        preferredHighlightEnd: (width + cardWidth) / 2
        highlightMoveDuration: FluxaTheme.durationSlow
        interactive: false
        model: Chiaki.hosts

        onCountChanged: {
            if (!hostsView.currentItem)
                hostsView.incrementCurrentIndex();
            if (!hostsView.currentItem)
                return;
            if (!hostsView.currentItem.visible) {
                for (let i = 0; i < hostsView.count; i++) {
                    hostsView.incrementCurrentIndex();
                    if (hostsView.currentItem.visible)
                        break;
                }
            }
        }

        delegate: ItemDelegate {
            id: delegate
            required property var modelData
            required property int index

            visible: modelData.display
            width: modelData.display ? ListView.view.cardWidth : 0
            height: ListView.view.height
            highlighted: ListView.isCurrentItem
            padding: 0
            background: null
            onClicked: connectToHost()

            // What the card shows
            readonly property bool remoteOnly: modelData.duid && !modelData.discovered
            readonly property string statusText: remoteOnly ? qsTr("REMOTE") : (modelData.state === "standby" ? qsTr("STANDBY") : (modelData.state === "ready" ? qsTr("READY") : String(modelData.state).toUpperCase()))
            readonly property color statusColor: remoteOnly ? FluxaTheme.blue : (modelData.state === "ready" ? FluxaTheme.success : (modelData.state === "standby" ? FluxaTheme.warning : FluxaTheme.textMuted))
            readonly property string primaryText: remoteOnly ? qsTr("Connect via PSN") : (!modelData.registered ? qsTr("Set up") : (modelData.state === "standby" ? qsTr("Wake and Play") : qsTr("Play")))
            readonly property string detailText: {
                let lines = [];
                if (modelData.address)
                    lines.push(Chiaki.settings.streamerMode ? qsTr("Address hidden") : modelData.address);
                if (remoteOnly)
                    lines.push(qsTr("Remote connection via PSN"));
                else if (modelData.duid)
                    lines.push(qsTr("Automatic registration available"));
                else if (modelData.registered)
                    lines.push(qsTr("Registered"));
                else
                    lines.push(qsTr("Not registered yet"));
                if (modelData.app)
                    lines.push(qsTr("Now playing: %1").arg(modelData.app));
                return lines.join("\n");
            }

            function connectToHost() {
                // Fluxa: remember which game this stream is for, and apply its saved profile if it has one
                Fluxa.setCurrentGame(modelData.titleId ? modelData.titleId : "", modelData.app ? modelData.app : "");
                if (modelData.titleId) {
                    const profile = Fluxa.applyProfileFor(modelData.titleId);
                    if (profile.preset && profile.preset !== "custom")
                        FluxaPresets.applyVideoPreset(profile.preset);
                }
                if (modelData.discovered)
                    Chiaki.connectToHost(index, modelData.name);
                else
                    Chiaki.connectToHost(index);
            }

            function wakeUpHost() {
                if (!modelData.discovered && !modelData.duid)
                    Chiaki.wakeUpHost(index);
            }

            function deleteHost() {
                if (modelData.manual)
                    root.showConfirmDialog(qsTr("Delete Console"), qsTr("Are you sure you want to delete this console?"), () => { Chiaki.deleteHost(index); });
                else if (modelData.discovered && !modelData.registered)
                    root.showConfirmDialog(qsTr("Hide Console"), qsTr("Are you sure you want to hide this console?") + "\n\n" + qsTr("Note: You can unhide from the Consoles section of the Settings under Hidden Consoles"), () => Chiaki.hideHost(modelData.mac, modelData.name));
            }

            function setConsolePin() {
                root.showConsolePinDialog(index);
            }

            // The card: gradient edge when selected, a little smaller and dimmed when not
            Item {
                id: card
                anchors.centerIn: parent
                width: parent.width
                height: Math.min(parent.height - 24, 700)
                scale: delegate.highlighted ? 1.0 : 0.9

                Behavior on scale { NumberAnimation { duration: FluxaTheme.durationNormal; easing.type: FluxaTheme.easing } }

                Rectangle {
                    id: edge
                    anchors.fill: parent
                    radius: 32
                    gradient: delegate.highlighted ? FluxaTheme.brand : null
                    color: FluxaTheme.border

                    Rectangle {
                        anchors {
                            fill: parent
                            margins: delegate.highlighted ? 3 : 1
                        }
                        radius: edge.radius - 3
                        gradient: Gradient {
                            GradientStop { position: 0.0; color: delegate.highlighted ? "#1c2a63" : "#151b30" }
                            GradientStop { position: 0.55; color: FluxaTheme.surface1 }
                            GradientStop { position: 1.0; color: FluxaTheme.surface1 }
                        }
                    }
                }

                ColumnLayout {
                    anchors {
                        fill: parent
                        margins: 32
                    }
                    spacing: 14

                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumHeight: 120

                        Image {
                            anchors.centerIn: parent
                            width: parent.width * 0.8
                            height: parent.height
                            fillMode: Image.PreserveAspectFit
                            source: "image://svg/console-ps" + (delegate.modelData.ps5 ? "5" : "4") + (delegate.modelData.state === "standby" ? "#light_standby" : "#light_on")
                            sourceSize: Qt.size(width, height)
                            Accessible.ignored: true
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        Label {
                            Layout.fillWidth: true
                            text: delegate.modelData.name ? delegate.modelData.name : qsTr("PlayStation")
                            color: FluxaTheme.textPrimary
                            font.pixelSize: 32
                            font.weight: Font.Bold
                            elide: Text.ElideRight
                        }

                        Rectangle {
                            Layout.preferredWidth: chipLabel.implicitWidth + 24
                            Layout.preferredHeight: 30
                            radius: 15
                            color: Qt.rgba(delegate.statusColor.r, delegate.statusColor.g, delegate.statusColor.b, 0.18)
                            border.width: 1
                            border.color: delegate.statusColor

                            Label {
                                id: chipLabel
                                anchors.centerIn: parent
                                text: delegate.statusText
                                color: delegate.statusColor
                                font.pixelSize: 14
                                font.weight: Font.Bold
                                font.letterSpacing: 1
                            }
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: delegate.detailText
                        color: FluxaTheme.textSecondary
                        font.pixelSize: 18
                        wrapMode: Text.WordWrap
                        maximumLineCount: 4
                        elide: Text.ElideRight
                    }

                    FluxaButton {
                        Layout.fillWidth: true
                        implicitHeight: 64
                        primary: true
                        fontSize: 24
                        text: delegate.primaryText
                        hintSource: root.controllerButton("cross")
                        hintVisible: delegate.highlighted
                        onClicked: delegate.connectToHost()
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        visible: delegate.modelData.manual || delegate.modelData.registered || (delegate.modelData.discovered && !delegate.modelData.registered)

                        FluxaButton {
                            Layout.fillWidth: true
                            implicitHeight: 46
                            fontSize: 16
                            leftPadding: 12
                            rightPadding: 12
                            text: delegate.modelData.manual ? qsTr("Delete") : qsTr("Hide")
                            hintSource: root.controllerButton("box")
                            hintVisible: delegate.highlighted
                            visible: delegate.modelData.manual || (delegate.modelData.discovered && !delegate.modelData.registered)
                            onClicked: delegate.deleteHost()
                        }

                        FluxaButton {
                            Layout.fillWidth: true
                            implicitHeight: 46
                            fontSize: 16
                            leftPadding: 12
                            rightPadding: 12
                            text: qsTr("Wake Up")
                            hintSource: root.controllerButton("pyramid")
                            hintVisible: delegate.highlighted
                            visible: delegate.modelData.registered && !delegate.modelData.duid && !delegate.modelData.discovered
                            onClicked: delegate.wakeUpHost()
                        }

                        FluxaButton {
                            Layout.fillWidth: true
                            implicitHeight: 46
                            fontSize: 16
                            leftPadding: 12
                            rightPadding: 12
                            text: qsTr("Console PIN")
                            hintSource: "qrc:/icons/l1.svg"
                            hintVisible: delegate.highlighted
                            visible: delegate.modelData.registered
                            onClicked: delegate.setConsolePin()
                        }
                    }
                }

                // Dims the consoles that are not selected (a plain tinted rectangle: no effect needed)
                Rectangle {
                    anchors.fill: parent
                    radius: edge.radius
                    color: "#a0070a14"
                    visible: !delegate.highlighted
                }
            }
        }
    }

    // ---- nothing found yet ----
    Column {
        anchors.centerIn: hostsView
        spacing: 22
        visible: hostsView.count === 0

        Item {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 120
            height: 120

            Rectangle {
                id: pulseRing
                anchors.fill: parent
                radius: width / 2
                color: "transparent"
                border.width: 4
                border.color: FluxaTheme.accent

                ParallelAnimation {
                    running: hostsView.count === 0 && consolePane.visible
                    loops: Animation.Infinite
                    ScaleAnimator { target: pulseRing; from: 0.5; to: 1.0; duration: 1400; easing.type: Easing.OutCubic }
                    OpacityAnimator { target: pulseRing; from: 1.0; to: 0.0; duration: 1400; easing.type: Easing.OutCubic }
                }
            }

            Rectangle {
                anchors.centerIn: parent
                width: 28
                height: 28
                radius: 14
                gradient: FluxaTheme.brand
            }
        }

        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("Looking for your PlayStation…")
            color: FluxaTheme.textPrimary
            font.pixelSize: 30
            font.weight: Font.DemiBold
        }

        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("Turn on Remote Play on your PS5 and keep it on the same network.\nNothing shows up? Add it by hand with Add Manual Host.")
            color: FluxaTheme.textSecondary
            font.pixelSize: 20
        }
    }

    // ---- bottom bar: discovery switch, controller hints, version ----
    Item {
        id: footer
        anchors {
            left: parent.left
            right: parent.right
            bottom: parent.bottom
        }
        height: 84

        FluxaButton {
            anchors {
                left: parent.left
                leftMargin: 24
                verticalCenter: parent.verticalCenter
            }
            checkable: true
            checked: Chiaki.discoveryEnabled
            onToggled: Chiaki.discoveryEnabled = !Chiaki.discoveryEnabled
            text: checked ? qsTr("Discovery on") : qsTr("Discovery off")
            icon.source: "qrc:/icons/discover-" + (checked ? "" : "off-") + "24px.svg"
            icon.width: 28
            icon.height: 28
            fontSize: 18
            implicitHeight: 48
        }

        Row {
            anchors.centerIn: parent
            spacing: 36
            visible: hostsView.count > 0

            Repeater {
                model: [
                    { glyph: "cross", label: qsTr("Play") },
                    { glyph: "pyramid", label: qsTr("Wake up") },
                    { glyph: "box", label: qsTr("Hide / delete") }
                ]
                delegate: Row {
                    required property var modelData
                    spacing: 10

                    Image {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 30
                        height: 30
                        sourceSize: Qt.size(width, height)
                        source: root.controllerButton(parent.modelData.glyph)
                        Accessible.ignored: true
                    }

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: parent.modelData.label
                        color: FluxaTheme.textSecondary
                        font.pixelSize: 18
                    }
                }
            }
        }

        Label {
            anchors {
                right: parent.right
                rightMargin: 24
                verticalCenter: parent.verticalCenter
            }
            text: Qt.application.version
            color: FluxaTheme.textMuted
            font.pixelSize: 16
        }
    }

    // Dims the whole Home screen while the settings panel is open (the popup overlay layer cannot do it here)
    Rectangle {
        anchors.fill: parent
        color: "#b3070a14" // #AARRGGBB: background at about 70%
        visible: fluxaSettings.opened || fluxaSettings.visible
    }
}
