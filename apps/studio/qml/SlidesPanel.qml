import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Vignettes de l'élément sélectionné. Clic : sélectionner la diapositive.
// Double-clic : l'envoyer à l'antenne.
Panel {
    id: root

    title: Live.selectedItem >= 0 ? Live.selectedItemTitle : qsTr("Diapositives")
    badge: Live.selectedItem >= 0 ? qsTr("%n diapositive(s)", "", Live.slides.count) : ""

    readonly property int item: Live.selectedItem
    readonly property int slide: Live.selectedSlide
    readonly property bool editable: item >= 0 && Live.selectedItemKind !== "section"

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        Flow {
            Layout.fillWidth: true
            spacing: 6

            LButton {
                text: qsTr("Ajouter")
                hint: qsTr("Ajouter une diapositive de texte après la diapositive sélectionnée")
                enabled: root.editable
                disabledReason: qsTr("Sélectionnez un élément du déroulé (pas une section)")
                onClicked: Studio.addSlide(root.item)
            }

            LButton {
                text: qsTr("Dupliquer")
                enabled: root.editable && root.slide >= 0
                disabledReason: qsTr("Sélectionnez une diapositive")
                onClicked: Studio.duplicateSlide(root.item, root.slide)
            }

            LButton {
                text: qsTr("Supprimer")
                hint: qsTr("Supprimer la diapositive sélectionnée (annulable)")
                enabled: root.editable && root.slide >= 0
                disabledReason: qsTr("Sélectionnez une diapositive")
                onClicked: Studio.removeSlide(root.item, root.slide)
            }

            LButton {
                text: "◀"
                implicitWidth: 30
                hint: qsTr("Avancer la diapositive dans l'ordre")
                enabled: root.editable && root.slide > 0
                disabledReason: qsTr("Sélectionnez une diapositive qui n'est pas la première")
                onClicked: Studio.moveSlide(root.item, root.slide, root.slide - 1)
            }

            LButton {
                text: "▶"
                implicitWidth: 30
                hint: qsTr("Reculer la diapositive dans l'ordre")
                enabled: root.editable && root.slide >= 0 && root.slide < Live.slides.count - 1
                disabledReason: qsTr("Sélectionnez une diapositive qui n'est pas la dernière")
                onClicked: Studio.moveSlide(root.item, root.slide, root.slide + 1)
            }

            Text {
                height: 32
                verticalAlignment: Text.AlignVCenter
                text: qsTr("Double-clic : envoyer en direct")
                color: Theme.textDim
                font.pixelSize: Theme.fontSmall
            }
        }

        GridView {
            id: grid
            objectName: "slideGrid"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: Live.slides
            boundsBehavior: Flickable.StopAtBounds

            // Entre 2 et 6 vignettes par ligne selon la largeur disponible.
            readonly property int columns: Math.max(2, Math.min(6, Math.floor(width / 210)))
            cellWidth: Math.floor(width / columns)
            cellHeight: Math.floor((cellWidth - 12) * 9 / 16) + 34

            ScrollBar.vertical: ScrollBar { }

            delegate: Item {
                id: cell

                required property int index
                required property string label
                required property string notes
                required property var slide
                required property bool live
                required property bool next
                required property bool selected

                width: grid.cellWidth
                height: grid.cellHeight

                Column {
                    anchors.fill: parent
                    anchors.margins: 6
                    spacing: 4

                    Rectangle {
                        width: parent.width
                        height: width * 9 / 16
                        color: "black"
                        border.width: cell.live || cell.next || cell.selected ? 3 : 1
                        border.color: cell.live ? (Live.rehearsal ? Theme.preview : Theme.live)
                                                : (cell.next ? Theme.preview : (cell.selected ? Theme.selection : Theme.border))

                        SlideView {
                            anchors.fill: parent
                            anchors.margins: 3
                            slide: cell.slide
                            operatorView: true
                        }

                        Rectangle {
                            visible: cell.live || cell.next
                            anchors.top: parent.top
                            anchors.left: parent.left
                            anchors.margins: 6
                            radius: 3
                            color: cell.live ? (Live.rehearsal ? Theme.preview : Theme.live) : Theme.preview
                            width: flag.implicitWidth + 10
                            height: 16

                            Text {
                                id: flag
                                anchors.centerIn: parent
                                text: cell.live ? (Live.rehearsal ? qsTr("RÉPÉTITION") : qsTr("EN DIRECT")) : qsTr("SUIVANT")
                                color: cell.live && !Live.rehearsal ? "white" : "#1a1200"
                                font.pixelSize: 9
                                font.weight: Font.Bold
                            }
                        }
                    }

                    Text {
                        width: parent.width
                        text: (cell.index + 1) + ". " + cell.label + (cell.notes.length > 0 ? "  ✎" : "")
                        color: cell.selected ? Theme.text : Theme.textDim
                        font.pixelSize: Theme.fontSmall
                        elide: Text.ElideRight
                    }
                }

                TapHandler {
                    onTapped: Live.selectSlide(root.item, cell.index)
                    onDoubleTapped: Live.goTo(root.item, cell.index)
                }
            }

            Text {
                anchors.centerIn: parent
                width: parent.width - 40
                visible: grid.count === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                color: Theme.textDim
                font.pixelSize: Theme.fontBase
                text: root.item < 0 ? qsTr("Sélectionnez un élément du déroulé pour voir ses diapositives.")
                      : (Live.selectedItemKind === "section" ? qsTr("Une section sert de repère dans le déroulé : elle n'a pas de diapositive.")
                                                             : qsTr("Cet élément n'a pas encore de diapositive."))
            }
        }
    }
}
