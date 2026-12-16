import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import Lyne.Backend

// Fenêtre principale de Lyne Studio. De gauche à droite : Bibliothèque (ce
// qu'on peut ajouter), Déroulé (l'ordre de passage), Édition (les diapositives
// de l'élément choisi) au-dessus des moniteurs EN DIRECT et SUIVANT, puis
// Inspecteur (les propriétés). En bas, la barre de commande du direct et la
// barre d'état. Les zones latérales se replient en un rail à leur nom ;
// l'inspecteur se replie de lui-même quand la fenêtre est étroite.
ApplicationWindow {
    id: window

    width: 1500
    height: 920
    minimumWidth: 1180
    minimumHeight: 720
    visible: true
    color: Theme.bg
    title: Live.serviceOpen ? qsTr("%1 — Lyne Studio").arg(Live.serviceName) : qsTr("Lyne Studio")

    // Zones latérales : 0 = automatique (selon la largeur de la fenêtre), 1 = montrée, 2 = repliée.
    property int libraryChoice: 0
    property int inspectorChoice: 0
    readonly property bool narrow: width < 1360
    readonly property bool showLibrary: libraryChoice === 0 ? true : libraryChoice === 1
    readonly property bool showInspector: inspectorChoice === 0 ? !narrow : inspectorChoice === 1
    property bool showJournal: false
    property int copiedItem: -1
    // Espace de travail du centre : « edition » (diapositives de l'élément choisi) ou « bible ».
    property string workspace: "edition"
    // En régie, les moniteurs PREVIEW et LIVE passent au-dessus des pistes ; ailleurs, sous l'espace de travail.
    onWorkspaceChanged: arrangeCenter()
    function arrangeCenter() {
        const monitorsFirst = workspace === "regie"
        if ((centerSplit.itemAt(0) === monitorsPanel) !== monitorsFirst)
            centerSplit.moveItem(1, 0)
    }

    function openBible() {
        window.workspace = "bible"
        biblePanel.focusField()
    }

    // Dernier message adressé à l'opérateur (succès, avertissement, erreur).
    property string noticeText: ""
    property string noticeLevel: "info"

    Connections {
        target: Studio
        function onNotice(level, text) {
            window.noticeLevel = level
            window.noticeText = text
            noticeTimer.restart()
        }
    }

    Connections {
        target: Cloud
        function onNotice(level, text) {
            window.noticeLevel = level
            window.noticeText = text
            noticeTimer.restart()
        }
    }

    Connections {
        target: Catalog
        function onNotice(level, text) {
            window.noticeLevel = level
            window.noticeText = text
            noticeTimer.restart()
        }
    }

    // Animations suspendues parce que la sortie ralentissait : l'opérateur le sait tout de suite.
    // La salle vient de perdre, ou de retrouver, ce qui est au programme : l'opérateur le voit passer.
    Connections {
        target: Air
        function onNotice(level, text) {
            window.noticeLevel = level
            window.noticeText = text
            noticeTimer.restart()
        }
    }

    Connections {
        target: Motion
        function onNotice(level, text) {
            window.noticeLevel = level
            window.noticeText = text
            noticeTimer.restart()
        }
    }

    // Un clic sur une commande grisée reçoit une réponse : la raison, en clair.
    Connections {
        target: CommandHelp
        function onRefused(label, reason) {
            window.noticeLevel = "warning"
            window.noticeText = label.length > 1 ? qsTr("« %1 » est indisponible : %2").arg(label).arg(reason)
                                                 : qsTr("Commande indisponible : %1").arg(reason)
            noticeTimer.restart()
        }
    }

    Timer {
        id: noticeTimer
        interval: 9000
        onTriggered: window.noticeText = ""
    }

    function requestRemoveItem(index, title) {
        if (index < 0)
            return
        // Retirer l'élément au programme mérite une confirmation ; le reste se rattrape avec Annuler.
        if (index === Live.liveItem && Live.onAir) {
            confirmDialog.ask(Air.live ? qsTr("Retirer l'élément en direct ?") : qsTr("Retirer l'élément au programme ?"),
                              qsTr("« %1 » est en ce moment au programme. Il restera affiché jusqu'au prochain envoi, mais disparaîtra du déroulé. Cette suppression peut être annulée (Édition > Annuler).").arg(title),
                              qsTr("Retirer du déroulé"), () => Studio.removeItem(index))
        } else {
            Studio.removeItem(index)
        }
    }

    function pasteItem() {
        if (window.copiedItem < 0 || window.copiedItem >= Live.rundown.count)
            return
        const target = Live.selectedItem >= 0 ? Live.selectedItem + 1 : Live.rundown.count
        const copy = Studio.duplicateItem(window.copiedItem)
        if (copy >= 0 && copy !== target)
            Studio.moveItem(copy, Math.min(copy < target ? target - 1 : target, Live.rundown.count - 1))
    }

    // Bandeau d'alerte ou d'information affiché sous la barre supérieure.
    component Banner: Rectangle {
        id: banner

        property string message: ""
        property color tone: Theme.warn
        default property alias extra: bannerRow.data

        Layout.fillWidth: true
        implicitHeight: Math.max(bannerText.implicitHeight + 14, 38)
        radius: Theme.radius
        color: Qt.rgba(tone.r, tone.g, tone.b, 0.16)
        border.width: 1
        border.color: tone

        RowLayout {
            id: bannerRow
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 8
            spacing: 8

            Text {
                id: bannerText
                Layout.fillWidth: true
                text: banner.message
                color: banner.tone
                font.pixelSize: Theme.fontBase
                font.weight: Font.DemiBold
                wrapMode: Text.WordWrap
            }
        }
    }

    // Le clavier de la régie : il revient ici dès qu'on clique hors d'un champ de saisie (KeyboardHome),
    // pour que les raccourcis du direct agissent.
    Item {
        objectName: "keyboardHome"
        focus: true
    }

    // --- Raccourcis de régie, personnalisables (Aide > Raccourcis) --------------------
    Shortcut { sequences: [Shortcuts.sequences.next, Shortcuts.sequences.nextAlt]; context: Qt.ApplicationShortcut; onActivated: Live.next() }
    Shortcut { sequences: [Shortcuts.sequences.previous, Shortcuts.sequences.previousAlt]; context: Qt.ApplicationShortcut; onActivated: Live.previous() }
    Shortcut { sequence: Shortcuts.sequences.black; context: Qt.ApplicationShortcut; onActivated: Live.toggleBlack() }
    Shortcut { sequence: Shortcuts.sequences.safety; context: Qt.ApplicationShortcut; onActivated: Live.toggleSafety() }
    Shortcut { sequence: Shortcuts.sequences.sendLive; context: Qt.ApplicationShortcut; onActivated: Live.sendSelectionLive() }
    Shortcut { sequence: Shortcuts.sequences.rehearsal; context: Qt.ApplicationShortcut; onActivated: Live.rehearsal = !Live.rehearsal }
    Shortcut { sequence: Shortcuts.sequences.clearText; context: Qt.ApplicationShortcut; onActivated: Live.setTextCleared(!Live.textCleared) }
    Shortcut { sequence: Shortcuts.sequences.clearAll; context: Qt.ApplicationShortcut; onActivated: Live.clearAll() }
    Shortcut { sequence: Shortcuts.sequences.clearMedia; context: Qt.ApplicationShortcut; onActivated: Live.setMediaCleared(!Live.mediaCleared) }
    Shortcut { sequence: Shortcuts.sequences.announcements; context: Qt.ApplicationShortcut; onActivated: Live.startAnnouncements() }
    Shortcut { sequence: Shortcuts.sequences.clearAnnouncements; context: Qt.ApplicationShortcut; onActivated: Live.clearAnnouncements() }
    Shortcut {
        sequence: Shortcuts.sequences.playPause
        context: Qt.ApplicationShortcut
        onActivated: ProgramSequence.loaded ? ProgramSequence.togglePlay()
                                            : (MediaEngine.state === "playing" ? MediaEngine.pause() : MediaEngine.play())
    }
    Shortcut { sequence: "Ctrl+B"; context: Qt.ApplicationShortcut; onActivated: window.openBible() }
    Shortcut { sequences: [StandardKey.Undo]; onActivated: Studio.undo() }
    Shortcut { sequences: [StandardKey.Redo]; onActivated: Studio.redo() }

    menuBar: MenuBar {
        Menu {
            title: qsTr("Fichier")
            MenuItem { text: qsTr("Nouveau service…"); onTriggered: newServiceDialog.ask("") }
            MenuItem { text: qsTr("Ouvrir un service"); onTriggered: { window.libraryChoice = 1; library.currentTab = 0 } }
            MenuItem {
                text: qsTr("Enregistrer")
                enabled: Live.serviceOpen
                onTriggered: { window.noticeLevel = "info"; window.noticeText = qsTr("Rien à enregistrer : chaque modification est déjà écrite sur ce poste."); noticeTimer.restart() }
            }
            MenuItem { text: qsTr("Enregistrer sous…"); enabled: Live.serviceOpen; onTriggered: saveAsDialog.ask(qsTr("%1 (copie)").arg(Live.serviceName)) }
            MenuSeparator { }
            MenuItem { text: qsTr("Importer une traduction biblique…"); onTriggered: { window.libraryChoice = 1; library.currentTab = 3 } }
            MenuItem { text: qsTr("Espace Bible (Ctrl+B)"); onTriggered: window.openBible() }
            MenuItem { text: qsTr("Importer des paroles de chant…"); onTriggered: songDialog.edit("") }
            MenuItem { text: qsTr("Importer un média…"); onTriggered: { window.libraryChoice = 1; library.currentTab = 4 } }
            MenuSeparator { }
            MenuItem { text: qsTr("Importer un service (.lyne-show)…"); onTriggered: importShowDialog.open() }
            MenuItem { text: qsTr("Exporter le service (.lyne-show)…"); enabled: Live.serviceOpen; onTriggered: exportShowDialog.open() }
            MenuItem { text: qsTr("Sauvegarder la base de la bibliothèque…"); onTriggered: backupDialog.open() }
            MenuSeparator { }
            MenuItem { text: qsTr("Raccourcis clavier…"); onTriggered: shortcutsDialog.open() }
            MenuItem { text: qsTr("Quitter"); onTriggered: window.close() }
        }

        Menu {
            title: qsTr("Édition")
            MenuItem { text: Studio.canUndo ? qsTr("Annuler : %1").arg(Studio.undoText) : qsTr("Annuler"); enabled: Studio.canUndo; onTriggered: Studio.undo() }
            MenuItem { text: Studio.canRedo ? qsTr("Rétablir : %1").arg(Studio.redoText) : qsTr("Rétablir"); enabled: Studio.canRedo; onTriggered: Studio.redo() }
            MenuSeparator { }
            MenuItem { text: qsTr("Copier l'élément"); enabled: Live.selectedItem >= 0; onTriggered: window.copiedItem = Live.selectedItem }
            MenuItem { text: qsTr("Coller l'élément"); enabled: window.copiedItem >= 0 && window.copiedItem < Live.rundown.count; onTriggered: window.pasteItem() }
            MenuItem { text: qsTr("Dupliquer l'élément"); enabled: Live.selectedItem >= 0; onTriggered: Studio.duplicateItem(Live.selectedItem) }
            MenuItem { text: qsTr("Supprimer l'élément"); enabled: Live.selectedItem >= 0; onTriggered: window.requestRemoveItem(Live.selectedItem, Live.selectedItemTitle) }
        }

        Menu {
            title: qsTr("Affichage")
            MenuItem { text: qsTr("Bibliothèque"); checkable: true; checked: window.showLibrary; onTriggered: window.libraryChoice = window.showLibrary ? 2 : 1 }
            MenuItem { text: qsTr("Inspecteur"); checkable: true; checked: window.showInspector; onTriggered: window.inspectorChoice = window.showInspector ? 2 : 1 }
            MenuItem { text: qsTr("Journal technique"); checkable: true; checked: window.showJournal; onTriggered: window.showJournal = !window.showJournal }
            MenuSeparator { }
            MenuItem { text: qsTr("Configuration des écrans et retour scène…"); onTriggered: screenDialog.open() }
            MenuItem { text: qsTr("Régie audiovisuelle…"); onTriggered: avDialog.open() }
            MenuItem {
                text: qsTr("Plein écran")
                checkable: true
                checked: window.visibility === Window.FullScreen
                onTriggered: window.visibility === Window.FullScreen ? window.showNormal() : window.showFullScreen()
            }
        }

        Menu {
            title: qsTr("Présentation")
            MenuItem { text: qsTr("Démarrer au début du déroulé"); enabled: Live.serviceOpen && Live.rundown.count > 0; onTriggered: Live.start() }
            MenuItem { text: qsTr("Diapositive précédente"); enabled: Live.hasPrevious; onTriggered: Live.previous() }
            MenuItem { text: qsTr("Diapositive suivante"); enabled: Live.hasNext; onTriggered: Live.next() }
            MenuItem { text: qsTr("Envoyer la sélection en direct"); enabled: Live.selectedItem >= 0; onTriggered: Live.sendSelectionLive() }
            MenuItem { text: qsTr("Appliquer les retouches au direct"); enabled: Live.programPending; onTriggered: Live.applyProgramEdits() }
            MenuItem { text: qsTr("Mode répétition"); checkable: true; checked: Live.rehearsal; enabled: Live.serviceOpen; onTriggered: Live.rehearsal = !Live.rehearsal }
            MenuSeparator { }
            MenuItem { text: qsTr("Écran noir"); checkable: true; checked: Live.black; onTriggered: Live.toggleBlack() }
            MenuItem { text: qsTr("Afficher la diapositive de sécurité"); checkable: true; checked: Live.safety; onTriggered: Live.toggleSafety() }
            MenuItem { text: qsTr("Effacer le calque texte"); checkable: true; checked: Live.textCleared; onTriggered: Live.setTextCleared(!Live.textCleared) }
            MenuItem { text: qsTr("Effacer le média"); checkable: true; checked: Live.mediaCleared; onTriggered: Live.setMediaCleared(!Live.mediaCleared) }
            MenuItem { text: qsTr("Arrêter le média"); enabled: MediaEngine.loaded && MediaEngine.state !== "stopped"; onTriggered: MediaEngine.stop() }
            MenuSeparator { }
            MenuItem { text: qsTr("Marquer le service comme terminé"); enabled: Live.serviceOpen && Live.serviceStatus !== "done"; onTriggered: Studio.setServiceStatus("done") }
            MenuItem { text: qsTr("Remettre le service en préparation"); enabled: Live.serviceOpen && Live.serviceStatus !== "preparation"; onTriggered: Studio.setServiceStatus("preparation") }
        }

        Menu {
            title: qsTr("Régie AV")
            MenuItem { text: qsTr("Périphériques et connexion OBS…"); onTriggered: avDialog.open() }
            MenuSeparator { }
            MenuItem { text: qsTr("Console audio — non prise en charge (aucun adaptateur)"); enabled: false }
            MenuItem { text: qsTr("Caméras et commutation — non prises en charge (aucun adaptateur)"); enabled: false }
            MenuItem { text: qsTr("Démarrer ou arrêter la diffusion — non pris en charge (OBS est seulement lu)"); enabled: false }
        }

        Menu {
            title: qsTr("Outils")
            MenuItem { text: qsTr("Télécommande…"); onTriggered: remoteDialog.open() }
            MenuItem { text: qsTr("Lyne Admin…"); onTriggered: cloudDialog.open() }
            MenuItem { text: qsTr("Journal technique"); onTriggered: window.showJournal = true }
            MenuItem { text: qsTr("Assistant IA — pas encore disponible (Phase 3)"); enabled: false }
        }

        Menu {
            title: qsTr("Aide")
            MenuItem { text: qsTr("Raccourcis clavier…"); onTriggered: shortcutsDialog.open() }
            MenuItem { text: qsTr("À propos de Lyne Studio"); onTriggered: aboutDialog.open() }
        }
    }

    // --- Dialogues ------------------------------------------------------------------------
    PromptDialog {
        id: newServiceDialog
        title: qsTr("Nouveau service")
        label: qsTr("Nom du service (par exemple « Culte du 13 décembre »)")
        confirmText: qsTr("Créer")
        onSubmitted: (text) => Studio.newService(text)
    }

    PromptDialog {
        id: renameDialog
        title: qsTr("Renommer le service")
        confirmText: qsTr("Renommer")
        onSubmitted: (text) => Studio.renameService(text)
    }

    PromptDialog {
        id: saveAsDialog
        title: qsTr("Enregistrer sous")
        label: qsTr("Une copie indépendante du service est créée sous ce nom et devient le service ouvert.")
        confirmText: qsTr("Créer la copie")
        onSubmitted: (text) => Studio.saveServiceAs(text)
    }

    FileDialog {
        id: exportShowDialog
        title: qsTr("Exporter le service avec ses médias")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "lyne-show"
        nameFilters: [qsTr("Paquet Lyne (*.lyne-show)")]
        onAccepted: Studio.exportService(selectedFile)
    }

    FileDialog {
        id: backupDialog
        title: qsTr("Sauvegarder la base de la bibliothèque")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "sqlite"
        nameFilters: [qsTr("Base Lyne Studio (*.sqlite)")]
        onAccepted: Studio.backupLibrary(selectedFile)
    }

    FileDialog {
        id: importShowDialog
        title: qsTr("Importer un service")
        nameFilters: [qsTr("Paquet Lyne (*.lyne-show)")]
        onAccepted: Studio.importShow(selectedFile)
    }

    ConfirmDialog { id: confirmDialog }
    SongDialog { id: songDialog }
    ScreenConfigDialog { id: screenDialog }
    AvDialog { id: avDialog }
    ShortcutsDialog { id: shortcutsDialog }
    PresentationImportDialog { id: presentationDialog }

    LDialog {
        id: remoteDialog
        objectName: "remoteDialog"
        title: qsTr("Télécommandes Lyne Remote")
        width: 660
        height: Math.min(820, window.height - 60)
        ControlPanel { anchors.fill: parent }
        actions: [ LButton { text: qsTr("Fermer"); onClicked: remoteDialog.close() } ]
    }

    LDialog {
        id: cloudDialog
        objectName: "cloudDialog"
        title: qsTr("Lyne Admin — synchronisation")
        width: 680
        height: Math.min(820, window.height - 60)
        CloudPanel { anchors.fill: parent }
        actions: [ LButton { text: qsTr("Fermer"); onClicked: cloudDialog.close() } ]
    }

    LDialog {
        id: aboutDialog
        title: qsTr("À propos de Lyne Studio")
        width: 480

        Text {
            anchors.fill: parent
            wrapMode: Text.WordWrap
            color: Theme.text
            font.pixelSize: Theme.fontBase
            lineHeight: 1.3
            text: qsTr("Lyne Studio %1\nQt %2 · %3\n\nRégie de présentation audiovisuelle en direct. La projection fonctionne sans Internet, sans compte cloud et sans IA.\n\nBibliothèque locale : %4")
                      .arg(AppInfo.version).arg(AppInfo.qtVersion).arg(AppInfo.system).arg(Studio.libraryPath)
        }
        actions: [ LButton { text: qsTr("Fermer"); onClicked: aboutDialog.close() } ]
    }

    // --- Contenu ----------------------------------------------------------------------------
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.gap
        spacing: Theme.gap

        TopBar {
            Layout.fillWidth: true
            onNewServiceRequested: newServiceDialog.ask("")
            onRenameRequested: renameDialog.ask(Live.serviceName)
            onScreensRequested: screenDialog.open()
            onRemoteRequested: remoteDialog.open()
            onCloudRequested: cloudDialog.open()
            onAvRequested: avDialog.open()
        }

        // --- Bandeaux d'alerte ---------------------------------------------------------------
        Banner {
            visible: AppInfo.startupError.length > 0
            tone: Theme.error
            message: qsTr("Bibliothèque locale indisponible — rien ne pourra être enregistré. %1").arg(AppInfo.startupError)
        }

        Banner {
            objectName: "outputLostBanner"
            visible: AudienceOutput.targetLost || StageOutput.targetLost
            message: (AudienceOutput.targetLost ? qsTr("Écran de l'Assemblée « %1 » déconnecté. ").arg(AudienceOutput.targetScreenName) : "")
                     + (StageOutput.targetLost ? qsTr("Écran du retour scène « %1 » déconnecté. ").arg(StageOutput.targetScreenName) : "")
                     + qsTr("Le programme et le déroulé sont conservés ; la sortie reprendra dès que l'écran sera rebranché.")
        }

        Banner {
            objectName: "displaySleepBanner"
            visible: DisplayAwake.needed && !DisplayAwake.active
            message: DisplayAwake.statusText
        }

        Banner {
            visible: AudienceOutput.lastError.length > 0 && !AudienceOutput.active
            tone: Theme.error
            message: AudienceOutput.lastError
        }

        Banner {
            visible: Live.programWarnings.length > 0
            tone: Theme.error
            message: qsTr("Média manquant au programme : %1. La diapositive est affichée sans ce média.").arg(Live.programWarnings.join(", "))
        }

        // Un appareil a présenté un secret de jumelage valide : la décision se prend ici, sur le poste.
        Banner {
            id: approvalBanner
            objectName: "approvalBanner"

            readonly property var request: ControlServer.pendingRequests.length > 0 ? ControlServer.pendingRequests[0] : null

            visible: request !== null
            tone: Theme.warn
            message: request ? qsTr("Télécommande « %1 »%2, depuis %3 : approuver cet appareil ?")
                                   .arg(request.name).arg(request.platform.length > 0 ? " (" + request.platform + ")" : "").arg(request.address)
                             : ""

            LButton {
                text: qsTr("Régisseur")
                hint: qsTr("Toutes les capacités de pilotage du direct")
                primary: true
                onClicked: ControlServer.approve(approvalBanner.request.pairingId, "operator")
            }
            LButton {
                text: qsTr("Assistant")
                hint: qsTr("Précédent, suivant, noir et sécurité")
                onClicked: ControlServer.approve(approvalBanner.request.pairingId, "assistant")
            }
            LButton {
                text: qsTr("Lecture seule")
                hint: qsTr("Voit le direct, ne commande rien")
                onClicked: ControlServer.approve(approvalBanner.request.pairingId, "viewer")
            }
            LButton {
                text: qsTr("Refuser")
                accent: Theme.error
                onClicked: ControlServer.refuse(approvalBanner.request.pairingId)
            }
        }

        Banner {
            objectName: "resumeBanner"
            visible: Live.resumeAvailable
            tone: Theme.selection
            message: qsTr("Ce service était au programme lors de la dernière fermeture : %1.").arg(Live.resumeLabel)

            LButton { text: qsTr("Reprendre ici"); primary: true; accent: Theme.live; onClicked: Live.resume() }
            LButton { text: qsTr("Ignorer"); onClicked: Live.dismissResume() }
        }

        Banner {
            objectName: "noticeBanner"
            visible: window.noticeText.length > 0
            tone: window.noticeLevel === "error" ? Theme.error : (window.noticeLevel === "warning" ? Theme.warn : Theme.ok)
            message: window.noticeText

            LButton { text: "✕"; implicitWidth: 28; implicitHeight: 26; onClicked: window.noticeText = "" }
        }

        // --- Zone de travail : panneaux redimensionnables ; les zones latérales se replient en rail ----
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Theme.gap - 2

            CollapsedRail {
                objectName: "libraryRail"
                visible: !window.showLibrary
                Layout.fillHeight: true
                title: qsTr("Bibliothèque")
                glyph: "›"
                hint: qsTr("Rouvrir la bibliothèque")
                onExpandRequested: window.libraryChoice = 1
            }

        SplitView {
            id: workArea
            Layout.fillWidth: true
            Layout.fillHeight: true
            orientation: Qt.Horizontal

            handle: Rectangle {
                implicitWidth: 8
                implicitHeight: 8
                color: SplitHandle.pressed ? Theme.selection : (SplitHandle.hovered ? Theme.border : "transparent")
            }

            LibraryPanel {
                id: library
                objectName: "libraryPanel"
                visible: window.showLibrary
                SplitView.preferredWidth: window.narrow ? 280 : 320
                SplitView.minimumWidth: 250
                collapsible: true
                collapseGlyph: "‹"
                collapseHint: qsTr("Replier la bibliothèque pour laisser la place au direct")
                onCollapseRequested: window.libraryChoice = 2
                onNewServiceRequested: newServiceDialog.ask("")
                onDeleteServiceRequested: (serviceId, name) => confirmDialog.ask(
                    qsTr("Supprimer ce service ?"),
                    qsTr("« %1 » sera supprimé de la bibliothèque avec son déroulé et ses diapositives. Cette suppression est définitive. Les chants, médias et traductions de la bibliothèque ne sont pas touchés.").arg(name),
                    qsTr("Supprimer définitivement"), () => Studio.deleteService(serviceId))
                onEditSongRequested: (songId) => songDialog.edit(songId)
                onDeleteSongRequested: (songId, title) => confirmDialog.ask(
                    qsTr("Supprimer ce chant ?"),
                    qsTr("« %1 » sera supprimé de la bibliothèque. Les services qui l'utilisent déjà gardent leurs diapositives.").arg(title),
                    qsTr("Supprimer le chant"), () => Studio.deleteSong(songId))
                onDevicesRequested: avDialog.open()
                onDeletePlaylistRequested: (playlistId, name) => confirmDialog.ask(
                    qsTr("Supprimer cette liste de lecture ?"),
                    qsTr("La liste « %1 » sera supprimée. Ses médias restent dans la bibliothèque, et les services où elle a déjà été ajoutée ne changent pas.").arg(name),
                    qsTr("Supprimer la liste"), () => Studio.deletePlaylist(playlistId))
                onRemoveKeptRequested: (id, title) => confirmDialog.ask(
                    qsTr("Retirer cet élément de la bibliothèque ?"),
                    qsTr("« %1 » ne sera plus proposé dans l'onglet Contenus. Les services qui l'utilisent déjà gardent leurs diapositives.").arg(title),
                    qsTr("Retirer de la bibliothèque"), () => Catalog.removeKept(id))
                onBibleRequested: (query) => {
                    if (query.trim().length > 0)
                        Bible.query = query
                    window.openBible()
                }
                onDeleteTranslationRequested: (translationId, name) => confirmDialog.ask(
                    qsTr("Retirer cette traduction ?"),
                    qsTr("« %1 » sera retirée de ce poste avec tous ses versets. Les passages déjà placés dans des services gardent leurs diapositives. Pour la retrouver, il faudra réimporter son fichier.").arg(name),
                    qsTr("Retirer la traduction"), () => Studio.deleteTranslation(translationId))
            }

            RundownPanel {
                onPresentationRequested: presentationDialog.start()
                id: rundown
                objectName: "rundownPanel"
                SplitView.preferredWidth: window.narrow ? 270 : 300
                SplitView.minimumWidth: 240
                onRemoveRequested: (index, title) => window.requestRemoveItem(index, title)
            }

            SplitView {
                id: centerSplit
                orientation: Qt.Vertical
                SplitView.fillWidth: true
                SplitView.minimumWidth: 360

                handle: Rectangle {
                    implicitWidth: 8
                    implicitHeight: 8
                    color: SplitHandle.pressed ? Theme.selection : (SplitHandle.hovered ? Theme.border : "transparent")
                }

                // Espace de travail : l'édition ou la Bible. Le déroulé, les moniteurs et la barre de
                // commande restent en place, et le direct continue pendant qu'on cherche.
                Item {
                    SplitView.fillHeight: true
                    SplitView.minimumHeight: 180

                    SlidesPanel {
                        objectName: "editionPanel"
                        anchors.fill: parent
                        visible: window.workspace === "edition"
                        onWorkspaceRequested: (name) => name === "bible" ? window.openBible() : window.workspace = name
                    }

                    BiblePanel {
                        id: biblePanel
                        objectName: "biblePanel"
                        anchors.fill: parent
                        visible: window.workspace === "bible"
                        onWorkspaceRequested: (name) => window.workspace = name
                    }

                    RegiePanel {
                        objectName: "regiePanel"
                        anchors.fill: parent
                        visible: window.workspace === "regie"
                        onWorkspaceRequested: (name) => name === "bible" ? window.openBible() : window.workspace = name
                    }
                }

                PreviewPanel {
                    id: monitorsPanel
                    objectName: "monitorsPanel"
                    regieMode: window.workspace === "regie"
                    // Les moniteurs prennent la place que leur laisse la fenêtre, sans jamais étouffer l'édition.
                    // La Bible et la timeline d'une séquence demandent de la hauteur : les moniteurs leur en cèdent.
                    // En régie, les moniteurs PREVIEW et LIVE passent en haut et prennent plus de place.
                    SplitView.preferredHeight: window.workspace === "regie" ? Math.max(220, Math.min(420, window.height * 0.34))
                                             : window.workspace === "bible" || (window.workspace === "edition" && Live.selectedItemKind === "sequence")
                                               ? Math.max(190, Math.min(260, window.height * 0.24))
                                                                           : Math.max(200, Math.min(380, window.height * 0.3))
                    SplitView.minimumHeight: 180
                }
            }

            InspectorPanel {
                objectName: "inspectorPanel"
                visible: window.showInspector
                SplitView.preferredWidth: 310
                SplitView.minimumWidth: 260
                collapsible: true
                collapseGlyph: "›"
                collapseHint: qsTr("Replier l'inspecteur")
                onCollapseRequested: window.inspectorChoice = 2
                onWorkspaceRequested: (name) => window.workspace = name
            }
        }

            CollapsedRail {
                objectName: "inspectorRail"
                visible: !window.showInspector
                Layout.fillHeight: true
                title: qsTr("Inspecteur")
                glyph: "‹"
                hint: window.narrow && window.inspectorChoice === 0
                      ? qsTr("Inspecteur replié faute de place : cliquez pour l'ouvrir")
                      : qsTr("Rouvrir l'inspecteur")
                onExpandRequested: window.inspectorChoice = 1
            }
        }

        CommandBar { objectName: "commandBar"; Layout.fillWidth: true }

        JournalPanel {
            visible: window.showJournal
            Layout.fillWidth: true
            Layout.preferredHeight: 170
        }

        // --- Barre d'état -------------------------------------------------------------------------
        // Des segments qui passent à la ligne quand la fenêtre est étroite : rien n'est coupé. Quand la
        // souris survole une commande grisée, la raison prend la place de l'état, sans rien déplacer.
        Item {
            id: statusBar
            objectName: "statusBar"
            Layout.fillWidth: true
            implicitHeight: Math.max(statusFlow.implicitHeight, 16)

            component Segment: Text {
                color: Theme.textDim
                font.pixelSize: Theme.fontSmall
                // Un segment plus large que la fenêtre se replie sur lui-même plutôt que d'être coupé.
                width: Math.min(implicitWidth, statusBar.width)
                wrapMode: Text.WordWrap
            }

            Flow {
                id: statusFlow
                anchors.left: parent.left
                anchors.right: parent.right
                spacing: 16
                opacity: CommandHelp.hint.length > 0 ? 0 : 1

                Segment { text: qsTr("Écrans : %1%2").arg(ScreenManager.count).arg(DisplayAwake.active ? qsTr(" (veille empêchée)") : "") }
                // Trois réalités, trois segments, lus dans l'état d'antenne comme le reste de la régie :
                // ce que voit la salle, le retour scène, la diffusion en ligne.
                // Ce qui est à l'antenne et où cela va, en une phrase (U2) : la même lecture que les moniteurs.
                Segment {
                    objectName: "roomSegment"
                    text: Air.antennaText
                    color: Air.roomTone === "error" ? Theme.error
                         : (Air.roomTone === "warn" ? Theme.warn : (Air.roomShowing ? Theme.text : Theme.textDim))
                    font.weight: Air.program === "program" ? Font.DemiBold : Font.Normal
                }
                Segment {
                    objectName: "stageSegment"
                    text: Air.stageText
                    color: Theme.tone(Air.stageTone)
                }
                Segment {
                    objectName: "streamSegment"
                    text: Air.streamText
                    color: Air.stream === "live" ? Theme.stream : (Air.stream === "failed" ? Theme.error : Theme.textDim)
                }
                Segment { text: qsTr("Média : %1").arg(MediaEngine.sourceName.length > 0 ? MediaEngine.sourceName : qsTr("aucun")) }
                Segment {
                    text: ControlServer.listening ? qsTr("Télécommandes connectées : %1").arg(ControlServer.sessionCount)
                                                  : qsTr("Télécommande arrêtée")
                }
                Segment {
                    visible: SystemMonitor.cpuPercent >= 0 || SystemMonitor.memoryMegabytes >= 0
                    text: (SystemMonitor.cpuPercent >= 0 ? qsTr("CPU %1 %").arg(SystemMonitor.cpuPercent) : "")
                          + (SystemMonitor.cpuPercent >= 0 && SystemMonitor.memoryMegabytes >= 0 ? " · " : "")
                          + (SystemMonitor.memoryMegabytes >= 0 ? qsTr("%1 Mo").arg(SystemMonitor.memoryMegabytes) : "")
                    color: SystemMonitor.cpuPercent > 85 ? Theme.warn : Theme.textDim
                    font.family: Theme.mono
                }
                Segment {
                    visible: SystemMonitor.storageFreeText.length > 0
                    text: SystemMonitor.storageFreeText
                    color: SystemMonitor.storageLow ? Theme.error : Theme.textDim
                }
                // Le journal ne parle ici que d'un problème : les événements ordinaires se lisent dans le Journal,
                // pour ne jamais contredire l'état présent (« Caméra en base… » alors qu'elle a été retirée).
                Segment {
                    objectName: "journalSegment"
                    visible: Journal.lastMessage.length > 0 && Journal.lastLevel !== "info"
                    text: Journal.lastMessage
                    color: Journal.lastLevel === "erreur" ? Theme.error : Theme.warn
                }
            }

            FullText {
                objectName: "commandHint"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                visible: CommandHelp.hint.length > 0
                text: CommandHelp.hintLabel.length > 1 ? qsTr("« %1 » est indisponible : %2").arg(CommandHelp.hintLabel).arg(CommandHelp.hint)
                                                       : qsTr("Commande indisponible : %1").arg(CommandHelp.hint)
                color: Theme.warn
                font.pixelSize: Theme.fontSmall
                font.weight: Font.DemiBold
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }
        }
    }
}
