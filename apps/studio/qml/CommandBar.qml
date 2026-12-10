import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Barre de commande directe. Les boutons de secours (Effacer tout, Sécurité,
// Noir) forment un groupe fixe à droite, visible en permanence ; les autres
// commandes passent à la ligne quand la fenêtre est étroite.
Rectangle {
    id: root

    color: Theme.panel
    radius: Theme.radius
    border.width: 1
    border.color: Theme.border
    implicitHeight: row.implicitHeight + 20

    function formatTime(ms) {
        const total = Math.max(0, Math.floor(ms / 1000))
        return Math.floor(total / 60) + ":" + (total % 60 < 10 ? "0" : "") + (total % 60)
    }

    component Separator: Item {
        width: 9
        height: 32
        Rectangle { anchors.centerIn: parent; width: 1; height: 26; color: Theme.border }
    }

    RowLayout {
        id: row
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        spacing: 12

        Flow {
            Layout.fillWidth: true
            spacing: 8

            // --- Navigation -----------------------------------------------------------
            LButton {
                objectName: "previousButton"
                text: qsTr("◀ Précédent")
                hint: qsTr("Diapositive précédente (%1)").arg(Shortcuts.sequences.previous)
                enabled: Live.hasPrevious
                disabledReason: Live.serviceOpen ? qsTr("Première diapositive déjà affichée") : qsTr("Aucun service ouvert")
                onClicked: Live.previous()
            }

            LButton {
                objectName: "nextButton"
                text: qsTr("Suivant ▶")
                hint: qsTr("Diapositive suivante (%1)").arg(Shortcuts.sequences.next)
                primary: enabled
                accent: Theme.preview
                enabled: Live.hasNext
                disabledReason: Live.serviceOpen ? qsTr("Fin du déroulé") : qsTr("Aucun service ouvert")
                onClicked: Live.next()
            }

            LButton {
                objectName: "sendLiveButton"
                text: Live.rehearsal ? qsTr("Répéter la sélection") : qsTr("Envoyer en direct")
                hint: qsTr("Envoie la diapositive sélectionnée (%1)").arg(Shortcuts.sequences.sendLive)
                primary: enabled && !Live.rehearsal
                accent: Theme.live
                enabled: Live.selectedItem >= 0 && Live.selectedItemKind !== "section" && Live.slides.count > 0
                disabledReason: qsTr("Sélectionnez un élément du déroulé qui a des diapositives")
                onClicked: Live.sendSelectionLive()
            }

            LButton {
                text: qsTr("Répétition")
                hint: qsTr("Enchaîner les diapositives sans rien envoyer aux sorties publiques (%1)").arg(Shortcuts.sequences.rehearsal)
                active: Live.rehearsal
                accent: Theme.preview
                enabled: Live.serviceOpen
                disabledReason: qsTr("Aucun service ouvert")
                onClicked: Live.rehearsal = !Live.rehearsal
            }

            Separator { }

            // --- Média du direct ----------------------------------------------------------
            LButton {
                text: MediaEngine.state === "playing" ? qsTr("Pause") : qsTr("Lecture")
                hint: qsTr("Lecture ou pause du média à l'antenne (%1)").arg(Shortcuts.sequences.playPause)
                active: MediaEngine.state === "playing"
                accent: Theme.live
                enabled: MediaEngine.loaded
                disabledReason: qsTr("Aucun média à l'antenne")
                onClicked: MediaEngine.state === "playing" ? MediaEngine.pause() : MediaEngine.play()
            }

            LButton {
                text: qsTr("Arrêt")
                enabled: MediaEngine.loaded && MediaEngine.state !== "stopped"
                disabledReason: qsTr("Aucun média en lecture")
                onClicked: MediaEngine.stop()
            }

            Text {
                visible: MediaEngine.loaded
                height: 32
                verticalAlignment: Text.AlignVCenter
                text: root.formatTime(MediaEngine.position) + " / " + root.formatTime(MediaEngine.duration)
                color: Theme.textDim
                font.pixelSize: Theme.fontSmall
                font.family: "Menlo"
            }

            Slider {
                visible: MediaEngine.loaded
                width: 80
                height: 32
                from: 0
                to: 1
                value: MediaEngine.volume
                onMoved: MediaEngine.volume = value
                ToolTip.visible: hovered
                ToolTip.delay: 400
                ToolTip.text: qsTr("Volume du média (distinct du mixage de la console)")
            }

            Text {
                visible: MediaEngine.error.length > 0
                width: Math.min(implicitWidth, 280)
                height: 32
                verticalAlignment: Text.AlignVCenter
                text: MediaEngine.error
                color: Theme.error
                font.pixelSize: Theme.fontSmall
                elide: Text.ElideRight
            }

            Separator { }

            // --- Effacements ----------------------------------------------------------------
            LButton {
                text: qsTr("Effacer texte")
                active: Live.textCleared
                enabled: Live.onAir
                disabledReason: qsTr("Rien à l'antenne")
                onClicked: Live.setTextCleared(!Live.textCleared)
            }

            LButton {
                text: qsTr("Effacer média")
                active: Live.mediaCleared
                enabled: Live.onAir
                disabledReason: qsTr("Rien à l'antenne")
                onClicked: Live.setMediaCleared(!Live.mediaCleared)
            }

            // Commandes matérielles annoncées par le cahier des charges, pas
            // encore réalisées : visibles, désactivées, et elles disent pourquoi.
            LButton {
                text: qsTr("Muet programme")
                enabled: false
                disabledReason: qsTr("Demande une console audio ou un encodeur piloté : prévu en Phase 2")
            }

            LButton {
                text: qsTr("Caméra secours")
                enabled: false
                disabledReason: qsTr("Demande un commutateur vidéo piloté : prévu en Phase 2")
            }
        }

        // --- Secours, toujours visibles -------------------------------------------------------
        Row {
            Layout.alignment: Qt.AlignVCenter
            spacing: 8

            LButton {
                objectName: "clearAllButton"
                text: qsTr("Effacer tout")
                hint: qsTr("Vide la sortie ; le déroulé et la position sont conservés")
                onClicked: Live.clearAll()
            }

            LButton {
                objectName: "safetyButton"
                text: qsTr("Sécurité  %1").arg(Shortcuts.sequences.safety)
                active: Live.safety
                accent: Theme.warn
                onClicked: Live.toggleSafety()
            }

            LButton {
                objectName: "blackButton"
                text: qsTr("Noir  %1").arg(Shortcuts.sequences.black)
                active: Live.black
                accent: Theme.live
                onClicked: Live.toggleBlack()
            }
        }
    }
}
