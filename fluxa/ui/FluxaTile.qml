// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// A titled group on a dark glass-like card. Children go into the body (a column).
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

Rectangle {
    id: tile

    property string title
    default property alias content: body.data

    radius: FluxaTheme.radiusLarge - 4
    color: "#d90e1322" // #AARRGGBB: surface1 at about 85%
    border.width: 1
    border.color: FluxaTheme.border

    ColumnLayout {
        anchors {
            fill: parent
            margins: 18
        }
        spacing: 10

        Label {
            text: tile.title.toUpperCase()
            color: FluxaTheme.textMuted
            font.pixelSize: 14
            font.weight: Font.Bold
            font.letterSpacing: 1.5
        }

        ColumnLayout {
            id: body
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 10
        }
    }
}
