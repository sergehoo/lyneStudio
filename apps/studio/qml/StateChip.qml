import QtQuick
import QtQuick.Controls.Basic

// Pastille d'état de la régie : une famille en petites capitales (« SALLE »,
// « STREAMING »…), l'état en clair, une couleur. Pleine quand l'état est
// actif à l'antenne, en contour sinon. Cliquable quand elle mène au réglage
// qui la concerne.
Item {
    id: root

    property string family: ""
    property string label: ""
    property color tone: Theme.textDim
    property bool filled: false
    property color ink: "white"   // couleur du texte sur l'aplat
    property string hint: ""
    property bool clickable: false

    signal clicked()

    implicitWidth: pill.width
    implicitHeight: 32
    width: implicitWidth
    height: implicitHeight

    Rectangle {
        id: pill
        anchors.verticalCenter: parent.verticalCenter
        width: row.implicitWidth + 20
        height: 24
        radius: 12
        color: root.filled ? root.tone
                           : (root.clickable && hover.hovered ? Qt.rgba(root.tone.r, root.tone.g, root.tone.b, 0.16) : "transparent")
        border.width: 1
        border.color: root.tone

        Row {
            id: row
            anchors.centerIn: parent
            spacing: 6

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 7
                height: 7
                radius: 3.5
                color: root.filled ? root.ink : root.tone
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: root.family.length > 0
                text: root.family
                color: root.filled ? root.ink : Theme.textDim
                font.pixelSize: 10
                font.weight: Font.Bold
                font.letterSpacing: 0.8
                font.capitalization: Font.AllUppercase
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: root.label
                color: root.filled ? root.ink : (root.tone === Theme.textDim ? Theme.text : root.tone)
                font.pixelSize: Theme.fontSmall
                font.weight: Font.DemiBold
            }
        }
    }

    HoverHandler {
        id: hover
        cursorShape: root.clickable ? Qt.PointingHandCursor : Qt.ArrowCursor
    }

    TapHandler {
        enabled: root.clickable
        onTapped: root.clicked()
    }

    ToolTip.visible: hover.hovered && root.hint.length > 0
    ToolTip.delay: 400
    ToolTip.text: root.hint
}
