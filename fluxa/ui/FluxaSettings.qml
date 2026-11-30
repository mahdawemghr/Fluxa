// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Fluxa settings: GPU check, presets, frame generation, sharpening, per-game profiles.
// A panel over the current screen. Keyboard and gamepad: Up/Down/Left/Right move between controls,
// Enter presses, Escape closes. The panel scrolls to keep the focused control in view.
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

Popup {
    id: panel

    // Sized from `root` (the main screen), like upstream's own popups: Overlay.overlay has no size in this app
    parent: Overlay.overlay
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    width: Math.min(1240, root.width - 80)
    height: root.height - 80
    x: Math.round((root.width - width) / 2)
    y: Math.round((root.height - height) / 2)
    padding: 0

    enter: Transition {
        NumberAnimation { property: "scale"; from: 0.96; to: 1.0; duration: FluxaTheme.durationNormal; easing.type: FluxaTheme.easing }
    }

    function focusStep(item, forward) {
        const next = item.nextItemInFocusChain(forward);
        if (next)
            next.forceActiveFocus(Qt.TabFocusReason);
    }

    // Keeps the focused control inside the visible part of the scrolling area
    function ensureVisible(item) {
        if (!item || !flick.contentItem)
            return;
        const p = item.mapToItem(flick.contentItem, 0, 0);
        if (p.y < flick.contentY + 8)
            flick.contentY = Math.max(0, p.y - 24);
        else if (p.y + item.height > flick.contentY + flick.height - 8)
            flick.contentY = Math.min(flick.contentHeight - flick.height, p.y + item.height - flick.height + 24);
    }

    function describePreset(name) {
        switch (name) {
        case "performance": return qsTr("Lowest delay. Fast scaling, no frame generation, no sharpening. For fast games.");
        case "balanced": return qsTr("Clean picture with light sharpening. No frame generation, no extra delay.");
        case "quality": return qsTr("Spatial upscaler, a little sharpening and frame generation that fills your screen. Adds about one frame of delay.");
        default: return "";
        }
    }

    readonly property var multiplierChoices: [
        { label: qsTr("Off"), value: -1 },
        { label: qsTr("Auto"), value: 0 },
        { label: "2x", value: 2 },
        { label: "3x", value: 3 },
        { label: "4x", value: 4 }
    ]
    readonly property var qualityChoices: [
        { label: qsTr("Best"), value: 0 },
        { label: qsTr("Fast"), value: 1 },
        { label: qsTr("Turbo"), value: 2 }
    ]

    function scaleName(scale) {
        return scale === 0 ? qsTr("Best") : (scale >= 720 ? qsTr("Fast (720p)") : qsTr("Turbo (540p)"));
    }

    // The stream size the speed test uses: the PS5 setting for streaming at home (1 = 360p ... 4 = 1080p)
    function streamSize() {
        switch (Chiaki.settings.resolutionLocalPS5) {
        case 1: return Qt.size(640, 360);
        case 2: return Qt.size(960, 540);
        case 3: return Qt.size(1280, 720);
        default: return Qt.size(1920, 1080);
        }
    }

    function chooseMultiplier(value) {
        if (value < 0) {
            Fluxa.frameGenRequested = false;
        } else {
            Fluxa.frameGenMultiplier = value;
            Fluxa.frameGenRequested = true;
        }
        markCustom();
    }

    function applyAdvice(advice) {
        Fluxa.frameGenMultiplier = advice.multiplier;
        Fluxa.frameGenQuality = advice.quality;
        Fluxa.frameGenRequested = true;
        markCustom();
    }

    // Changing something by hand means the picture no longer matches a preset
    function markCustom() {
        Fluxa.preset = "custom";
    }

    onOpened: {
        flick.contentY = 0;
        closeButton.forceActiveFocus(Qt.TabFocusReason);
    }

    // A Popup is not an Item: the window comes from the overlay it sits in
    Connections {
        target: panel.parent ? panel.parent.Window.window : null
        function onActiveFocusItemChanged() {
            if (panel.opened)
                panel.ensureVisible(panel.parent.Window.window.activeFocusItem);
        }
    }

    background: Rectangle {
        radius: FluxaTheme.radiusLarge + 8
        color: FluxaTheme.surface1
        border.width: 1
        border.color: FluxaTheme.border
    }

    // Dims everything behind the panel (#AARRGGBB: background at about 70%); sized from root like the panel
    Overlay.modal: Rectangle {
        width: root.width
        height: root.height
        color: "#b3070a14"
    }

    contentItem: ColumnLayout {
        spacing: 0

        // Arrow keys that a focused control does not use itself move the focus
        Keys.onLeftPressed: panel.focusStep(Window.window.activeFocusItem, false)
        Keys.onUpPressed: panel.focusStep(Window.window.activeFocusItem, false)
        Keys.onRightPressed: panel.focusStep(Window.window.activeFocusItem, true)
        Keys.onDownPressed: panel.focusStep(Window.window.activeFocusItem, true)

        // ---- header ----
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 28
            Layout.bottomMargin: 12

            ColumnLayout {
                spacing: 2

                Label {
                    text: qsTr("Fluxa settings")
                    color: FluxaTheme.textPrimary
                    font.pixelSize: 34
                    font.weight: Font.Bold
                }

                Label {
                    text: qsTr("Saved automatically in %1").arg(Fluxa.settingsFilePath())
                    color: FluxaTheme.textMuted
                    font.pixelSize: 14
                    elide: Text.ElideMiddle
                    Layout.maximumWidth: 900
                }
            }

            Item { Layout.fillWidth: true }

            FluxaButton {
                id: closeButton
                text: qsTr("Close")
                focusPolicy: Qt.StrongFocus
                implicitHeight: 52
                onClicked: panel.close()
            }
        }

        Flickable {
            id: flick
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: width
            contentHeight: sections.implicitHeight + 40
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { }

            ColumnLayout {
                id: sections
                x: 28
                width: flick.width - 56
                spacing: 16

                // ---- Your PC (first-launch GPU check) ----
                FluxaTile {
                    title: qsTr("Your PC")
                    Layout.fillWidth: true
                    implicitHeight: pcColumn.implicitHeight + 70

                    ColumnLayout {
                        id: pcColumn
                        Layout.fillWidth: true
                        spacing: 10

                        Label {
                            text: FluxaPresets.gpuDescription()
                            color: FluxaTheme.textPrimary
                            font.pixelSize: 20
                            font.weight: Font.DemiBold
                        }

                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            color: FluxaTheme.textSecondary
                            font.pixelSize: 17
                            text: qsTr("Suggested preset: %1. %2").arg(FluxaPresets.title(FluxaPresets.recommendation())).arg(panel.describePreset(FluxaPresets.recommendation()))
                        }

                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            color: FluxaTheme.textMuted
                            font.pixelSize: 15
                            visible: !Chiaki.window.nvidiaCard
                            text: qsTr("Frame generation has only been measured on an NVIDIA RTX card so far. On other cards it may run slower; Fluxa switches it off by itself when it cannot keep up.")
                        }

                        FluxaButton {
                            focusPolicy: Qt.StrongFocus
                            primary: true
                            implicitHeight: 52
                            fontSize: 18
                            text: qsTr("Use the suggested preset")
                            onClicked: {
                                FluxaPresets.apply(FluxaPresets.recommendation());
                                Fluxa.gpuCheckDone = true;
                            }
                        }
                    }
                }

                // ---- Presets ----
                FluxaTile {
                    title: qsTr("Preset")
                    Layout.fillWidth: true
                    implicitHeight: 220

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 16

                        Repeater {
                            model: FluxaPresets.names
                            delegate: ColumnLayout {
                                required property string modelData
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                Layout.alignment: Qt.AlignTop
                                spacing: 8

                                FluxaButton {
                                    Layout.fillWidth: true
                                    implicitHeight: 56
                                    fontSize: 20
                                    focusPolicy: Qt.StrongFocus
                                    text: FluxaPresets.title(modelData)
                                    active: Fluxa.preset === modelData
                                    onClicked: {
                                        FluxaPresets.apply(modelData);
                                        Fluxa.gpuCheckDone = true;
                                    }
                                }

                                Label {
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    color: FluxaTheme.textSecondary
                                    font.pixelSize: 16
                                    text: panel.describePreset(modelData)
                                }
                            }
                        }
                    }

                    Label {
                        visible: Fluxa.preset === "custom"
                        color: FluxaTheme.warning
                        font.pixelSize: 16
                        text: qsTr("You changed something by hand, so no preset is selected.")
                    }
                }

                // ---- Frame generation ----
                FluxaTile {
                    title: qsTr("Frame generation")
                    Layout.fillWidth: true
                    implicitHeight: fgColumn.implicitHeight + 70

                    ColumnLayout {
                        id: fgColumn
                        Layout.fillWidth: true
                        spacing: 12

                        Label {
                            text: qsTr("Pictures per real frame")
                            color: FluxaTheme.textSecondary
                            font.pixelSize: 16
                        }

                        Flow {
                            Layout.fillWidth: true
                            spacing: 10

                            Repeater {
                                model: panel.multiplierChoices
                                delegate: FluxaButton {
                                    required property var modelData
                                    focusPolicy: Qt.StrongFocus
                                    enabled: Fluxa.frameGenAvailable
                                    implicitHeight: 48
                                    fontSize: 18
                                    text: modelData.label
                                    active: modelData.value < 0 ? !Fluxa.frameGenRequested : (Fluxa.frameGenRequested && Fluxa.frameGenMultiplier === modelData.value)
                                    onClicked: panel.chooseMultiplier(modelData.value)
                                }
                            }
                        }

                        Label {
                            text: qsTr("Quality of the new pictures (the best it may start with)")
                            color: FluxaTheme.textSecondary
                            font.pixelSize: 16
                        }

                        Flow {
                            Layout.fillWidth: true
                            spacing: 10

                            Repeater {
                                model: panel.qualityChoices
                                delegate: FluxaButton {
                                    required property var modelData
                                    focusPolicy: Qt.StrongFocus
                                    enabled: Fluxa.frameGenAvailable
                                    implicitHeight: 48
                                    fontSize: 18
                                    text: modelData.label
                                    active: Fluxa.frameGenQuality === modelData.value
                                    onClicked: {
                                        Fluxa.frameGenQuality = modelData.value;
                                        panel.markCustom();
                                    }
                                }
                            }

                            FluxaButton {
                                focusPolicy: Qt.StrongFocus
                                enabled: Fluxa.frameGenAvailable
                                implicitHeight: 48
                                fontSize: 18
                                active: Fluxa.startWithFrameGen
                                text: qsTr("Start with it on")
                                onClicked: Fluxa.startWithFrameGen = !Fluxa.startWithFrameGen
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            font.pixelSize: 16
                            color: !Fluxa.frameGenAvailable ? FluxaTheme.warning : (Fluxa.frameGenMode === 2 ? FluxaTheme.warning : (Fluxa.frameGenMode === 1 ? FluxaTheme.success : FluxaTheme.textSecondary))
                            text: {
                                if (!Fluxa.frameGenAvailable)
                                    return qsTr("This build does not include frame generation.");
                                if (Fluxa.frameGenMode === 1) {
                                    let t = qsTr("Generating now: %1x, %2 quality, %3 \u2192 %4 fps, using %5% of the frame time.").arg(Fluxa.effectiveMultiplier).arg(panel.scaleName(Fluxa.effectiveScale)).arg(Fluxa.fpsIn.toFixed(0)).arg(Fluxa.fpsOut.toFixed(0)).arg(Fluxa.loadPercent);
                                    if (Fluxa.frameGenMultiplier >= 2 && Fluxa.effectiveMultiplier < Fluxa.frameGenMultiplier)
                                        t += " " + qsTr("It stepped down from %1x because this PC could not keep up.").arg(Fluxa.frameGenMultiplier);
                                    return t;
                                }
                                if (Fluxa.frameGenMode === 2)
                                    return qsTr("Paused: it could not keep up with the stream even at the lowest step. It tries again by itself.");
                                return qsTr("Adds pictures between the real frames. Auto fills your screen (%1 Hz). Costs about one frame of delay (17 ms at 60 fps). Ctrl+G turns it on or off any time during a stream.").arg(Fluxa.refreshRate > 0 ? Fluxa.refreshRate : qsTr("unknown"));
                            }
                        }

                        // ---- the graphics card test ----
                        RowLayout {
                            spacing: 14
                            visible: Fluxa.frameGenAvailable

                            FluxaButton {
                                focusPolicy: Qt.StrongFocus
                                implicitHeight: 48
                                fontSize: 17
                                enabled: !Fluxa.gpuTest.running
                                text: Fluxa.gpuTest.running ? qsTr("Testing\u2026") : qsTr("Test my graphics card")
                                onClicked: {
                                    const size = panel.streamSize();
                                    Fluxa.gpuTest.start(size.width, size.height, Chiaki.settings.fpsLocalPS5, Fluxa.refreshRate);
                                }
                            }

                            ProgressBar {
                                Layout.preferredWidth: 220
                                visible: Fluxa.gpuTest.running
                                indeterminate: true
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            visible: Fluxa.gpuTest.hasResult && !Fluxa.gpuTest.running

                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                color: FluxaTheme.danger
                                font.pixelSize: 16
                                visible: !!Fluxa.gpuTest.result.error
                                text: Fluxa.gpuTest.result.error ? Fluxa.gpuTest.result.error : ""
                            }

                            Label {
                                visible: !Fluxa.gpuTest.result.error
                                color: FluxaTheme.textPrimary
                                font.pixelSize: 16
                                text: qsTr("Time to make one new picture: %1 ms at %2\u00d7%3, %4 ms at 720p, %5 ms at 540p").arg(Number(Fluxa.gpuTest.result.msNative).toFixed(1)).arg(Fluxa.gpuTest.result.width).arg(Fluxa.gpuTest.result.height).arg(Number(Fluxa.gpuTest.result.ms720).toFixed(1)).arg(Number(Fluxa.gpuTest.result.ms540).toFixed(1))
                            }

                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                visible: !Fluxa.gpuTest.result.error
                                color: Fluxa.gpuTest.result.advice && Fluxa.gpuTest.result.advice.possible ? FluxaTheme.success : FluxaTheme.warning
                                font.pixelSize: 17
                                font.weight: Font.DemiBold
                                text: Fluxa.gpuTest.result.advice ? Fluxa.gpuTest.result.advice.text : ""
                            }

                            FluxaButton {
                                focusPolicy: Qt.StrongFocus
                                implicitHeight: 48
                                fontSize: 17
                                visible: !Fluxa.gpuTest.result.error && Fluxa.gpuTest.result.advice && Fluxa.gpuTest.result.advice.possible
                                text: qsTr("Use this setting")
                                onClicked: panel.applyAdvice(Fluxa.gpuTest.result.advice)
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 14
                            enabled: Fluxa.frameGenAvailable

                            Label {
                                text: qsTr("Scene-cut sensitivity")
                                color: FluxaTheme.textSecondary
                                font.pixelSize: 17
                            }

                            Slider {
                                id: cutSlider
                                Layout.fillWidth: true
                                from: 0.1
                                to: 0.9
                                stepSize: 0.05
                                focusPolicy: Qt.StrongFocus
                                // Left = fewer cuts detected, right = more. The saved value is the opposite way round
                                // (a higher threshold detects fewer cuts), so the slider shows 1 - threshold
                                value: 1.0 - Fluxa.sceneCutThreshold
                                onMoved: Fluxa.sceneCutThreshold = 1.0 - value
                                Keys.onUpPressed: panel.focusStep(cutSlider, false)
                                Keys.onDownPressed: panel.focusStep(cutSlider, true)
                            }

                            Label {
                                Layout.preferredWidth: 60
                                horizontalAlignment: Text.AlignRight
                                color: FluxaTheme.textPrimary
                                font.pixelSize: 17
                                text: Math.round(cutSlider.value * 100) + "%"
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            color: FluxaTheme.textMuted
                            font.pixelSize: 14
                            text: qsTr("When the picture changes completely between two frames (a cut), no in-between picture is made, so nothing ghosts. Raise it if cuts still ghost; lower it if fast action loses its smoothness.")
                        }
                    }
                }

                // ---- Screen ----
                FluxaTile {
                    title: qsTr("Screen")
                    Layout.fillWidth: true
                    implicitHeight: screenColumn.implicitHeight + 70

                    ColumnLayout {
                        id: screenColumn
                        Layout.fillWidth: true
                        spacing: 12

                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            color: FluxaTheme.textSecondary
                            font.pixelSize: 16
                            text: Fluxa.screens.length > 1
                                  ? qsTr("Choose which screen the Fluxa window uses. Frame generation set to Auto fills the refresh rate of that screen (%1 Hz now).").arg(Fluxa.refreshRate)
                                  : qsTr("Only one screen was found (%1 Hz). With more than one, you can pick the one Fluxa should use here.").arg(Fluxa.refreshRate)
                        }

                        Flow {
                            Layout.fillWidth: true
                            spacing: 10

                            FluxaButton {
                                focusPolicy: Qt.StrongFocus
                                implicitHeight: 52
                                fontSize: 17
                                active: Fluxa.preferredScreen === ""
                                text: qsTr("Automatic")
                                onClicked: Fluxa.preferredScreen = ""
                            }

                            Repeater {
                                model: Fluxa.screens
                                delegate: FluxaButton {
                                    required property var modelData
                                    focusPolicy: Qt.StrongFocus
                                    implicitHeight: 52
                                    fontSize: 17
                                    active: Fluxa.preferredScreen === modelData.name
                                    text: qsTr("%1  %2\u00d7%3 at %4 Hz").arg(modelData.label).arg(modelData.width).arg(modelData.height).arg(modelData.refreshRate) + (modelData.primary ? qsTr("  (main)") : "") + (modelData.current ? qsTr("  \u2022 in use") : "")
                                    onClicked: {
                                        Fluxa.preferredScreen = modelData.name;
                                        Chiaki.window.moveToScreen(modelData.name);
                                    }
                                }
                            }
                        }
                    }
                }
                // ---- Sharpening ----
                FluxaTile {
                    title: qsTr("Sharpening")
                    Layout.fillWidth: true
                    implicitHeight: 170

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 14

                        Slider {
                            id: sharpSlider
                            Layout.fillWidth: true
                            from: 0
                            to: 1
                            stepSize: 0.05
                            focusPolicy: Qt.StrongFocus
                            value: Fluxa.sharpening
                            onMoved: {
                                Fluxa.sharpening = value;
                                panel.markCustom();
                            }
                            Keys.onUpPressed: panel.focusStep(sharpSlider, false)
                            Keys.onDownPressed: panel.focusStep(sharpSlider, true)
                        }

                        Label {
                            Layout.preferredWidth: 80
                            horizontalAlignment: Text.AlignRight
                            color: FluxaTheme.textPrimary
                            font.pixelSize: 20
                            font.weight: Font.DemiBold
                            text: Fluxa.sharpening <= 0.005 ? qsTr("Off") : Math.round(Fluxa.sharpening * 100) + "%"
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        color: FluxaTheme.textMuted
                        font.pixelSize: 14
                        text: qsTr("Makes edges crisper while the picture is drawn. No extra delay. Sharpens less where edges are already strong, so it does not draw halos.")
                    }
                }

                // ---- Network (M7) ----
                FluxaTile {
                    title: qsTr("Network")
                    Layout.fillWidth: true
                    implicitHeight: netColumn.implicitHeight + 70

                    ColumnLayout {
                        id: netColumn
                        Layout.fillWidth: true
                        spacing: 10

                        // The console to test: the first one with an address
                        readonly property var host: {
                            const hosts = Chiaki.hosts;
                            for (let i = 0; i < hosts.length; i++) {
                                if (hosts[i].address && hosts[i].display)
                                    return hosts[i];
                            }
                            return null;
                        }
                        readonly property var net: Fluxa.network
                        property bool applied: false

                        function applyRecommendation() {
                            const r = net.recommendation;
                            if (host && host.ps5) {
                                Chiaki.settings.resolutionLocalPS5 = r.resolution;
                                Chiaki.settings.fpsLocalPS5 = r.fps;
                                Chiaki.settings.bitrateLocalPS5 = r.bitrateMbps * 1000;
                            } else {
                                Chiaki.settings.resolutionLocalPS4 = r.resolution;
                                Chiaki.settings.fpsLocalPS4 = r.fps;
                                Chiaki.settings.bitrateLocalPS4 = r.bitrateMbps * 1000;
                            }
                            applied = true;
                        }

                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            color: FluxaTheme.textSecondary
                            font.pixelSize: 16
                            text: netColumn.host
                                  ? qsTr("Tests the connection between this PC and %1 (%2) and suggests resolution, frame rate and bitrate for streaming at home. Takes a few seconds.").arg(netColumn.host.name).arg(Chiaki.settings.streamerMode ? qsTr("hidden") : netColumn.host.address)
                                  : qsTr("No console found yet. Turn on your PlayStation and wait for it to appear on the Home screen.")
                        }

                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            color: FluxaTheme.warning
                            font.pixelSize: 16
                            visible: netColumn.host && netColumn.host.state === "standby"
                            text: qsTr("The console is in rest mode. Wake it first (Wake and Play on the Home screen), otherwise the result is only a rough guess.")
                        }

                        RowLayout {
                            spacing: 14

                            FluxaButton {
                                focusPolicy: Qt.StrongFocus
                                primary: true
                                implicitHeight: 52
                                fontSize: 18
                                enabled: netColumn.host && !netColumn.net.running
                                text: netColumn.net.running ? qsTr("Testing\u2026") : qsTr("Test network")
                                onClicked: {
                                    netColumn.applied = false;
                                    netColumn.net.start(netColumn.host.address);
                                }
                            }

                            ProgressBar {
                                Layout.preferredWidth: 260
                                visible: netColumn.net.running
                                value: netColumn.net.progress
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            visible: netColumn.net.hasResult && !netColumn.net.running

                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                color: FluxaTheme.danger
                                font.pixelSize: 17
                                visible: !netColumn.net.report.ok
                                text: netColumn.net.report.error
                            }

                            Label {
                                visible: netColumn.net.report.ok
                                color: FluxaTheme.textPrimary
                                font.pixelSize: 17
                                text: qsTr("This PC: %1 (%2, %3 Mbps)").arg(netColumn.net.report.adapterName).arg(netColumn.net.report.wireless ? qsTr("Wi-Fi") : qsTr("cable")).arg(Math.round(netColumn.net.report.linkMbps))
                            }

                            Label {
                                visible: netColumn.net.report.ok
                                color: FluxaTheme.textPrimary
                                font.pixelSize: 17
                                text: qsTr("Delay %1 ms (jitter %2 ms), %3% of packets lost").arg(netColumn.net.report.avgMs.toFixed(1)).arg(netColumn.net.report.jitterMs.toFixed(1)).arg(netColumn.net.report.lossPercent.toFixed(1))
                            }

                            Label {
                                visible: netColumn.net.report.ok
                                color: FluxaTheme.textPrimary
                                font.pixelSize: 17
                                text: {
                                    if (netColumn.net.report.capacityKnown)
                                        return qsTr("Speed to the console: about %1 Mbps").arg(Math.round(netColumn.net.report.capacityMbps));
                                    return netColumn.net.report.reliable ? qsTr("Speed to the console: faster than this test can measure") : qsTr("Speed to the console: not measured (it answered too slowly)");
                                }
                            }

                            Label {
                                Layout.fillWidth: true
                                visible: netColumn.net.report.ok
                                wrapMode: Text.WordWrap
                                color: netColumn.net.report.reliable ? FluxaTheme.success : FluxaTheme.warning
                                font.pixelSize: 17
                                font.weight: Font.DemiBold
                                text: netColumn.net.recommendation.reason
                            }

                            RowLayout {
                                visible: netColumn.net.report.ok
                                spacing: 14

                                FluxaButton {
                                    focusPolicy: Qt.StrongFocus
                                    implicitHeight: 48
                                    fontSize: 17
                                    text: qsTr("Use these settings")
                                    onClicked: netColumn.applyRecommendation()
                                }

                                Label {
                                    visible: netColumn.applied
                                    color: FluxaTheme.success
                                    font.pixelSize: 16
                                    text: qsTr("Applied for streaming at home. Reconnect for it to take effect.")
                                }
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            color: FluxaTheme.textMuted
                            font.pixelSize: 14
                            text: qsTr("Playing away from home: sign in to PSN in the Config section of the settings (the gear on the Home screen). Streaming over the internet then works without opening any router ports.")
                        }
                    }
                }

                // ---- Controls (M10) ----
                FluxaTile {
                    title: qsTr("Controls")
                    Layout.fillWidth: true
                    implicitHeight: controlsColumn.implicitHeight + 70

                    ColumnLayout {
                        id: controlsColumn
                        Layout.fillWidth: true
                        spacing: 12

                        Flow {
                            Layout.fillWidth: true
                            spacing: 10

                            FluxaButton {
                                focusPolicy: Qt.StrongFocus
                                implicitHeight: 48
                                fontSize: 17
                                active: Chiaki.settings.keyboardEnabled
                                text: qsTr("Keyboard as controller")
                                onClicked: Chiaki.settings.keyboardEnabled = !Chiaki.settings.keyboardEnabled
                            }

                            FluxaButton {
                                focusPolicy: Qt.StrongFocus
                                implicitHeight: 48
                                fontSize: 17
                                active: Chiaki.settings.mouseTouchEnabled
                                text: qsTr("Mouse as touchpad")
                                onClicked: Chiaki.settings.mouseTouchEnabled = !Chiaki.settings.mouseTouchEnabled
                            }

                            FluxaButton {
                                focusPolicy: Qt.StrongFocus
                                implicitHeight: 48
                                fontSize: 17
                                active: Chiaki.settings.startMicUnmuted
                                text: qsTr("Start with mic on")
                                onClicked: Chiaki.settings.startMicUnmuted = !Chiaki.settings.startMicUnmuted
                            }

                            FluxaButton {
                                focusPolicy: Qt.StrongFocus
                                implicitHeight: 48
                                fontSize: 17
                                text: qsTr("Controller mapping\u2026")
                                onClicked: {
                                    panel.close();
                                    root.showControllerMappingDialog();
                                }
                            }
                        }

                        Label {
                            visible: Chiaki.settings.availableAudioInDevices.length > 0
                            text: qsTr("Microphone")
                            color: FluxaTheme.textSecondary
                            font.pixelSize: 16
                        }

                        Flow {
                            Layout.fillWidth: true
                            spacing: 8
                            visible: Chiaki.settings.availableAudioInDevices.length > 0

                            Repeater {
                                model: Chiaki.settings.availableAudioInDevices
                                delegate: FluxaButton {
                                    required property string modelData
                                    focusPolicy: Qt.StrongFocus
                                    implicitHeight: 44
                                    fontSize: 16
                                    leftPadding: 16
                                    rightPadding: 16
                                    text: modelData
                                    active: Chiaki.settings.audioInDevice === modelData
                                    onClicked: Chiaki.settings.audioInDevice = modelData
                                }
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            color: FluxaTheme.textMuted
                            font.pixelSize: 14
                            text: qsTr("While streaming: Ctrl+O menu, Ctrl+G frame generation, Ctrl+M mic, Ctrl+Z zoom, Ctrl+S stretch, F11 fullscreen, Ctrl+Q quit. Esc is the PS button.")
                        }
                    }
                }
                // ---- Game profiles ----
                FluxaTile {
                    title: qsTr("Game profiles")
                    Layout.fillWidth: true
                    implicitHeight: profilesColumn.implicitHeight + 70

                    ColumnLayout {
                        id: profilesColumn
                        Layout.fillWidth: true
                        spacing: 10

                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            color: FluxaTheme.textMuted
                            font.pixelSize: 15
                            text: Fluxa.profiles.length > 0
                                  ? qsTr("These settings are applied automatically when you connect while the game is running on the console.")
                                  : qsTr("No profiles yet. Open the stream menu (Ctrl+O) while a game is running and choose \"Save for this game\".")
                        }

                        Repeater {
                            model: Fluxa.profiles
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                spacing: 12

                                Label {
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                    color: FluxaTheme.textPrimary
                                    font.pixelSize: 18
                                    font.weight: Font.DemiBold
                                    text: modelData.name
                                }

                                Label {
                                    color: FluxaTheme.textSecondary
                                    font.pixelSize: 16
                                    text: qsTr("%1  ·  frame generation %2  ·  sharpening %3%").arg(FluxaPresets.title(modelData.preset)).arg(modelData.frameGen ? qsTr("on") : qsTr("off")).arg(Math.round(modelData.sharpening * 100))
                                }

                                FluxaButton {
                                    focusPolicy: Qt.StrongFocus
                                    implicitHeight: 44
                                    fontSize: 16
                                    leftPadding: 16
                                    rightPadding: 16
                                    text: qsTr("Delete")
                                    onClicked: Fluxa.deleteProfile(modelData.titleId)
                                }
                            }
                        }
                    }
                }

                Item { Layout.preferredHeight: 8 }
            }
        }
    }
}

