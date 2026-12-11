import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Zone d'édition : les diapositives de l'élément sélectionné dans le déroulé.
// Clic : sélectionner la diapositive (l'inspecteur la détaille). Double-clic :
// l'envoyer à l'antenne.
Panel {
    id: root

    title: qsTr("Édition")
    subtitle: Live.selectedItem >= 0 ? Live.selectedItemTitle : ""
    badge: Live.selectedItem >= 0 && Live.selectedItemKind !== "section" ? qsTr("%n diapositive(s)", "", Live.slides.count) : ""
    accent: Theme.selection

    signal workspaceRequested(string name)

    tools: WorkspaceSwitch {
        current: "edition"
        onChosen: (name) => root.workspaceRequested(name)
    }

    readonly property int item: Live.selectedItem
    readonly property int slide: Live.selectedSlide
    readonly property bool editable: item >= 0 && Live.selectedItemKind !== "section"
    // Une séquence de montage s'édite dans sa timeline, pas diapositive par diapositive.
    readonly property bool sequence: item >= 0 && Live.selectedItemKind === "sequence"

    // Deux vues : les vignettes de toutes les diapositives, ou la scène où l'on retouche celle qui est choisie.
    property bool scene: false

    // Taille des vignettes : petites pour voir tout un chant d'un coup d'œil, grandes pour relire le texte.
    property int thumbnailSize: 1
    readonly property var thumbnailWidths: [150, 210, 300]
    // Changer la taille des vignettes redistribue la grille : la diapositive au programme (ou, à défaut, celle
    // qui est choisie) est ramenée en vue, au lieu de laisser l'opérateur la chercher.
    onThumbnailSizeChanged: refocus.restart()
    Timer {
        id: refocus
        interval: 90    // la grille a fini de se redistribuer
        onTriggered: {
            const wanted = Live.liveItem === Live.selectedItem && Live.onAir ? Live.liveSlide : root.slide
            if (wanted >= 0)
                grid.positionViewAtIndex(wanted, GridView.Contain)
        }
    }

    // La diapositive au programme reste en vue quand on enchaîne avec « Suivant ». Un simple clic de
    // sélection, lui, ne fait jamais défiler la grille : rien ne bouge sous la souris entre deux clics.
    property int shownLiveSlide: -1
    Connections {
        target: Live
        function onChanged() {
            const liveHere = Live.liveItem === Live.selectedItem ? Live.liveSlide : -1
            if (liveHere === root.shownLiveSlide)
                return
            root.shownLiveSlide = liveHere
            if (liveHere >= 0)
                grid.positionViewAtIndex(liveHere, GridView.Contain)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        Flow {
            Layout.fillWidth: true
            visible: !root.sequence
            spacing: 6

            LButton {
                objectName: "addSlideButton"
                text: qsTr("+ Diapositive")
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

            LButton {
                objectName: "sceneButton"
                text: root.scene ? qsTr("Vignettes") : qsTr("Scène")
                hint: root.scene ? qsTr("Revenir aux vignettes de toutes les diapositives")
                                 : qsTr("Retoucher la diapositive choisie en grand : déplacer et redimensionner ses objets à la souris")
                active: root.scene
                enabled: root.editable && root.slide >= 0
                disabledReason: qsTr("Sélectionnez une diapositive")
                onClicked: root.scene = !root.scene
            }

            LButton {
                objectName: "addTextObjectButton"
                visible: root.scene
                text: qsTr("+ Texte")
                hint: qsTr("Ajouter un bloc de texte à la diapositive")
                onClicked: RegieView.selectedObjectId = Studio.addObject(root.item, root.slide, "text")
            }

            LButton {
                objectName: "addShapeObjectButton"
                visible: root.scene
                text: qsTr("+ Forme")
                hint: qsTr("Ajouter un rectangle (bandeau, filet, aplat) à la diapositive")
                onClicked: RegieView.selectedObjectId = Studio.addObject(root.item, root.slide, "shape")
            }

            LButton {
                objectName: "safeZonesButton"
                text: qsTr("Zones")
                hint: qsTr("Zones de sécurité sur les aperçus : hors du cadre turquoise, un écran peut rogner l'image ; dans le cadre ambre, un titre reste lisible partout. Jamais affichées sur les sorties.")
                active: RegieView.safeZones
                onClicked: RegieView.safeZones = !RegieView.safeZones
            }

            LButton {
                objectName: "smallerThumbnailsButton"
                text: "−"
                implicitWidth: 30
                font.pixelSize: 16
                hint: qsTr("Vignettes plus petites : davantage de diapositives visibles")
                enabled: root.thumbnailSize > 0
                disabledReason: qsTr("Les vignettes sont déjà à leur plus petite taille")
                onClicked: root.thumbnailSize -= 1
            }

            LButton {
                objectName: "largerThumbnailsButton"
                text: "+"
                implicitWidth: 30
                font.pixelSize: 16
                hint: qsTr("Vignettes plus grandes : texte plus lisible")
                enabled: root.thumbnailSize < root.thumbnailWidths.length - 1
                disabledReason: qsTr("Les vignettes sont déjà à leur plus grande taille")
                onClicked: root.thumbnailSize += 1
            }

            Text {
                // Dans une fenêtre basse, la place va aux vignettes : le rappel reste dans les infobulles.
                visible: root.height >= 300
                height: 32
                verticalAlignment: Text.AlignVCenter
                text: root.scene ? qsTr("Glisser : déplacer · Poignée : redimensionner · Suppr : retirer · ⌘D : dupliquer")
                                 : qsTr("Clic : sélectionner · Double-clic : envoyer en direct")
                color: Theme.textDim
                font.pixelSize: Theme.fontSmall
            }
        }

        // La diapositive au programme se retouche HORS ANTENNE : la sortie garde la version envoyée
        // jusqu'à « Appliquer au direct » (ou un nouvel envoi). Rappelé ici dès qu'on la regarde.
        Rectangle {
            objectName: "programEditStrip"
            readonly property bool onProgramSlide: Live.onAir && !Live.rehearsal && Live.selectedItem === Live.liveItem
                                                   && Live.selectedSlide === Live.liveSlide
            visible: onProgramSlide || (Live.programPending && Live.selectedItem === Live.liveItem)
            Layout.fillWidth: true
            implicitHeight: stripRow.implicitHeight + 10
            radius: Theme.radius
            color: Qt.rgba(Theme.selection.r, Theme.selection.g, Theme.selection.b, Live.programPending ? 0.22 : 0.10)
            border.width: 1
            border.color: Live.programPending ? Theme.selection : Theme.border

            RowLayout {
                id: stripRow
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 10
                anchors.rightMargin: 5
                spacing: 8

                FullText {
                    objectName: "programEditNote"
                    Layout.fillWidth: true
                    text: Live.programPending
                          ? qsTr("Retouches hors antenne : la sortie garde la version envoyée de « %1 ».").arg(Live.liveSlideLabel || Live.liveItemTitle)
                          : qsTr("Diapositive au programme : vos retouches resteront hors antenne jusqu'à « Appliquer au direct ».")
                    color: Theme.text
                    font.pixelSize: Theme.fontSmall
                    font.weight: Live.programPending ? Font.DemiBold : Font.Normal
                    wrapMode: Text.WordWrap
                    maximumLineCount: 2
                }

                LButton {
                    objectName: "applyEditsButton"
                    text: qsTr("Appliquer au direct")
                    implicitHeight: 28
                    primary: Live.programPending
                    accent: Theme.selection
                    hint: qsTr("Envoie les retouches à l'antenne sans relancer la diapositive : un compte à rebours continue, une vidéo ne repart pas du début")
                    enabled: Live.programPending
                    disabledReason: qsTr("Aucune retouche en attente : la sortie montre déjà cette version")
                    onClicked: Live.applyProgramEdits()
                }
            }
        }

        Loader {
            Layout.fillWidth: true
            Layout.fillHeight: true
            active: root.sequence
            visible: active
            sourceComponent: SequenceEditor { item: root.item }
        }

        SceneEditor {
            objectName: "sceneEditor"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: root.scene && root.editable && root.slide >= 0 && !root.sequence
            item: root.item
            slide: root.slide
        }

        GridView {
            id: grid
            objectName: "slideGrid"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !(root.scene && root.editable && root.slide >= 0) && !root.sequence
            clip: true
            model: Live.slides
            boundsBehavior: Flickable.StopAtBounds

            // Autant de vignettes par ligne que la largeur le permet, à la taille choisie (au moins deux).
            readonly property int columns: Math.max(2, Math.min(8, Math.floor(width / root.thumbnailWidths[root.thumbnailSize])))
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
                        border.color: cell.live ? Theme.tone(Air.programTone)
                                                : (cell.next ? Theme.preview : (cell.selected ? Theme.selection : Theme.border))

                        SlideView {
                            objectName: "slideThumbView"
                            anchors.fill: parent
                            anchors.margins: 3
                            slide: cell.slide
                            operatorView: true
                            guides: true
                        }

                        ProgramBadge {
                            objectName: "slideProgramBadge"
                            visible: cell.live
                            anchors.top: parent.top
                            anchors.left: parent.left
                            anchors.margins: 6
                            onPicture: true
                        }

                        Rectangle {
                            visible: cell.next && !cell.live
                            anchors.top: parent.top
                            anchors.left: parent.left
                            anchors.margins: 6
                            radius: 3
                            color: Theme.preview
                            width: flag.implicitWidth + 10
                            height: 16

                            Text {
                                id: flag
                                anchors.centerIn: parent
                                text: qsTr("SUIVANT")
                                color: Theme.onBright
                                font.pixelSize: 9
                                font.weight: Font.Bold
                            }
                        }
                    }

                    FullText {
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
