import QtQuick
import QtQuick.Controls.Basic

// Rail laissé par une zone repliée : son nom, lisible de bas en haut, et un
// clic pour la rouvrir. Une zone repliée n'est jamais introuvable.
Rectangle {
    id: root

    property string title: ""
    property string glyph: "›"
    property string hint: ""

    signal expandRequested()

    implicitWidth: 30
    color: hover.hovered ? Theme.panelAlt : Theme.panel
    radius: Theme.radius
    border.width: 1
    border.color: hover.hovered ? Theme.selection : Theme.border

    Text {
        id: glyphText
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: 10
        text: root.glyph
        color: Theme.text
        font.pixelSize: 16
    }

    Text {
        anchors.centerIn: parent
        rotation: -90
        text: root.title
        color: Theme.textDim
        font.pixelSize: Theme.fontZone
        font.weight: Font.Bold
        font.capitalization: Font.AllUppercase
        font.letterSpacing: 1.2
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }

    TapHandler { onTapped: root.expandRequested() }

    ToolTip.visible: hover.hovered && root.hint.length > 0
    ToolTip.delay: 400
    ToolTip.text: root.hint
}
