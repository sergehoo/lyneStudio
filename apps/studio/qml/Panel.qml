import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Cadre d'une zone de la régie. Le nom de la zone est en capitales, toujours
// au même endroit ; `subtitle` dit sur quoi elle porte (l'élément en cours
// d'édition, par exemple). Une zone latérale peut se replier : elle laisse
// alors un rail à son nom (voir CollapsedRail).
Rectangle {
    id: root

    property string title: ""
    property string subtitle: ""
    property string badge: ""
    property color badgeColor: Theme.textDim
    property color accent: "transparent"    // trait de couleur devant le nom de la zone
    property bool collapsible: false
    property string collapseGlyph: "‹"
    property string collapseHint: ""
    default property alias content: body.data
    // Commandes placées dans l'en-tête, à droite du nom de la zone.
    property alias tools: toolsRow.data

    signal collapseRequested()

    color: Theme.panel
    radius: Theme.radius
    border.width: 1
    border.color: Theme.border

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.gap
        spacing: Theme.gap

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            visible: root.title.length > 0

            Rectangle {
                visible: root.accent.a > 0
                Layout.preferredWidth: 3
                Layout.preferredHeight: 14
                radius: 1.5
                color: root.accent
            }

            Text {
                text: root.title
                color: Theme.text
                font.pixelSize: Theme.fontZone
                font.weight: Font.Bold
                font.capitalization: Font.AllUppercase
                font.letterSpacing: 1.2
            }

            // Sur quoi porte la zone ; son texte entier reste lisible en infobulle s'il est coupé.
            Text {
                id: subtitleText
                Layout.fillWidth: true
                text: root.subtitle
                color: Theme.text
                font.pixelSize: Theme.fontTitle
                font.weight: Font.DemiBold
                elide: Text.ElideRight

                HoverHandler { id: subtitleHover }
                ToolTip.visible: subtitleHover.hovered && subtitleText.truncated
                ToolTip.delay: 300
                ToolTip.text: root.subtitle
            }

            Row {
                id: toolsRow
                spacing: 4
            }

            Rectangle {
                visible: root.badge.length > 0
                radius: 9
                color: "transparent"
                border.width: 1
                border.color: root.badgeColor
                implicitHeight: 18
                implicitWidth: badgeText.implicitWidth + 14

                Text {
                    id: badgeText
                    anchors.centerIn: parent
                    text: root.badge
                    color: root.badgeColor
                    font.pixelSize: Theme.fontSmall
                }
            }

            LButton {
                objectName: "collapseButton"
                visible: root.collapsible
                text: root.collapseGlyph
                implicitWidth: 24
                implicitHeight: 22
                leftPadding: 0
                rightPadding: 0
                font.pixelSize: 15
                hint: root.collapseHint
                onClicked: root.collapseRequested()
            }
        }

        Item {
            id: body
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
    }
}
