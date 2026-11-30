// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Fluxa stream menu (Ctrl+O while streaming): a bottom sheet of grouped tiles.
//   Session | Frame generation | Picture | Sound and view
// Used by both hosts: the separate overlay window (Vulkan renderer) and the inline overlay.
// Everything is reachable with the keyboard or a gamepad: Left/Right (or Up/Down) move between
// controls, Enter presses, Escape or the menu button closes.
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

FocusScope {
    id: menu

    // The host focuses this when the menu opens
    property Item initialFocusItem: endButton

    signal closeRequested()
    signal displaySettingsRequested()
    signal placeboSettingsRequested()
    signal mainViewRequested()

    readonly property bool connected: Chiaki.session && Chiaki.session.connected
    readonly property bool zoomOn: Chiaki.window.videoMode == ChiakiWindow.VideoMode.Zoom
    readonly property bool customPreset: Chiaki.window.videoPreset == ChiakiWindow.VideoPreset.Custom

    function focusStep(item, forward) {
        const next = item.nextItemInFocusChain(forward);
        if (next)
            next.forceActiveFocus(Qt.TabFocusReason);
    }

    function setPreset(preset) {
        Chiaki.window.videoPreset = preset;
        Chiaki.settings.videoPreset = preset;
    }

    Keys.onMenuPressed: menu.closeRequested()
    Keys.onEscapePressed: menu.closeRequested()
    // Arrow keys that a focused control does not use itself end up here and move the focus
    Keys.onLeftPressed: focusStep(Window.window ? Window.window.activeFocusItem : menu, false)
    Keys.onUpPressed: focusStep(Window.window ? Window.window.activeFocusItem : menu, false)
    Keys.onRightPressed: focusStep(Window.window ? Window.window.activeFocusItem : menu, true)
    Keys.onDownPressed: focusStep(Window.window ? Window.window.activeFocusItem : menu, true)

    // Darkens the lower part of the picture so the tiles stay readable
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#00070a14" }
            GradientStop { position: 0.45; color: "#99070a14" }
            GradientStop { position: 1.0; color: "#f2070a14" }
        }
    }

    RowLayout {
        anchors {
            fill: parent
            leftMargin: 28
            rightMargin: 28
            topMargin: 40
            bottomMargin: 26
        }
        spacing: 16

        // ---- Session ----
        FluxaTile {
            title: qsTr("Session")
            Layout.preferredWidth: 360
            Layout.fillHeight: true

            Label {
                Layout.fillWidth: true
                color: FluxaTheme.textPrimary
                font.pixelSize: 22
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                text: {
                    if (!Chiaki.session)
                        return "";
                    const host = Chiaki.settings.streamerMode ? qsTr("hidden") : Chiaki.session.host;
                    return menu.connected ? qsTr("Connected to %1").arg(host) : qsTr("Connecting to %1").arg(host);
                }
            }

            Label {
                Layout.fillWidth: true
                color: FluxaTheme.textSecondary
                font.pixelSize: 18
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
                visible: Chiaki.session
                text: {
                    if (!Chiaki.session)
                        return "";
                    const loss = (isFinite(Chiaki.session.averagePacketLoss) ? Chiaki.session.averagePacketLoss : 0) * 100;
                    let t = qsTr("%1 Mbps  ·  %2% packet loss").arg(Chiaki.session.measuredBitrate.toFixed(1)).arg(loss.toFixed(1));
                    if (Chiaki.window.droppedFrames)
                        t += "  ·  " + qsTr("%1 dropped").arg(Chiaki.window.droppedFrames);
                    return t;
                }
            }

            Item { Layout.fillHeight: true }

            FluxaButton {
                id: endButton
                Layout.fillWidth: true
                implicitHeight: 52
                fontSize: 18
                focusPolicy: Qt.StrongFocus
                text: Chiaki.session ? qsTr("End stream") : qsTr("Back to consoles")
                onClicked: {
                    if (Chiaki.session)
                        Chiaki.window.close();
                    else
                        menu.mainViewRequested();
                }
            }
        }

        // ---- Frame generation ----
        FluxaTile {
            title: qsTr("Frame generation")
            Layout.preferredWidth: 300
            Layout.fillHeight: true

            Flow {
                Layout.fillWidth: true
                spacing: 8

                Repeater {
                    model: [ { l: qsTr("Off"), v: -1 }, { l: qsTr("Auto"), v: 0 }, { l: "2x", v: 2 }, { l: "3x", v: 3 }, { l: "4x", v: 4 } ]
                    delegate: FluxaButton {
                        required property var modelData
                        id: frameGenButton
                        focusPolicy: Qt.StrongFocus
                        enabled: Fluxa.frameGenAvailable
                        implicitHeight: 48
                        fontSize: 18
                        text: modelData.l
                        active: modelData.v < 0 ? !Fluxa.frameGenRequested : (Fluxa.frameGenRequested && Fluxa.frameGenMultiplier === modelData.v)
                        onClicked: {
                            if (modelData.v < 0) {
                                Fluxa.frameGenRequested = false;
                            } else {
                                Fluxa.frameGenMultiplier = modelData.v;
                                Fluxa.frameGenRequested = true;
                            }
                        }
                    }
                }
            }

            Flow {
                Layout.fillWidth: true
                spacing: 8

                Repeater {
                    model: [ { l: qsTr("Best"), v: 0 }, { l: qsTr("Fast"), v: 1 }, { l: qsTr("Turbo"), v: 2 } ]
                    delegate: FluxaButton {
                        required property var modelData
                        focusPolicy: Qt.StrongFocus
                        enabled: Fluxa.frameGenAvailable
                        implicitHeight: 44
                        fontSize: 17
                        text: modelData.l
                        active: Fluxa.frameGenQuality === modelData.v
                        onClicked: Fluxa.frameGenQuality = modelData.v
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                font.pixelSize: 17
                color: Fluxa.frameGenMode === 2 ? FluxaTheme.warning : (Fluxa.frameGenMode === 1 ? FluxaTheme.success : FluxaTheme.textSecondary)
                text: {
                    if (!Fluxa.frameGenAvailable)
                        return qsTr("Not part of this build");
                    switch (Fluxa.frameGenMode) {
                    case 1: return qsTr("%1x · %2 → %3 fps · load %4%").arg(Fluxa.effectiveMultiplier).arg(Fluxa.fpsIn.toFixed(0)).arg(Fluxa.fpsOut.toFixed(0)).arg(Fluxa.loadPercent);
                    case 2: return qsTr("Paused: too slow for this stream. It tries again soon.");
                    case 3: return qsTr("Could not start. See the log.");
                    default: return qsTr("Pick how many pictures to add. Ctrl+G toggles it any time.");
                    }
                }
            }
            Item { Layout.fillHeight: true }
        }

        // ---- Picture ----
        FluxaTile {
            title: qsTr("Picture")
            Layout.fillWidth: true
            Layout.preferredWidth: 520
            Layout.fillHeight: true

            Flow {
                Layout.fillWidth: true
                spacing: 8

                Repeater {
                    model: [
                        { label: qsTr("Default"), preset: ChiakiWindow.VideoPreset.Default },
                        { label: qsTr("High Quality"), preset: ChiakiWindow.VideoPreset.HighQuality },
                        { label: qsTr("HQ + Spatial"), preset: ChiakiWindow.VideoPreset.HighQualitySpatial },
                        { label: qsTr("HQ + Adv Spatial"), preset: ChiakiWindow.VideoPreset.HighQualityAdvancedSpatial },
                        { label: qsTr("Custom"), preset: ChiakiWindow.VideoPreset.Custom }
                    ]
                    delegate: FluxaButton {
                        required property var modelData
                        implicitHeight: 44
                        fontSize: 16
                        leftPadding: 16
                        rightPadding: 16
                        focusPolicy: Qt.StrongFocus
                        text: modelData.label
                        active: Chiaki.window.videoPreset == modelData.preset
                        onClicked: menu.setPreset(modelData.preset)
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Label {
                    text: qsTr("Sharpening")
                    color: FluxaTheme.textSecondary
                    font.pixelSize: 17
                }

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
                        Fluxa.preset = "custom";
                    }
                    Keys.onUpPressed: menu.focusStep(sharpSlider, false)
                    Keys.onDownPressed: menu.focusStep(sharpSlider, true)
                }

                Label {
                    Layout.preferredWidth: 56
                    horizontalAlignment: Text.AlignRight
                    color: FluxaTheme.textPrimary
                    font.pixelSize: 17
                    text: Fluxa.sharpening <= 0.005 ? qsTr("Off") : Math.round(Fluxa.sharpening * 100) + "%"
                }
            }

            Item { Layout.fillHeight: true }

            RowLayout {
                spacing: 8

                FluxaButton {
                    implicitHeight: 44
                    fontSize: 16
                    leftPadding: 16
                    rightPadding: 16
                    focusPolicy: Qt.StrongFocus
                    text: qsTr("Display")
                    icon.source: "qrc:/icons/settings-20px.svg"
                    icon.width: 22
                    icon.height: 22
                    onClicked: menu.displaySettingsRequested()
                }

                FluxaButton {
                    implicitHeight: 44
                    fontSize: 16
                    leftPadding: 16
                    rightPadding: 16
                    focusPolicy: Qt.StrongFocus
                    visible: menu.customPreset
                    text: qsTr("Placebo")
                    icon.source: "qrc:/icons/settings-20px.svg"
                    icon.width: 22
                    icon.height: 22
                    onClicked: menu.placeboSettingsRequested()
                }

                FluxaButton {
                    implicitHeight: 44
                    fontSize: 16
                    leftPadding: 16
                    rightPadding: 16
                    focusPolicy: Qt.StrongFocus
                    enabled: Fluxa.currentTitleId !== ""
                    // Fluxa.profiles.length makes the label follow saves and deletes
                    text: (Fluxa.profiles.length >= 0 && Fluxa.hasProfile(Fluxa.currentTitleId)) ? qsTr("Update game profile") : qsTr("Save for this game")
                    onClicked: Fluxa.saveProfile(Fluxa.currentTitleId, Fluxa.currentGameName)
                }
            }
        }

        // ---- Sound and view ----
        FluxaTile {
            title: qsTr("Sound and view")
            Layout.preferredWidth: 380
            Layout.fillHeight: true

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Label {
                    text: qsTr("Volume")
                    color: FluxaTheme.textSecondary
                    font.pixelSize: 17
                }

                Slider {
                    id: volumeSlider
                    Layout.fillWidth: true
                    from: 0
                    to: 128
                    stepSize: 1
                    focusPolicy: Qt.StrongFocus
                    value: Chiaki.settings.audioVolume
                    onMoved: Chiaki.settings.audioVolume = value
                    Keys.onUpPressed: menu.focusStep(volumeSlider, false)
                    Keys.onDownPressed: menu.focusStep(volumeSlider, true)
                }

                Label {
                    Layout.preferredWidth: 52
                    horizontalAlignment: Text.AlignRight
                    text: Math.round(volumeSlider.value / 128 * 100) + "%"
                    color: FluxaTheme.textPrimary
                    font.pixelSize: 17
                }
            }

            RowLayout {
                spacing: 8

                FluxaButton {
                    implicitHeight: 44
                    fontSize: 16
                    leftPadding: 16
                    rightPadding: 16
                    focusPolicy: Qt.StrongFocus
                    enabled: menu.connected
                    text: qsTr("Mic")
                    active: Chiaki.session && !Chiaki.session.muted
                    onClicked: Chiaki.session.muted = !Chiaki.session.muted
                }

                FluxaButton {
                    implicitHeight: 44
                    fontSize: 16
                    leftPadding: 16
                    rightPadding: 16
                    focusPolicy: Qt.StrongFocus
                    text: qsTr("Zoom")
                    active: menu.zoomOn
                    onClicked: Chiaki.window.videoMode = menu.zoomOn ? ChiakiWindow.VideoMode.Normal : ChiakiWindow.VideoMode.Zoom
                }

                FluxaButton {
                    implicitHeight: 44
                    fontSize: 16
                    leftPadding: 16
                    rightPadding: 16
                    focusPolicy: Qt.StrongFocus
                    text: qsTr("Stretch")
                    active: Chiaki.window.videoMode == ChiakiWindow.VideoMode.Stretch
                    onClicked: Chiaki.window.videoMode = Chiaki.window.videoMode == ChiakiWindow.VideoMode.Stretch ? ChiakiWindow.VideoMode.Normal : ChiakiWindow.VideoMode.Stretch
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                visible: menu.zoomOn

                Label {
                    text: qsTr("Zoom")
                    color: FluxaTheme.textSecondary
                    font.pixelSize: 17
                }

                Slider {
                    id: zoomSlider
                    Layout.fillWidth: true
                    from: -1
                    to: 4
                    stepSize: 0.01
                    focusPolicy: Qt.StrongFocus
                    value: Chiaki.window.ZoomFactor
                    onMoved: {
                        Chiaki.window.ZoomFactor = value;
                        Chiaki.settings.sZoomFactor = value;
                    }
                    Keys.onUpPressed: menu.focusStep(zoomSlider, false)
                    Keys.onDownPressed: menu.focusStep(zoomSlider, true)
                }

                Label {
                    Layout.preferredWidth: 90
                    horizontalAlignment: Text.AlignRight
                    color: FluxaTheme.textPrimary
                    font.pixelSize: 17
                    text: zoomSlider.value === -1 ? qsTr("No black bars") : qsTr("%1 x").arg((zoomSlider.value >= 0 ? zoomSlider.value + 1 : zoomSlider.value).toFixed(2))
                }
            }

            Item { Layout.fillHeight: true }
        }
    }
}

