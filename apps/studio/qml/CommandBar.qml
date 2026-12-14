import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Barre de commande du direct, rangée par gestes : enchaîner, piloter le média
// à l'antenne, effacer, matériel. Les secours (Effacer tout, Sécurité, Noir)
// forment un groupe fixe à droite, visible en permanence ; les autres groupes
// passent à la ligne ensemble quand la fenêtre est étroite, jamais un bouton
// tout seul. Une commande grisée dit pourquoi au survol et au clic.
Rectangle {
    id: root

    color: Theme.panel
    radius: Theme.radius
    border.width: 1
    border.color: Theme.border
    implicitHeight: row.implicitHeight + 16

    // Une séquence de montage au programme : les commandes de lecture agissent sur elle.
    readonly property bool sequenceOnAir: ProgramSequence.loaded

    function formatTime(ms) {
        const total = Math.max(0, Math.floor(ms / 1000))
        return Math.floor(total / 60) + ":" + (total % 60 < 10 ? "0" : "") + (total % 60)
    }

    // Un geste de régie : un petit titre, puis ses commandes.
    component Group: Column {
        property string label: ""
        property color tone: Theme.textDim
        default property alias commands: commandRow.data

        spacing: 3

        Text {
            text: parent.label
            color: parent.tone
            font.pixelSize: 9
            font.weight: Font.Bold
            font.letterSpacing: 1
            font.capitalization: Font.AllUppercase
        }

        Row {
            id: commandRow
            spacing: 6
        }
    }

    RowLayout {
        id: row
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        spacing: 14

        Flow {
            Layout.fillWidth: true
            spacing: 14

            // --- Enchaîner ------------------------------------------------------------
            Group {
                label: qsTr("Enchaînement")

                LButton {
                    objectName: "previousButton"
                    text: qsTr("◀ Précédent")
                    hint: qsTr("Diapositive précédente (%1)").arg(Shortcuts.labels.previous)
                    enabled: Live.hasPrevious
                    disabledReason: Live.serviceOpen ? qsTr("La première diapositive est déjà affichée") : qsTr("Aucun service ouvert")
                    onClicked: Live.previous()
                }

                LButton {
                    objectName: "nextButton"
                    text: qsTr("Suivant ▶")
                    hint: qsTr("Diapositive suivante (%1)").arg(Shortcuts.labels.next)
                    primary: enabled
                    accent: Theme.preview
                    enabled: Live.hasNext
                    disabledReason: Live.serviceOpen ? qsTr("Fin du déroulé : il n'y a plus de diapositive après celle-ci")
                                                     : qsTr("Aucun service ouvert")
                    onClicked: Live.next()
                }

                LButton {
                    objectName: "sendLiveButton"
                    text: Live.rehearsal ? qsTr("Répéter la sélection") : qsTr("Envoyer en direct")
                    hint: qsTr("Envoie la diapositive sélectionnée au programme : elle est en direct si la sortie de l'Assemblée est ouverte (%1)").arg(Shortcuts.labels.sendLive)
                    primary: enabled && !Live.rehearsal
                    accent: Theme.live
                    enabled: Live.selectedItem >= 0 && Live.selectedItemKind !== "section" && Live.slides.count > 0
                    disabledReason: !Live.serviceOpen ? qsTr("Aucun service ouvert")
                                  : (Live.selectedItem < 0 ? qsTr("Sélectionnez d'abord un élément du déroulé")
                                  : (Live.selectedItemKind === "section" ? qsTr("Une section n'a pas de diapositive : sélectionnez un élément")
                                                                         : qsTr("Cet élément n'a pas encore de diapositive")))
                    onClicked: Live.sendSelectionLive()
                }

                LButton {
                    objectName: "rehearsalButton"
                    text: qsTr("Répétition")
                    hint: qsTr("Enchaîner les diapositives sans rien envoyer aux sorties publiques (%1)").arg(Shortcuts.labels.rehearsal)
                    active: Live.rehearsal
                    accent: Theme.preview
                    enabled: Live.serviceOpen
                    disabledReason: qsTr("Aucun service ouvert")
                    onClicked: Live.rehearsal = !Live.rehearsal
                }

            }

            // --- Média à l'antenne -----------------------------------------------------
            Group {
                label: root.sequenceOnAir ? qsTr("Séquence au programme") : qsTr("Média au programme")

                LButton {
                    objectName: "playButton"
                    text: root.sequenceOnAir ? (ProgramSequence.playing ? qsTr("Pause") : (ProgramSequence.position > 0 && !ProgramSequence.ended ? qsTr("Reprendre") : qsTr("Lecture")))
                        : (MediaEngine.state === "playing" ? qsTr("Pause")
                        : (MediaEngine.state === "paused" ? qsTr("Reprendre") : qsTr("Lecture")))
                    hint: root.sequenceOnAir ? qsTr("Lecture, pause ou reprise de la séquence au programme : toutes ses pistes ensemble (%1)").arg(Shortcuts.labels.playPause)
                        : (MediaEngine.ended ? qsTr("Relire le clip depuis son début (%1)").arg(Shortcuts.labels.playPause)
                                            : qsTr("Lecture, pause ou reprise du média au programme (%1)").arg(Shortcuts.labels.playPause))
                    active: root.sequenceOnAir ? ProgramSequence.playing : MediaEngine.state === "playing"
                    accent: Theme.ok
                    enabled: root.sequenceOnAir || MediaEngine.loaded
                    disabledReason: qsTr("Aucun média au programme : envoyez d'abord un élément vidéo, audio ou une séquence")
                    onClicked: root.sequenceOnAir ? ProgramSequence.togglePlay()
                                                  : (MediaEngine.state === "playing" ? MediaEngine.pause() : MediaEngine.play())
                }

                LButton {
                    objectName: "stopButton"
                    text: qsTr("Arrêt")
                    hint: root.sequenceOnAir ? qsTr("Arrête la séquence et revient à son début") : qsTr("Arrête le média et revient à son début")
                    enabled: root.sequenceOnAir ? (ProgramSequence.playing || ProgramSequence.position > 0)
                                                : (MediaEngine.loaded && MediaEngine.state !== "stopped")
                    disabledReason: root.sequenceOnAir || MediaEngine.loaded ? qsTr("Déjà arrêté, au début") : qsTr("Aucun média au programme")
                    onClicked: root.sequenceOnAir ? ProgramSequence.stop() : MediaEngine.stop()
                }

                LButton {
                    objectName: "loopButton"
                    // Comme la timeline : seulement quand un média est au programme, pour ne pas allonger la barre.
                    visible: root.sequenceOnAir || MediaEngine.loaded
                    text: qsTr("Boucle")
                    active: root.sequenceOnAir ? ProgramSequence.looping : MediaEngine.looping
                    accent: Theme.ok
                    hint: (root.sequenceOnAir ? ProgramSequence.looping : MediaEngine.looping)
                          ? qsTr("Repart au début à la fin ; un clic arrête la boucle pour ce passage")
                          : qsTr("Faire tourner en boucle pour ce passage (le réglage de l'élément reste dans son éditeur)")
                    enabled: root.sequenceOnAir || MediaEngine.loaded
                    disabledReason: qsTr("Aucun média au programme")
                    onClicked: root.sequenceOnAir ? (ProgramSequence.looping = !ProgramSequence.looping) : (MediaEngine.looping = !MediaEngine.looping)
                }

                // Timeline : se déplacer dans le média au programme.
                Slider {
                    id: timeline
                    objectName: "mediaTimeline"
                    visible: root.sequenceOnAir || MediaEngine.loaded
                    width: 150
                    height: 32
                    from: 0
                    to: Math.max(1, root.sequenceOnAir ? ProgramSequence.duration : MediaEngine.duration)
                    enabled: root.sequenceOnAir || MediaEngine.seekable
                    Binding on value {
                        when: !timeline.pressed
                        value: root.sequenceOnAir ? ProgramSequence.position : MediaEngine.position
                    }
                    onMoved: root.sequenceOnAir ? ProgramSequence.seek(value) : MediaEngine.seek(value)
                    ToolTip.visible: hovered
                    ToolTip.delay: 400
                    ToolTip.text: MediaEngine.seekable ? qsTr("Se déplacer dans le média au programme")
                                                       : qsTr("Ce média ne permet pas de se déplacer dans sa lecture")
                }

                Text {
                    objectName: "mediaTime"
                    visible: root.sequenceOnAir || MediaEngine.loaded
                    height: 32
                    verticalAlignment: Text.AlignVCenter
                    text: root.sequenceOnAir
                          ? root.formatTime(ProgramSequence.position) + " / " + root.formatTime(ProgramSequence.duration)
                            + (ProgramSequence.looping ? "" : (ProgramSequence.endAction === "next" ? qsTr(" · fin : suivant")
                                                                 : (ProgramSequence.endAction === "black" ? qsTr(" · fin : noir") : qsTr(" · fin : image gardée"))))
                            + (ProgramSequence.ended ? qsTr(" · terminée") : "")
                          : root.formatTime(MediaEngine.position) + " / " + root.formatTime(MediaEngine.duration)
                          + (MediaEngine.looping ? "" : (Live.mediaEndAction === "next" ? qsTr(" · fin : suivant")
                                                       : (Live.mediaEndAction === "black" ? qsTr(" · fin : noir") : qsTr(" · fin : image gardée"))))
                          + (MediaEngine.ended ? qsTr(" · terminé") : "")
                    color: (root.sequenceOnAir ? ProgramSequence.ended : MediaEngine.ended) ? Theme.warn : Theme.textDim
                    font.pixelSize: Theme.fontSmall
                    font.family: Theme.mono
                }

                Slider {
                    visible: MediaEngine.loaded && !root.sequenceOnAir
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

                FullText {
                    visible: MediaEngine.error.length > 0
                    width: Math.min(implicitWidth, 280)
                    height: 32
                    verticalAlignment: Text.AlignVCenter
                    text: MediaEngine.error
                    color: Theme.error
                    font.pixelSize: Theme.fontSmall
                    elide: Text.ElideRight
                }
            }

            // --- Effacer un calque, sans quitter la diapositive -----------------------------
            Group {
                label: qsTr("Effacer")

                LButton {
                    objectName: "clearTextButton"
                    text: qsTr("Texte")
                    hint: qsTr("Masque le texte au programme ; le fond et le média restent (%1)").arg(Shortcuts.labels.clearText)
                    active: Live.textCleared
                    enabled: Live.onAir
                    disabledReason: qsTr("Rien au programme")
                    onClicked: Live.setTextCleared(!Live.textCleared)
                }

                LButton {
                    objectName: "clearMediaButton"
                    text: qsTr("Média")
                    hint: qsTr("Masque l'image ou la vidéo au programme ; le texte reste (%1)").arg(Shortcuts.labels.clearMedia)
                    active: Live.mediaCleared
                    enabled: Live.onAir
                    disabledReason: qsTr("Rien au programme")
                    onClicked: Live.setMediaCleared(!Live.mediaCleared)
                }

                // Bandeau à l'antenne (verset, texte par-dessus la base) : visible seulement pendant qu'il passe.
                LButton {
                    objectName: "bandButton"
                    visible: (Live.bandSlide.id || "").length > 0
                    text: qsTr("Bandeau ✕")
                    active: true
                    accent: Theme.live
                    hint: qsTr("Bandeau à l'antenne : %1. Cliquer pour le retirer ; la base reste").arg(Live.bandLabel)
                    onClicked: Live.hideBand()
                }

                // Bande défilante à l'antenne : visible seulement pendant qu'elle passe ; un clic la retire (ses messages restent).
                LButton {
                    objectName: "tickerButton"
                    visible: Live.ticker.shown === true
                    text: qsTr("Défilant ✕")
                    active: true
                    accent: Theme.live
                    hint: qsTr("Bande défilante à l'antenne. Cliquer pour la retirer ; ses réglages sont dans l'onglet Annonces de la bibliothèque")
                    onClicked: Live.setTickerShown(false)
                }

                // Fond épinglé (composition en direct) : il reste sous les diapositives ; un clic le détache.
                LButton {
                    objectName: "unpinBackgroundButton"
                    visible: Live.pinnedBackgroundName.length > 0
                    text: qsTr("Fond épinglé ✕")
                    active: true
                    accent: Theme.ok
                    hint: qsTr("« %1 » reste en fond quand les diapositives changent. Cliquer pour le détacher : chaque diapositive retrouve son propre fond").arg(Live.pinnedBackgroundName)
                    onClicked: Live.unpinBackground()
                }

                LButton {
                    objectName: "clearAnnouncementsButton"
                    text: qsTr("Annonces")
                    hint: qsTr("Retire le calque des annonces : le programme revient tel qu'il était (%1)").arg(Shortcuts.labels.clearAnnouncements)
                    enabled: Live.announcementsOn
                    disabledReason: qsTr("Aucune annonce à l'antenne : lancez-les avec « Annonces › Lancer »")
                    onClicked: Live.clearAnnouncements()
                }
            }

            // --- Annonces : en boucle par-dessus le programme, sans le changer ---------------
            Group {
                label: qsTr("Annonces")
                tone: Live.announcementsOn ? Theme.preview : Theme.textDim

                LButton {
                    objectName: "announcementsButton"
                    text: Live.announcementsOn ? qsTr("Suivante ▶") : qsTr("Lancer ▶")
                    hint: Live.announcementsOn
                          ? qsTr("Annonces à l'antenne : %1. Passe à la suivante (%2) ; « Effacer › Annonces » rend le programme.").arg(Live.announcementLabel).arg(Shortcuts.labels.announcements)
                          : qsTr("Fait passer les %n annonce(s) du déroulé en boucle par-dessus le programme, sans le changer (%1)", "", Live.announcementCount).arg(Shortcuts.labels.announcements)
                    active: Live.announcementsOn
                    accent: Theme.preview
                    enabled: Live.announcementCount > 0
                    disabledReason: qsTr("Aucune annonce visible dans le déroulé : ajoutez-en depuis la bibliothèque (onglet Annonces)")
                    onClicked: Live.startAnnouncements()
                }
            }

            // --- Titres animés : en marche, coupés par l'opérateur, ou suspendus par le garde-fou ----
            Group {
                label: qsTr("Titres animés")
                tone: Motion.degraded ? Theme.warn : Theme.textDim

                LButton {
                    objectName: "motionButton"
                    text: Motion.degraded ? qsTr("Secours statique") : (Motion.enabled ? qsTr("Animations") : qsTr("Immobiles"))
                    hint: Motion.statusText + " " + (Motion.degraded ? qsTr("Cliquez pour réessayer les animations.")
                                                     : (Motion.enabled ? qsTr("Cliquez pour afficher les titres immobiles, sans animation.")
                                                                       : qsTr("Cliquez pour réactiver les animations.")))
                    active: Motion.enabled
                    accent: Motion.degraded ? Theme.warn : Theme.ok
                    onClicked: Motion.degraded ? Motion.restore() : Motion.enabled = !Motion.enabled
                }
            }

            // --- Matériel : seulement ce qui existe, le reste dit ce qui manque ---------------
            Group {
                label: qsTr("Matériel (non piloté)")

                // Un seul bouton pour tout le matériel non piloté : il dit ce qui manque, sans prendre la place du direct.
                LButton {
                    objectName: "hardwareButton"
                    text: qsTr("Audio · caméra")
                    enabled: false
                    disabledReason: qsTr("Non pris en charge : aucune console audio, aucun encodeur ni aucun commutateur vidéo n'est piloté par Lyne Studio (pas de « muet programme », pas de « caméra de secours »). Le volume du média se règle dans « Média au programme ».")
                }
            }
        }

        // --- Secours, toujours visibles -------------------------------------------------------
        Group {
            Layout.alignment: Qt.AlignTop
            label: qsTr("Secours")

            LButton {
                objectName: "clearAllButton"
                text: qsTr("Effacer tout")
                hint: qsTr("Vide la sortie ; le déroulé et la position sont conservés (%1)").arg(Shortcuts.labels.clearAll)
                onClicked: Live.clearAll()
            }

            LButton {
                objectName: "safetyButton"
                text: qsTr("Sécurité  %1").arg(Shortcuts.labels.safety)
                hint: qsTr("Recouvre le programme par la diapositive de sécurité ; un second appui la retire")
                active: Live.safety
                accent: Theme.warn
                onClicked: Live.toggleSafety()
            }

            LButton {
                objectName: "blackButton"
                text: qsTr("Noir  %1").arg(Shortcuts.labels.black)
                hint: qsTr("Écran noir sur les sorties ; un second appui rend l'image")
                active: Live.black
                accent: Theme.live
                onClicked: Live.toggleBlack()
            }
        }
    }
}
