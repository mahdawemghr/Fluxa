// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Fluxa look: dark, bold, blue-to-purple. The single place for colours, sizes and motion.
// Use it as FluxaTheme.<name> after:  import "qrc:/fluxa/ui"
pragma Singleton

import QtQuick

QtObject {
    // Surfaces, darkest to lightest
    readonly property color background: "#070a14"
    readonly property color surface1: "#0e1322"
    readonly property color surface2: "#151b30"
    readonly property color surface3: "#1d2542"
    readonly property color border: "#2b3560"

    // Text
    readonly property color textPrimary: "#eef1ff"
    readonly property color textSecondary: "#a3acd6"
    readonly property color textMuted: "#6c76a3"

    // Brand: electric blue to violet. "accent" is the single colour for Material built-ins
    // (sliders, switches, focus rings) and sits between the two.
    readonly property color blue: "#4f9bff"
    readonly property color purple: "#9b5cff"
    readonly property color accent: "#7a7bff"
    readonly property color glow: "#6f6bff"

    // Status
    readonly property color success: "#34d399"
    readonly property color warning: "#fbbf24"
    readonly property color danger: "#f87171"

    // Shared gradient for focus, primary actions and hero areas (left blue to right purple)
    readonly property Gradient brand: Gradient {
        orientation: Gradient.Horizontal
        GradientStop { position: 0.0; color: "#4f9bff" }
        GradientStop { position: 1.0; color: "#9b5cff" }
    }
    // Darker, calmer version for large areas (cards, banners)
    readonly property Gradient brandDeep: Gradient {
        orientation: Gradient.Horizontal
        GradientStop { position: 0.0; color: "#1b3a7a" }
        GradientStop { position: 1.0; color: "#47267f" }
    }

    // Shape and spacing
    readonly property int radiusLarge: 20
    readonly property int radius: 12
    readonly property int radiusSmall: 8
    readonly property int spacing: 16
    readonly property int spacingSmall: 8

    // Motion (milliseconds). Short and decisive: this is a game launcher, not a document.
    readonly property int durationFast: 110
    readonly property int durationNormal: 200
    readonly property int durationSlow: 360
    readonly property int easing: Easing.OutCubic
}
