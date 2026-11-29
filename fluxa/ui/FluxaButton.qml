// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Fluxa pill button: toolbar actions, console cards, the stream menu.
//   primary: true   brand gradient fill (the main action)
//   flat: true      no fill until hovered
//   active: true    shown as selected (a chosen option); use it instead of `checked` so the
//                   state always follows the value it displays
//   hintSource      controller glyph shown at the left while hintVisible
// Buttons that should be reachable by keyboard or gamepad set  focusPolicy: Qt.StrongFocus  (the
// default, NoFocus, is for screens that move focus themselves, like the Home cards).
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Controls.impl

Button {
    id: control

    property bool primary: false
    property bool active: false
    property url hintSource
    property bool hintVisible: false
    property int fontSize: 20

    // Lit = filled with the brand gradient: the main action, or whatever has keyboard/gamepad focus
    readonly property bool lit: control.primary || control.visualFocus

    focusPolicy: Qt.NoFocus
    icon.color: lit ? "white" : FluxaTheme.textPrimary // tint single-colour icons to match the text
    implicitHeight: 56
    leftPadding: 24
    rightPadding: 24
    font.pixelSize: fontSize
    font.weight: Font.DemiBold

    Keys.onReturnPressed: control.click()
    Keys.onEnterPressed: control.click()

    contentItem: Row {
        spacing: 10

        Image {
            anchors.verticalCenter: parent.verticalCenter
            visible: control.hintVisible && control.hintSource.toString() !== ""
            source: control.hintSource
            width: 28
            height: 28
            sourceSize: Qt.size(width, height)
        }

        IconLabel {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            display: control.display
            icon: control.icon
            text: control.text
            font: control.font
            color: control.lit ? "white" : FluxaTheme.textPrimary
        }
    }

    background: Rectangle {
        radius: height / 2
        gradient: control.lit && control.enabled ? FluxaTheme.brand : null
        color: {
            if (control.lit)
                return FluxaTheme.accent;
            if (control.active)
                return Qt.rgba(FluxaTheme.accent.r, FluxaTheme.accent.g, FluxaTheme.accent.b, 0.30);
            if (control.down || control.hovered)
                return FluxaTheme.surface3;
            return control.flat ? "transparent" : FluxaTheme.surface2;
        }
        border.width: (control.flat && !control.active && !control.visualFocus) || control.primary ? 0 : 1
        border.color: control.visualFocus ? FluxaTheme.glow : (control.active ? FluxaTheme.accent : FluxaTheme.border)
        opacity: control.enabled ? 1.0 : 0.4
        scale: control.down ? 0.96 : 1.0

        Behavior on color { ColorAnimation { duration: FluxaTheme.durationFast } }
        Behavior on scale { NumberAnimation { duration: FluxaTheme.durationFast; easing.type: FluxaTheme.easing } }
    }
}
