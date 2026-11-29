import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import "qrc:/fluxa/ui"

Button {
    id: control
    property bool firstInFocusChain: false
    property bool lastInFocusChain: false
    property bool sendOutput: false

    // Fluxa look: dark surface; brand gradient and a glowing edge when focused
    background: Rectangle {
        implicitWidth: 100
        implicitHeight: 48
        radius: FluxaTheme.radius
        gradient: control.visualFocus && control.enabled ? FluxaTheme.brand : null
        color: {
            if (control.visualFocus)
                return FluxaTheme.accent;
            if (control.down)
                return FluxaTheme.surface3;
            if (control.hovered)
                return control.flat ? FluxaTheme.surface2 : FluxaTheme.surface3;
            return control.flat ? "transparent" : FluxaTheme.surface2;
        }
        border.width: control.flat && !control.visualFocus ? 0 : 1
        border.color: control.visualFocus ? FluxaTheme.glow : FluxaTheme.border
        opacity: control.enabled ? 1.0 : 0.4
        scale: control.down ? 0.97 : 1.0

        Behavior on color { ColorAnimation { duration: FluxaTheme.durationFast } }
        Behavior on scale { NumberAnimation { duration: FluxaTheme.durationFast; easing.type: FluxaTheme.easing } }
    }

    Component.onDestruction: {
        if (visualFocus) {
            let item = nextItemInFocusChain();
            if (item)
                item.forceActiveFocus(Qt.TabFocusReason);
        }
    }

    Keys.onPressed: (event) => {
        switch (event.key) {
        case Qt.Key_Up:
            if (!firstInFocusChain) {
                let item = nextItemInFocusChain(false);
                if (item)
                    item.forceActiveFocus(Qt.TabFocusReason);
                if(!sendOutput)
                    event.accepted = true;
            }
            break;
        case Qt.Key_Down:
            if (!lastInFocusChain) {
                let item = nextItemInFocusChain();
                if (item)
                    item.forceActiveFocus(Qt.TabFocusReason);
                if(!sendOutput)
                    event.accepted = true;
            }
            break;
        case Qt.Key_Return:
            if (visualFocus) {
                clicked();
            }
            event.accepted = true;
            break;
        }
    }
}
