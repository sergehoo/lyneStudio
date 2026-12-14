import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import Lyne.Backend

// Médias : import précédé d'un test de décodage, recherche et dossiers,
// vignettes, fiche détaillée (durée, dimensions, codecs, fichier, état),
// aperçu hors antenne, ajout au déroulé ou à une liste de lecture, fichiers
// manquants à relier, conversion proposée quand un format n'est pas lisible
// sur ce poste.
Item {
    id: root

    property string selectedId: ""
    // L'aperçu se charge à la demande, et se vide quand on choisit un autre média.
    onSelectedIdChanged: PreviewEngine.unload()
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

    BackgroundGallery {
        id: backgroundGallery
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

            // Dossiers : le filtre n'apparaît qu'une fois un média rangé.
            RowLayout {
                visible: Studio.mediaFolders.length > 0 || Studio.mediaFolder.length > 0
                Layout.fillWidth: true
                spacing: 6

                Text {
                    text: qsTr("Dossier")
                    color: Theme.textDim
                    font.pixelSize: Theme.fontSmall
                }

                LComboBox {
                    objectName: "mediaFolderBox"
                    Layout.fillWidth: true
                    model: [qsTr("Tous les dossiers")].concat(Studio.mediaFolders)
                    onActivated: Studio.mediaFolder = currentIndex === 0 ? "" : currentText
                    readonly property string wanted: Studio.mediaFolder
                    onWantedChanged: currentIndex = Math.max(0, wanted.length === 0 ? 0 : Studio.mediaFolders.indexOf(wanted) + 1)
                }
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

            // Fonds prêts à l'emploi, dessinés par Lyne.
            LButton {
                objectName: "backgroundGalleryButton"
                Layout.fillWidth: true
                text: qsTr("Fonds Lyne…")
                hint: qsTr("Choisir parmi les fonds dessinés par Lyne (dégradés, lumières, motifs) et les ajouter à la bibliothèque")
                onClicked: backgroundGallery.open()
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
                    required property string kind
                    required property string thumbnailUrl
                    required property string folder

                    width: list.width - 10
                    thumbnail: thumbnailUrl
                    glyph: kind === "audio" ? "♪" : (missing ? "?" : "")
                    title: name
                    subtitle: missing ? qsTr("Fichier manquant : %1").arg(path) : info + (folder.length > 0 ? " · " + folder : "")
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

            // --- Fiche du média choisi : ce que le poste sait du fichier ------------------------------------
            GridLayout {
                objectName: "mediaSheet"
                visible: root.selectedId.length > 0
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 8
                rowSpacing: 2

                component Key: Text {
                    color: Theme.textDim
                    font.pixelSize: Theme.fontSmall
                    Layout.alignment: Qt.AlignTop
                }
                component Value: FullText {
                    Layout.fillWidth: true
                    color: Theme.text
                    font.pixelSize: Theme.fontSmall
                }

                Key { text: qsTr("Type") }
                Value { text: root.selected.kind === "video" ? qsTr("Vidéo") : (root.selected.kind === "audio" ? qsTr("Son") : qsTr("Image")) }
                Key { visible: (root.selected.durationText || "").length > 0; text: qsTr("Durée") }
                Value { visible: (root.selected.durationText || "").length > 0; text: root.selected.durationText || "" }
                Key { visible: (root.selected.dimensions || "").length > 0; text: qsTr("Dimensions") }
                Value { visible: (root.selected.dimensions || "").length > 0; text: root.selected.dimensions || "" }
                Key { visible: ((root.selected.videoCodec || "") + (root.selected.audioCodec || "")).length > 0; text: qsTr("Codecs") }
                Value {
                    visible: ((root.selected.videoCodec || "") + (root.selected.audioCodec || "")).length > 0
                    text: [root.selected.videoCodec ? qsTr("vidéo %1").arg(root.selected.videoCodec) : "",
                           root.selected.audioCodec ? qsTr("son %1").arg(root.selected.audioCodec) : ""].filter(t => t.length > 0).join(" · ")
                }
                Key { visible: (root.selected.sizeText || "").length > 0; text: qsTr("Taille") }
                Value { visible: (root.selected.sizeText || "").length > 0; text: root.selected.sizeText || "" }
                Key { text: qsTr("Fichier") }
                Value {
                    objectName: "mediaSheetPath"
                    text: root.selected.path || ""
                    elide: Text.ElideMiddle
                }
                Key { text: qsTr("État") }
                Value {
                    objectName: "mediaSheetState"
                    text: (root.selected.missing === true ? qsTr("Introuvable : reliez le fichier") : qsTr("Présent"))
                          + (root.selected.managed === true ? qsTr(" · copie gardée par Lyne") : qsTr(" · lien vers le fichier d'origine"))
                    color: root.selected.missing === true ? Theme.error : Theme.text
                }
                Key { text: qsTr("Droits") }
                Value { text: root.selected.rightsLabel || "" }
                Key { text: qsTr("Dossier") }
                BoundField {
                    objectName: "mediaFolderField"
                    Layout.fillWidth: true
                    value: root.selected.folder || ""
                    placeholderText: qsTr("Aucun (tapez un nom)")
                    onCommit: (text) => Studio.setMediaFolderOf(root.selectedId, text)
                }
            }

            // --- Aperçu hors antenne : le même moteur de lecture que le direct, jamais branché sur une sortie ----
            Rectangle {
                objectName: "mediaPreview"
                visible: root.selectedId.length > 0 && root.selected.missing !== true
                Layout.fillWidth: true
                Layout.preferredHeight: width * 9 / 16
                color: "black"
                border.width: 1
                border.color: Theme.preview

                readonly property bool playable: root.selected.kind === "video" || root.selected.kind === "audio"
                readonly property bool loadedHere: playable && PreviewEngine.source.toString() === (root.selected.source || "")
                                                   && (root.selected.source || "").length > 0

                MediaFrame {
                    anchors.fill: parent
                    anchors.margins: 1
                    visible: root.selected.kind === "image" || root.selected.kind === "video"
                    kind: root.selected.kind === "video" ? "video" : "image"
                    source: root.selected.source || ""
                    fit: "contain"
                    engine: PreviewEngine
                    live: root.selected.kind === "video" && parent.loadedHere
                    poster: root.selected.kind === "video" && !parent.loadedHere
                }

                Text {
                    anchors.centerIn: parent
                    visible: root.selected.kind === "audio"
                    text: "♪ " + (root.selected.name || "")
                    color: "#d0d6e0"
                    font.pixelSize: Theme.fontTitle
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.margins: 6
                    width: previewTag.implicitWidth + 12
                    height: 17
                    radius: 3
                    color: "#e6121418"
                    border.width: 1
                    border.color: Theme.preview

                    Text {
                        id: previewTag
                        anchors.centerIn: parent
                        text: qsTr("APERÇU · HORS ANTENNE")
                        color: Theme.preview
                        font.pixelSize: 9
                        font.weight: Font.Bold
                    }
                }
            }

            RowLayout {
                visible: root.selectedId.length > 0 && root.selected.missing !== true
                         && (root.selected.kind === "video" || root.selected.kind === "audio")
                Layout.fillWidth: true
                spacing: 6

                LButton {
                    objectName: "previewPlayButton"
                    readonly property bool here: PreviewEngine.source.toString() === (root.selected.source || "")
                    text: here && PreviewEngine.playing ? qsTr("Pause") : qsTr("Aperçu")
                    hint: qsTr("Lire le média ici, sans rien envoyer aux sorties")
                    onClicked: {
                        if (!here) {
                            PreviewEngine.load(root.selected.source)
                            previewAutoplay.armed = true
                        } else if (PreviewEngine.playing) {
                            PreviewEngine.pause()
                        } else {
                            PreviewEngine.play()
                        }
                    }
                    Connections {
                        id: previewAutoplay
                        property bool armed: false
                        target: PreviewEngine
                        function onLoadedChanged() {
                            if (previewAutoplay.armed && PreviewEngine.loaded) {
                                previewAutoplay.armed = false
                                PreviewEngine.play()
                            }
                        }
                    }
                }

                Slider {
                    objectName: "previewTimeline"
                    Layout.fillWidth: true
                    from: 0
                    to: Math.max(1, PreviewEngine.duration)
                    enabled: PreviewEngine.seekable && PreviewEngine.source.toString() === (root.selected.source || "")
                    value: PreviewEngine.position
                    onMoved: PreviewEngine.seek(value)
                }

                LCheck {
                    objectName: "previewSoundBox"
                    text: qsTr("Son")
                    checked: !PreviewEngine.muted
                    hint: qsTr("Le son de l'aperçu sort sur la même sortie audio que le direct : à n'activer que hors culte")
                    onToggled: PreviewEngine.muted = !checked
                }
            }

            FullText {
                visible: PreviewEngine.error.length > 0 && root.selectedId.length > 0
                Layout.fillWidth: true
                text: qsTr("Aperçu impossible : %1").arg(PreviewEngine.error)
                color: Theme.error
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.WordWrap
                maximumLineCount: 3
            }

            // --- Liste de lecture ------------------------------------------------------------------------------
            RowLayout {
                visible: root.selectedId.length > 0
                Layout.fillWidth: true
                spacing: 6

                LComboBox {
                    id: playlistBox
                    objectName: "mediaPlaylistBox"
                    Layout.fillWidth: true
                    textRole: "name"
                    valueRole: "id"
                    model: Studio.playlists
                    enabled: Studio.playlists.length > 0
                    disabledReason: qsTr("Aucune liste de lecture : créez-en une dans l'onglet Listes")
                }

                LButton {
                    objectName: "addToPlaylistButton"
                    text: qsTr("Ajouter à la liste")
                    enabled: Studio.playlists.length > 0 && playlistBox.currentIndex >= 0
                    disabledReason: qsTr("Aucune liste de lecture : créez-en une dans l'onglet Listes")
                    onClicked: Studio.addToPlaylist(playlistBox.currentValue, root.selectedId)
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

            // Composition en direct : le média reste en fond du programme, les diapositives n'apportent que leur texte.
            LButton {
                objectName: "mediaPinButton"
                Layout.fillWidth: true
                readonly property bool pinnedHere: Live.mix.background !== undefined && Live.mix.background.mode === "pinned"
                                                   && Live.mix.background.mediaId === root.selectedId
                text: pinnedHere ? qsTr("Épinglé en fond du direct ✓") : qsTr("Épingler en fond du direct")
                active: pinnedHere
                accent: Theme.ok
                hint: pinnedHere ? qsTr("Cliquer pour détacher : chaque diapositive retrouve son propre fond")
                                 : qsTr("Ce média reste en fond du programme quand les diapositives changent : versets ou paroles par-dessus une vidéo, sans la couper")
                enabled: root.selectedId.length > 0 && root.selected.missing !== true && Live.serviceOpen
                         && (root.selected.kind === "video" || root.selected.kind === "image")
                disabledReason: root.selectedId.length === 0 ? qsTr("Sélectionnez un média")
                              : (root.selected.missing === true ? qsTr("Le fichier de ce média est introuvable")
                              : (!Live.serviceOpen ? qsTr("Ouvrez d'abord un service") : qsTr("Seule une vidéo ou une image peut rester en fond")))
                onClicked: pinnedHere ? Live.unpinBackground() : Live.pinBackground(root.selectedId)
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
