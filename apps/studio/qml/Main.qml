import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import Lyne.Backend

// Fenêtre principale de Lyne Studio : bibliothèque, déroulé, diapositives,
// aperçus, inspecteur et barre de commande directe.
ApplicationWindow {
    id: window

    width: 1500
    height: 920
    minimumWidth: 1180
    minimumHeight: 720
    visible: true
    color: Theme.bg
    title: Live.serviceOpen ? qsTr("%1 — Lyne Studio").arg(Live.serviceName) : qsTr("Lyne Studio")

    property bool showLibrary: true
    property bool showInspector: true
    property bool showJournal: false
    property int copiedItem: -1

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

    Timer {
        id: noticeTimer
        interval: 9000
        onTriggered: window.noticeText = ""
    }

    function requestRemoveItem(index, title) {
        if (index < 0)
            return
        // Retirer l'élément à l'antenne mérite une confirmation ; le reste se rattrape avec Annuler.
        if (index === Live.liveItem && Live.onAir) {
            confirmDialog.ask(qsTr("Retirer l'élément à l'antenne ?"),
                              qsTr("« %1 » est en ce moment à l'antenne. Il restera affiché jusqu'au prochain envoi, mais disparaîtra du déroulé. Cette suppression peut être annulée (Édition > Annuler).").arg(title),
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

    // --- Raccourcis de régie, personnalisables (Aide > Raccourcis) --------------------
    Shortcut { sequences: [Shortcuts.sequences.next, Shortcuts.sequences.nextAlt]; context: Qt.ApplicationShortcut; onActivated: Live.next() }
    Shortcut { sequences: [Shortcuts.sequences.previous, Shortcuts.sequences.previousAlt]; context: Qt.ApplicationShortcut; onActivated: Live.previous() }
    Shortcut { sequence: Shortcuts.sequences.black; context: Qt.ApplicationShortcut; onActivated: Live.toggleBlack() }
    Shortcut { sequence: Shortcuts.sequences.safety; context: Qt.ApplicationShortcut; onActivated: Live.toggleSafety() }
    Shortcut { sequence: Shortcuts.sequences.sendLive; context: Qt.ApplicationShortcut; onActivated: Live.sendSelectionLive() }
    Shortcut { sequence: Shortcuts.sequences.rehearsal; context: Qt.ApplicationShortcut; onActivated: Live.rehearsal = !Live.rehearsal }
    Shortcut { sequence: Shortcuts.sequences.clearText; context: Qt.ApplicationShortcut; onActivated: Live.setTextCleared(!Live.textCleared) }
    Shortcut { sequence: Shortcuts.sequences.clearAll; context: Qt.ApplicationShortcut; onActivated: Live.clearAll() }
    Shortcut {
        sequence: Shortcuts.sequences.playPause
        context: Qt.ApplicationShortcut
        onActivated: MediaEngine.state === "playing" ? MediaEngine.pause() : MediaEngine.play()
    }
    Shortcut { sequences: [StandardKey.Undo]; onActivated: Studio.undo() }
    Shortcut { sequences: [StandardKey.Redo]; onActivated: Studio.redo() }

    menuBar: MenuBar {
        Menu {
            title: qsTr("Fichier")
            MenuItem { text: qsTr("Nouveau service…"); onTriggered: newServiceDialog.ask("") }
            MenuItem { text: qsTr("Ouvrir un service"); onTriggered: { window.showLibrary = true; library.currentTab = 0 } }
            MenuItem {
                text: qsTr("Enregistrer")
                enabled: Live.serviceOpen
                onTriggered: { window.noticeLevel = "info"; window.noticeText = qsTr("Rien à enregistrer : chaque modification est déjà écrite sur ce poste."); noticeTimer.restart() }
            }
            MenuItem { text: qsTr("Enregistrer sous…"); enabled: Live.serviceOpen; onTriggered: saveAsDialog.ask(qsTr("%1 (copie)").arg(Live.serviceName)) }
            MenuSeparator { }
            MenuItem { text: qsTr("Importer une traduction biblique…"); onTriggered: { window.showLibrary = true; library.currentTab = 2 } }
            MenuItem { text: qsTr("Importer des paroles de chant…"); onTriggered: songDialog.edit("") }
            MenuItem { text: qsTr("Importer un média…"); onTriggered: { window.showLibrary = true; library.currentTab = 3 } }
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
            MenuItem { text: qsTr("Bibliothèque"); checkable: true; checked: window.showLibrary; onTriggered: window.showLibrary = !window.showLibrary }
            MenuItem { text: qsTr("Inspecteur"); checkable: true; checked: window.showInspector; onTriggered: window.showInspector = !window.showInspector }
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
            MenuItem { text: qsTr("Console audio — Phase 2"); enabled: false }
            MenuItem { text: qsTr("Caméras et commutation — Phase 2"); enabled: false }
            MenuItem { text: qsTr("Démarrer ou arrêter le direct — Phase 2"); enabled: false }
        }

        Menu {
            title: qsTr("Outils")
            MenuItem { text: qsTr("Télécommande…"); onTriggered: remoteDialog.open() }
            MenuItem { text: qsTr("Lyne Admin…"); onTriggered: cloudDialog.open() }
            MenuItem { text: qsTr("Journal technique"); onTriggered: window.showJournal = true }
            MenuItem { text: qsTr("Assistant IA — Phase 3"); enabled: false }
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
            onHelpRequested: shortcutsDialog.open()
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
                     + qsTr("Le direct et le déroulé sont conservés ; la sortie reprendra dès que l'écran sera rebranché.")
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
            message: qsTr("Média manquant à l'antenne : %1. La diapositive est affichée sans ce média.").arg(Live.programWarnings.join(", "))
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
            message: qsTr("Ce service était à l'antenne lors de la dernière fermeture : %1.").arg(Live.resumeLabel)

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

        // --- Zone de travail : panneaux redimensionnables et masquables -------------------------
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
                SplitView.preferredWidth: 320
                SplitView.minimumWidth: 250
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
            }

            RundownPanel {
                id: rundown
                SplitView.preferredWidth: 300
                SplitView.minimumWidth: 240
                onRemoveRequested: (index, title) => window.requestRemoveItem(index, title)
            }

            SplitView {
                orientation: Qt.Vertical
                SplitView.fillWidth: true
                SplitView.minimumWidth: 360

                handle: Rectangle {
                    implicitWidth: 8
                    implicitHeight: 8
                    color: SplitHandle.pressed ? Theme.selection : (SplitHandle.hovered ? Theme.border : "transparent")
                }

                SlidesPanel {
                    SplitView.fillHeight: true
                    SplitView.minimumHeight: 180
                }

                PreviewPanel {
                    SplitView.preferredHeight: 270
                    SplitView.minimumHeight: 170
                }
            }

            InspectorPanel {
                objectName: "inspectorPanel"
                visible: window.showInspector
                SplitView.preferredWidth: 310
                SplitView.minimumWidth: 260
            }
        }

        CommandBar { Layout.fillWidth: true }

        JournalPanel {
            visible: window.showJournal
            Layout.fillWidth: true
            Layout.preferredHeight: 170
        }

        // --- Barre d'état -------------------------------------------------------------------------
        Text {
            Layout.fillWidth: true
            elide: Text.ElideRight
            color: Journal.lastLevel === "erreur" ? Theme.error : Theme.textDim
            font.pixelSize: Theme.fontSmall
            text: qsTr("Écrans : %1%8  ·  %2  ·  %3  ·  Média : %4  ·  Télécommandes : %5  ·  %6  ·  %7")
                      .arg(ScreenManager.count)
                      .arg(AudienceOutput.statusText)
                      .arg(StageOutput.statusText)
                      .arg(MediaEngine.sourceName.length > 0 ? MediaEngine.sourceName : qsTr("aucun"))
                      .arg(ControlServer.sessionCount)
                      .arg(SystemMonitor.storageFreeText)
                      .arg(Journal.lastMessage)
                      .arg(DisplayAwake.active ? qsTr(" (veille empêchée)") : "")
        }
    }
}
