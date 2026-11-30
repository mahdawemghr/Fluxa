// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Fluxa presets: one place that says what "Performance", "Balanced" and "Quality" mean.
//
//   Performance  Fast picture path, no frame generation, no sharpening. Lowest delay.
//   Balanced     High quality scaling, no frame generation, light sharpening.
//   Quality      Spatial upscaler, frame generation on Auto (fills the screen), a little sharpening.
//                Adds about one frame of delay, so it suits slower games.
//
// Used by the settings page, the Home screen (per-game profiles) and the first-launch check.
pragma Singleton

import QtQuick

import org.streetpea.chiaking

QtObject {
    readonly property var names: ["performance", "balanced", "quality"]

    function title(name) {
        switch (name) {
        case "performance": return qsTr("Performance");
        case "balanced": return qsTr("Balanced");
        case "quality": return qsTr("Quality");
        default: return qsTr("Custom");
        }
    }

    function videoPresetFor(name) {
        switch (name) {
        case "performance": return ChiakiWindow.VideoPreset.Fast;
        case "quality": return ChiakiWindow.VideoPreset.HighQualitySpatial;
        default: return ChiakiWindow.VideoPreset.HighQuality;
        }
    }

    function sharpeningFor(name) {
        switch (name) {
        case "performance": return 0.0;
        case "quality": return 0.15; // the spatial upscaler (FSR) already sharpens, so this adds only a little
        default: return 0.2;
        }
    }

    function frameGenFor(name) {
        return name === "quality" && Fluxa.frameGenAvailable;
    }

    // Only the Chiaki-ng part (used when a game profile is applied: its Fluxa values are applied by the bridge)
    function applyVideoPreset(name) {
        const preset = videoPresetFor(name);
        Chiaki.window.videoPreset = preset;
        Chiaki.settings.videoPreset = preset;
    }

    function apply(name) {
        applyVideoPreset(name);
        Fluxa.sharpening = sharpeningFor(name);
        if (frameGenFor(name)) {
            Fluxa.frameGenMultiplier = 0;
            Fluxa.frameGenQuality = 0;
        }
        Fluxa.frameGenRequested = frameGenFor(name);
        Fluxa.preset = name;
    }

    // First-launch GPU check: what to suggest for this PC. Frame generation picks its own speed from a
    // benchmark of the card, so NVIDIA and AMD both get Quality (it steps down by itself if the card is
    // slower); Intel and unknown cards start without frame generation. "Test my graphics card" in the
    // settings gives an exact answer for any card.
    function recommendation() {
        if (Chiaki.window.nvidiaCard || Chiaki.window.amdCard)
            return "quality";
        return "performance";
    }

    function gpuDescription() {
        if (Chiaki.window.nvidiaCard)
            return qsTr("NVIDIA graphics card detected");
        if (Chiaki.window.amdCard)
            return qsTr("AMD graphics card detected");
        return qsTr("Graphics card not recognised (Intel or other)");
    }
}
