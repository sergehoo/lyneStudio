import QtQuick
import QtQuick.Layouts

// Ligne d'une liste de la bibliothèque : titre, sous-titre, bouton d'ajout
// au déroulé. La ligne se glisse aussi vers le déroulé ; `payload` décrit
// alors ce qui est déposé.
Rectangle {
    id: root

    property string title: ""
    property string subtitle: ""
    property string badge: ""
    property color badgeColor: Theme.textDim
    property bool selected: false
    property bool warning: false
    property bool addable: true
    property string addHint: qsTr("Ajouter au déroulé, après l'élément sélectionné")
    property var payload: ({})
    // Vignette à gauche (URL d'image) ou, à défaut, un signe (♪ pour un son). Rien : pas de colonne.
    property string thumbnail: ""
    property string glyph: ""
    // Place réservée à droite pour un bouton ajouté par l'appelant.
    property int trailingSpace: 0

    signal activated()   // clic
    signal addRequested()  // bouton « + » ou double-clic

    implicitHeight: content.implicitHeight + 14
    radius: Theme.radius
    color: selected ? Qt.rgba(Theme.selection.r, Theme.selection.g, Theme.selection.b, 0.18)
                    : (hover.hovered ? Qt.lighter(Theme.panelAlt, 1.15) : Theme.panelAlt)
    border.width: 1
    border.color: warning ? Theme.error : (selected ? Theme.selection : Theme.border)

    Drag.active: dragger.active
    Drag.dragType: Drag.Automatic
    Drag.supportedActions: Qt.CopyAction
    Drag.mimeData: ({ "application/x-lyne-library": JSON.stringify(root.payload) })

    HoverHandler { id: hover }

    // Zone de clic et de glisser placée SOUS les boutons : un clic sur un
    // bouton de la ligne ne compte pas comme un clic sur la ligne.
    Item {
        anchors.fill: parent

        DragHandler {
            id: dragger
            target: null
            enabled: root.addable
        }

        TapHandler {
            onTapped: root.activated()
            onDoubleTapped: {
                if (root.addable)
                    root.addRequested()
            }
        }
    }

    RowLayout {
        id: content
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: 9
        anchors.rightMargin: 7 + root.trailingSpace
        spacing: 8

        Rectangle {
            visible: root.thumbnail.length > 0 || root.glyph.length > 0
            Layout.preferredWidth: 64
            Layout.preferredHeight: 36
            Layout.alignment: Qt.AlignVCenter
            radius: 3
            color: "black"
            border.width: 1
            border.color: Theme.border

            Image {
                objectName: "rowThumbnail"
                anchors.fill: parent
                anchors.margins: 1
                visible: root.thumbnail.length > 0
                source: root.thumbnail
                sourceSize: Qt.size(128, 72)
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                cache: true
            }

            Text {
                anchors.centerIn: parent
                visible: root.thumbnail.length === 0
                text: root.glyph
                color: Theme.textDim
                font.pixelSize: 16
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 1

            // Un nom long (média, chant, service) tient sur deux lignes avant d'être coupé ; entier au survol.
            FullText {
                objectName: "libraryRowTitle"
                Layout.fillWidth: true
                text: root.title
                color: Theme.text
                font.pixelSize: Theme.fontBase
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                wrapMode: Text.Wrap
                maximumLineCount: 2
            }

            FullText {
                Layout.fillWidth: true
                visible: root.subtitle.length > 0
                text: root.subtitle
                color: root.warning ? Theme.error : Theme.textDim
                font.pixelSize: Theme.fontSmall
                elide: Text.ElideRight
            }

            FullText {
                Layout.fillWidth: true
                visible: root.badge.length > 0
                text: root.badge
                color: root.badgeColor
                font.pixelSize: 10
                elide: Text.ElideRight
            }
        }

        LButton {
            visible: root.addable
            text: "+"
            implicitWidth: 30
            implicitHeight: 28
            leftPadding: 0
            rightPadding: 0
            font.pixelSize: 17
            hint: root.addHint
            onClicked: root.addRequested()
        }
    }
}
