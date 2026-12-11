import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import Lyne.Backend

// Médias : import précédé d'un test de décodage, recherche, ajout au
// déroulé, fichiers manquants à relier, conversion proposée quand un format
// n'est pas lisible sur ce poste.
Item {
    id: root

    property string selectedId: ""
    property string report: ""
    property bool reportIsError: false
    readonly property var selected: (Studio.media.count, selectedId.length > 0 ? Studio.mediaDetails(selectedId) : ({}))

    Connections {
        target: Studio.importer
        function onFinished(ok, message, mediaId) {
            root.report = message
            root.reportIsError = !ok
            if (ok && mediaId.length > 0)
                root.selectedId = mediaId
        }
    }

    FileDialog {
        id: importDialog
        title: qsTr("Importer un média (vidéo, audio ou image)")
        onAccepted: Studio.importer.importFile(selectedFile, rightsBox.currentValue, copyBox.checked)
    }

    FileDialog {
        id: relinkDialog
        title: qsTr("Indiquer le nouvel emplacement du fichier")
        onAccepted: Studio.importer.relink(root.selectedId, selectedFile)
    }

    // Quand la fenêtre est basse, c'est tout l'onglet qui défile : la liste des médias garde sa place et aucun
    // bouton ne passe sous le bord de la zone.
    Flickable {
        id: scroller
        objectName: "mediaTabScroller"
        anchors.fill: parent
        clip: true
        contentWidth: width
        contentHeight: Math.max(height, column.implicitHeight)
        boundsBehavior: Flickable.StopAtBounds
        readonly property bool overflowing: contentHeight > height + 1
        ScrollBar.vertical: ScrollBar { policy: scroller.overflowing ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }

        ColumnLayout {
            id: column
            width: scroller.width - (scroller.overflowing ? 12 : 0)
            height: scroller.contentHeight
            spacing: 8

            LField {
                Layout.fillWidth: true
                placeholderText: qsTr("Rechercher un média…")
                onTextChanged: Studio.mediaSearch = text
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                LButton {
                    Layout.fillWidth: true
                    text: Studio.importer.busy ? qsTr("Import en cours…") : qsTr("Importer…")
                    primary: !Studio.importer.busy
                    enabled: !Studio.importer.busy
                    disabledReason: qsTr("Un import est déjà en cours")
                    onClicked: importDialog.open()
                }

                LComboBox {
                    id: rightsBox
                    Layout.preferredWidth: 150
                    textRole: "label"
                    valueRole: "key"
                    model: Studio.rightsChoices()
                    currentIndex: 3
                }
            }

            LCheck {
                id: copyBox
                Layout.fillWidth: true
                text: qsTr("Copier le fichier dans la bibliothèque de Lyne")
            }

            // État de l'import, résultat et proposition de conversion.
            Rectangle {
                Layout.fillWidth: true
                visible: Studio.importer.busy || root.report.length > 0
                implicitHeight: statusColumn.implicitHeight + 14
                radius: Theme.radius
                color: Theme.field
                border.width: 1
                border.color: Studio.importer.busy ? Theme.preview : (root.reportIsError ? Theme.error : Theme.ok)

                ColumnLayout {
                    id: statusColumn
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.margins: 8
                    spacing: 6

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        // Trois lignes au plus : le compte rendu technique complet se lit au survol, et la liste des
                        // médias garde sa place dans une fenêtre basse.
                        FullText {
                            objectName: "mediaReport"
                            Layout.fillWidth: true
                            text: Studio.importer.busy ? Studio.importer.stateText : root.report
                            color: Studio.importer.busy ? Theme.text : (root.reportIsError ? Theme.error : Theme.text)
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.WordWrap
                            maximumLineCount: 3
                        }

                        LButton {
                            objectName: "mediaReportCloseButton"
                            Layout.alignment: Qt.AlignTop
                            visible: !Studio.importer.busy
                            implicitWidth: 26
                            implicitHeight: 24
                            text: "✕"
                            hint: qsTr("Masquer ce compte rendu")
                            onClicked: root.report = ""
                        }
                    }

                    LButton {
                        Layout.fillWidth: true
                        visible: !Studio.importer.busy && Studio.importer.convertibleSource.toString().length > 0
                        text: qsTr("Convertir en MP4 et importer la copie")
                        hint: qsTr("Conversion hors direct ; le fichier d'origine n'est pas modifié")
                        enabled: Studio.importer.converterAvailable
                        disabledReason: qsTr("L'outil ffmpeg n'est pas installé sur ce poste")
                        onClicked: Studio.importer.convertAndImport(rightsBox.currentValue)
                    }

                    LButton {
                        Layout.fillWidth: true
                        visible: Studio.importer.busy && Studio.importer.stateText.indexOf("Conversion") === 0
                        text: qsTr("Annuler la conversion")
                        onClicked: Studio.importer.cancel()
                    }
                }
            }

            ListView {
                id: list
                objectName: "mediaList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                // Deux médias au moins restent visibles ; s'il manque de la hauteur, c'est tout l'onglet qui défile.
                Layout.minimumHeight: 118
                implicitHeight: 118
                clip: true
                spacing: 5
                model: Studio.media
                ScrollBar.vertical: ScrollBar { }

                delegate: LibraryRow {
                    required property string mediaId
                    required property string name
                    required property string info
                    required property bool missing
                    required property string path
                    required property string rightsLabel

                    width: list.width - 10
                    title: name
                    subtitle: missing ? qsTr("Fichier manquant : %1").arg(path) : info
                    badge: missing ? "" : rightsLabel
                    warning: missing
                    selected: root.selectedId === mediaId
                    payload: ({ kind: "media", id: mediaId })
                    onActivated: root.selectedId = mediaId
                    onAddRequested: Studio.addMedia(mediaId)
                }

                Text {
                    anchors.centerIn: parent
                    width: parent.width - 30
                    visible: list.count === 0
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    color: Theme.textDim
                    font.pixelSize: Theme.fontBase
                    text: Studio.mediaSearch.length > 0 ? qsTr("Aucun média ne correspond à cette recherche.")
                                                        : qsTr("Aucun média. Un fichier n'est ajouté qu'après un test de décodage réussi sur ce poste.")
                }
            }

            LButton {
                objectName: "mediaAsBackgroundButton"
                Layout.fillWidth: true
                text: qsTr("Utiliser en fond de diapositive")
                hint: qsTr("Ce média devient le fond de la diapositive sélectionnée ; « Thème » dans l'inspecteur le retire")
                enabled: root.selectedId.length > 0 && root.selected.missing !== true && Live.selectedItem >= 0 && Live.selectedSlide >= 0
                disabledReason: root.selectedId.length === 0 ? qsTr("Sélectionnez un média")
                              : (root.selected.missing === true ? qsTr("Le fichier de ce média est introuvable")
                                                                : qsTr("Sélectionnez une diapositive dans le déroulé"))
                onClicked: Studio.setSlideBackground(Live.selectedItem, Live.selectedSlide, { type: "media", mediaId: root.selectedId })
            }

            LButton {
                objectName: "mediaAsObjectButton"
                Layout.fillWidth: true
                text: qsTr("Poser sur la diapositive")
                hint: qsTr("Ajoute cette image ou cette vidéo comme objet de la diapositive sélectionnée : elle se déplace et se redimensionne dans la scène")
                readonly property bool videoTaken: (Live.revision, root.selected.kind === "video" && Live.selectedItem >= 0 && Live.selectedSlide >= 0
                                                    && Studio.slideHasPlayableMedia(Live.selectedItem, Live.selectedSlide))
                enabled: root.selectedId.length > 0 && root.selected.missing !== true
                         && (root.selected.kind === "image" || root.selected.kind === "video")
                         && Live.selectedItem >= 0 && Live.selectedSlide >= 0 && !videoTaken
                disabledReason: root.selectedId.length === 0 ? qsTr("Sélectionnez un média")
                              : (root.selected.missing === true ? qsTr("Le fichier de ce média est introuvable")
                              : (root.selected.kind === "audio" ? qsTr("Un son ne se pose pas sur la diapositive : utilisez-le en fond")
                              : (Live.selectedItem < 0 || Live.selectedSlide < 0 ? qsTr("Sélectionnez une diapositive dans le déroulé")
                              : qsTr("Cette diapositive lit déjà un média (fond vidéo ou son, ou autre vidéo) : le direct n'a qu'un lecteur"))))
                onClicked: RegieView.selectedObjectId = Studio.addObject(Live.selectedItem, Live.selectedSlide, root.selected.kind, root.selectedId)
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                LButton {
                    Layout.fillWidth: true
                    text: qsTr("Relier le fichier…")
                    hint: qsTr("Indiquer où se trouve maintenant le fichier de ce média")
                    enabled: root.selectedId.length > 0 && !Studio.importer.busy
                    disabledReason: qsTr("Sélectionnez un média")
                    primary: root.selected.missing === true
                    accent: Theme.warn
                    onClicked: relinkDialog.open()
                }

                LButton {
                    text: qsTr("Retirer")
                    hint: qsTr("Retire la fiche de la bibliothèque ; le fichier lui-même n'est jamais supprimé")
                    enabled: root.selectedId.length > 0
                    disabledReason: qsTr("Sélectionnez un média")
                    onClicked: {
                        Studio.deleteMedia(root.selectedId)
                        root.selectedId = ""
                    }
                }
            }
        }
    }
}
