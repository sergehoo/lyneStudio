import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Déroulé du service : sections et éléments dans l'ordre de passage.
// Clic : sélectionner. Double-clic : envoyer l'élément à l'antenne.
// La poignée à gauche réordonne par glisser-déposer.
Panel {
    id: root

    title: qsTr("Déroulé")
    badge: Live.serviceOpen ? qsTr("%n élément(s)", "", Live.rundown.count) : ""

    signal removeRequested(int index, string title)
    signal presentationRequested()

    function kindColor(kind) {
        switch (kind) {
        case "song": return "#5aa9ff"
        case "bible": return "#c59bff"
        case "announcement": return "#ffb86b"
        case "media": return "#5fd3a2"
        case "countdown": return "#ff8fa3"
        case "presentation": return "#e8c547"
        case "sequence": return "#ff7a59"
        case "section": return Theme.textDim
        default: return "#b8c0cc"
        }
    }

    function formatDuration(seconds) {
        if (seconds <= 0)
            return ""
        return Math.floor(seconds / 60) + ":" + (seconds % 60 < 10 ? "0" : "") + (seconds % 60)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        // --- Barre d'outils ---------------------------------------------------
        // Disposition fluide : les boutons passent à la ligne quand le panneau est étroit.
        Flow {
            Layout.fillWidth: true
            spacing: 6

            LButton {
                objectName: "addSectionButton"
                text: qsTr("+ Section")
                hint: qsTr("Ajouter un titre de section après l'élément sélectionné")
                enabled: Live.serviceOpen
                disabledReason: qsTr("Ouvrez ou créez d'abord un service")
                onClicked: Studio.addSection(qsTr("Nouvelle section"))
            }

            LButton {
                objectName: "addFreeItemButton"
                text: qsTr("+ Élément libre")
                hint: qsTr("Ajouter un élément libre avec une diapositive vide (texte, image ou annonce à composer)")
                enabled: Live.serviceOpen
                disabledReason: qsTr("Ouvrez ou créez d'abord un service")
                onClicked: Studio.addFreeItem(qsTr("Élément libre"))
            }

            LButton {
                objectName: "importPresentationButton"
                text: qsTr("+ Présentation…")
                hint: qsTr("Importer une présentation PowerPoint (.pptx) : rapport d'abord, puis import modifiable ou aplati")
                enabled: Live.serviceOpen
                disabledReason: qsTr("Ouvrez ou créez d'abord un service")
                onClicked: root.presentationRequested()
            }

            LButton {
                objectName: "addSequenceButton"
                text: qsTr("+ Séquence")
                hint: qsTr("Ajouter une séquence de montage : vidéo, images, textes, titres et son sur des pistes superposées")
                enabled: Live.serviceOpen
                disabledReason: qsTr("Ouvrez ou créez d'abord un service")
                onClicked: Studio.addSequence(qsTr("Séquence"))
            }

            LButton {
                text: "▲"
                implicitWidth: 30
                hint: qsTr("Monter l'élément sélectionné")
                enabled: Live.selectedItem > 0
                disabledReason: qsTr("Sélectionnez un élément qui n'est pas déjà en tête")
                onClicked: Studio.moveItem(Live.selectedItem, Live.selectedItem - 1)
            }

            LButton {
                text: "▼"
                implicitWidth: 30
                hint: qsTr("Descendre l'élément sélectionné")
                enabled: Live.selectedItem >= 0 && Live.selectedItem < Live.rundown.count - 1
                disabledReason: qsTr("Sélectionnez un élément qui n'est pas déjà en fin de déroulé")
                onClicked: Studio.moveItem(Live.selectedItem, Live.selectedItem + 1)
            }

            LButton {
                objectName: "duplicateItemButton"
                text: qsTr("Dupliquer")
                hint: qsTr("Copier l'élément sélectionné juste après lui")
                enabled: Live.selectedItem >= 0
                disabledReason: Live.serviceOpen ? qsTr("Sélectionnez un élément du déroulé") : qsTr("Aucun service ouvert")
                onClicked: Studio.duplicateItem(Live.selectedItem)
            }

            LButton {
                objectName: "keepItemButton"
                text: qsTr("Garder")
                hint: qsTr("Garder une copie de cet élément dans la bibliothèque (onglet Contenus), pour le réutiliser dans un autre service")
                enabled: Live.selectedItem >= 0 && ["section", "song", "media"].indexOf(Live.selectedItemKind) < 0
                disabledReason: !Live.serviceOpen ? qsTr("Aucun service ouvert")
                              : (Live.selectedItem < 0 ? qsTr("Sélectionnez un élément du déroulé")
                              : (Live.selectedItemKind === "section" ? qsTr("Une section n'a pas de diapositive : elle ne se garde pas")
                                                                     : qsTr("Les chants et les médias sont déjà dans la bibliothèque : marquez-les en favori dans l'onglet Contenus")))
                onClicked: Catalog.keepRundownItem(Live.selectedItem)
            }

            LButton {
                objectName: "removeItemButton"
                text: qsTr("Supprimer")
                hint: qsTr("Retirer du déroulé (annulable avec Édition > Annuler)")
                enabled: Live.selectedItem >= 0
                disabledReason: Live.serviceOpen ? qsTr("Sélectionnez un élément du déroulé") : qsTr("Aucun service ouvert")
                onClicked: root.removeRequested(Live.selectedItem, Live.selectedItemTitle)
            }
        }

        // --- Liste ---------------------------------------------------------------
        ListView {
            id: list
            objectName: "rundownList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 4
            model: Live.rundown
            boundsBehavior: Flickable.StopAtBounds

            // L'élément à l'antenne reste en vue quand le direct avance (jamais sur un simple clic).
            property int shownLiveItem: -1
            Connections {
                target: Live
                function onChanged() {
                    const liveItem = Live.onAir ? Live.liveItem : -1
                    if (liveItem === list.shownLiveItem)
                        return
                    list.shownLiveItem = liveItem
                    if (liveItem >= 0)
                        Qt.callLater(() => list.positionViewAtIndex(liveItem, ListView.Contain))
                }
            }

            // Position de défilement conservée quand la liste est reconstruite.
            property real savedY: 0
            Connections {
                target: Live.rundown
                function onModelAboutToBeReset() { list.savedY = list.contentY }
                function onModelReset() { list.contentY = Math.min(list.savedY, Math.max(0, list.contentHeight - list.height)) }
            }

            ScrollBar.vertical: ScrollBar { }

            // Indicateur de dépôt pendant un réordonnancement.
            property int dropIndex: -1

            delegate: Item {
                id: row

                required property int index
                required property string kind
                required property string kindLabel
                required property string title
                required property bool hidden
                required property int slideCount
                required property int duration
                required property bool live
                required property bool next
                required property bool selected
                required property string warning
                required property string notes

                readonly property bool isSection: kind === "section"

                width: list.width - 10
                // Un titre long tient sur deux lignes plutôt que d'être coupé.
                height: isSection ? 30 : Math.max(46, labels.implicitHeight + 14)

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radius
                    opacity: row.hidden ? 0.45 : 1
                    color: row.selected ? Qt.rgba(Theme.selection.r, Theme.selection.g, Theme.selection.b, 0.22)
                                        : (row.isSection ? "transparent" : Theme.panelAlt)
                    border.width: row.live || row.next ? 2 : 1
                    // Rouge seulement si la salle le voit ; gris clair s'il n'est qu'au programme.
                    border.color: row.live ? Theme.tone(Air.programTone)
                                           : (row.next ? Theme.preview
                                                       : (row.selected ? Theme.selection
                                                                       : (row.isSection ? "transparent" : Theme.border)))

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 4
                        anchors.rightMargin: 8
                        spacing: 6

                        // Poignée de réordonnancement.
                        Item {
                            Layout.preferredWidth: 16
                            Layout.fillHeight: true

                            Text {
                                anchors.centerIn: parent
                                text: "⋮⋮"
                                color: Theme.textDim
                                font.pixelSize: 11
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.OpenHandCursor
                                preventStealing: true
                                onPositionChanged: (mouse) => {
                                    if (!pressed)
                                        return
                                    const point = mapToItem(list.contentItem, mouse.x, mouse.y)
                                    const target = list.indexAt(10, point.y)
                                    list.dropIndex = target >= 0 ? target : list.count - 1
                                }
                                onReleased: {
                                    const target = list.dropIndex
                                    list.dropIndex = -1
                                    if (target >= 0 && target !== row.index)
                                        Studio.moveItem(row.index, target)
                                }
                                onCanceled: list.dropIndex = -1
                            }
                        }

                        Rectangle {
                            visible: !row.isSection
                            Layout.preferredWidth: 4
                            Layout.preferredHeight: 28
                            radius: 2
                            color: root.kindColor(row.kind)
                        }

                        ColumnLayout {
                            id: labels
                            Layout.fillWidth: true
                            spacing: 0

                            FullText {
                                Layout.fillWidth: true
                                text: row.title
                                color: row.isSection ? Theme.textDim : Theme.text
                                font.pixelSize: row.isSection ? Theme.fontSmall : Theme.fontBase
                                font.weight: Font.DemiBold
                                font.capitalization: row.isSection ? Font.AllUppercase : Font.MixedCase
                                font.letterSpacing: row.isSection ? 1 : 0
                                elide: Text.ElideRight
                                wrapMode: row.isSection ? Text.NoWrap : Text.Wrap
                                maximumLineCount: row.isSection ? 1 : 2
                            }

                            FullText {
                                Layout.fillWidth: true
                                visible: !row.isSection
                                elide: Text.ElideRight
                                wrapMode: Text.Wrap
                                maximumLineCount: 2
                                font.pixelSize: Theme.fontSmall
                                color: row.warning.length > 0 ? Theme.error : Theme.textDim
                                text: row.warning.length > 0
                                      ? row.warning
                                      : row.kindLabel + qsTr(" · %n diapo(s)", "", row.slideCount)
                                        + (row.duration > 0 ? " · " + root.formatDuration(row.duration) : "")
                                        + (row.hidden ? qsTr(" · masqué") : "")
                            }

                            // Au programme : où en est la lecture du média ou de la séquence.
                            FullText {
                                objectName: "rundownPlayback"
                                Layout.fillWidth: true
                                visible: row.live && RegieView.playbackActive
                                text: RegieView.playbackLine
                                color: RegieView.playbackState === "ended" ? Theme.warn
                                     : (RegieView.playbackState === "playing" ? Theme.ok : Theme.textDim)
                                font.pixelSize: Theme.fontSmall
                                font.weight: Font.DemiBold
                                font.features: { "tnum": 1 }   // chiffres de même largeur : le décompte ne tremble pas
                                elide: Text.ElideRight
                            }

                            // Notes de régie : lisibles sans ouvrir l'inspecteur (entières au survol).
                            FullText {
                                objectName: "rundownNotes"
                                Layout.fillWidth: true
                                visible: !row.isSection && row.notes.length > 0
                                text: "✎ " + row.notes.replace(/\s*\n\s*/g, " · ")
                                color: Theme.preview
                                font.pixelSize: Theme.fontSmall
                                elide: Text.ElideRight
                                maximumLineCount: 1
                            }
                        }

                        // Le même repère que sur les moniteurs : rouge plein en direct, gris en contour s'il
                        // n'est qu'au programme (sortie fermée), ambre pour la suite.
                        ProgramBadge {
                            objectName: "rundownProgramBadge"
                            visible: row.live
                        }

                        Rectangle {
                            visible: row.next && !row.live
                            Layout.preferredWidth: stateTag.implicitWidth + 10
                            Layout.preferredHeight: 16
                            radius: 3
                            color: "transparent"
                            border.width: 1
                            border.color: Theme.preview

                            Text {
                                id: stateTag
                                anchors.centerIn: parent
                                text: qsTr("SUIVANT")
                                color: Theme.preview
                                font.pixelSize: 9
                                font.weight: Font.Bold
                            }
                        }
                    }
                }

                // Trait d'insertion pendant un glisser-déposer.
                Rectangle {
                    visible: list.dropIndex === row.index
                    width: parent.width
                    height: 2
                    y: -3
                    color: Theme.selection
                }

                TapHandler {
                    onTapped: Live.selectItem(row.index)
                    onDoubleTapped: {
                        if (!row.isSection)
                            Live.goToItem(row.index)
                    }
                }
            }

            // Dépôt d'un contenu glissé depuis la bibliothèque.
            DropArea {
                anchors.fill: parent
                keys: ["application/x-lyne-library"]
                onDropped: (drop) => {
                    const payload = JSON.parse(drop.getDataAsString("application/x-lyne-library"))
                    const point = mapToItem(list.contentItem, drop.x, drop.y)
                    const target = list.indexAt(10, point.y)
                    if (target >= 0)
                        Live.selectItem(target)   // l'ajout se place après l'élément survolé
                    switch (payload.kind) {
                    case "song":
                        Studio.addSong(payload.id)
                        break
                    case "media":
                        Studio.addMedia(payload.id)
                        break
                    case "scripture":
                        Studio.addScripture(payload.translationId, payload.reference)
                        break
                    }
                    drop.accept(Qt.CopyAction)
                }
            }

            Text {
                anchors.centerIn: parent
                width: parent.width - 30
                visible: list.count === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                color: Theme.textDim
                font.pixelSize: Theme.fontBase
                text: Live.serviceOpen
                      ? qsTr("Déroulé vide. Ajoutez un chant, un passage biblique, un média ou une annonce depuis la bibliothèque.")
                      : qsTr("Aucun service ouvert. Créez-en un avec « Nouveau service ».")
            }
        }
    }
}
