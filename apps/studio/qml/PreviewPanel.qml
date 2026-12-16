import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Les deux moniteurs de la régie.
//
// À gauche, le CADRE DE SORTIE : l'image que la sortie choisie (Assemblée,
// Retour scène, écran de test) vient réellement d'afficher, relue sur sa
// fenêtre — pas un second rendu fait à côté. Pour l'Assemblée, l'étiquette dit
// « EN DIRECT » seulement si la sortie affiche (état d'antenne, Air) ; sortie
// fermée ou écran perdu, il n'y a pas d'image réelle : le cadre montre alors un
// APERÇU CALCULÉ du programme, marqué comme tel, et l'étiquette dit « AU
// PROGRAMME » avec la raison. En répétition, il montre la répétition.
//
// À droite, SUIVANT : la préparation, ce que montrera « Suivant ».
Panel {
    id: root

    // --- Le cadre de sortie ---------------------------------------------------------------------------------
    readonly property var frameChoices: [
        { key: "audience", label: qsTr("Assemblée") },
        { key: "stage", label: qsTr("Retour scène") },
        { key: "test", label: qsTr("Écran de test") }
    ]
    readonly property string frameKey: RegieView.frameOutput
    readonly property var frameOutput: frameKey === "stage" ? StageOutput : (frameKey === "test" ? TestOutput : AudienceOutput)
    readonly property string frameState: frameOutput.state          // closed | opening | showing | lost
    // Espace Régie : SUIVANT devient PREVIEW (la même chose : ce que « Prendre » ou « Suivant » enverra).
    property bool regieMode: false
    readonly property var preview: Live.previewScene   // lu une fois pour le moniteur PREVIEW
    readonly property bool frameIsAudience: frameKey === "audience"
    // Image réelle seulement si la sortie affiche (confirmation du moteur) et qu'une image a été relue.
    readonly property bool realImage: frameState === "showing" && outputMirror.hasFrame
    // Sans image réelle, l'Assemblée montre ce qui est au programme, calculé ici — et le dit.
    readonly property bool computedImage: frameIsAudience && frameState !== "showing"
    readonly property string frameScreen: frameOutput.targetScreenName
    readonly property string frameCaption: {
        if (frameOutput.tap.error.length > 0 && frameState === "showing")
            return frameOutput.tap.error
        if (frameState === "showing") {
            if (!outputMirror.hasFrame)
                return qsTr("Image de « %1 » en cours de réception…").arg(frameScreen)
            const rate = frameOutput.tap.renderRate
            return qsTr("Sur « %1 » · %2").arg(frameScreen)
                   .arg(rate >= 1 ? qsTr("%1 i/s").arg(Math.round(rate)) : qsTr("image fixe"))
        }
        if (frameState === "opening")
            return qsTr("Ouverture sur « %1 » : image pas encore confirmée.").arg(frameScreen)
        if (frameState === "lost")
            return qsTr("Écran « %1 » déconnecté : aucune image.").arg(frameScreen)
        return frameIsAudience ? qsTr("Sortie fermée : la salle ne voit rien. Aperçu calculé du programme.")
                               : qsTr("%1 fermé : aucune image. Ouvrez-le dans « Écrans ».").arg(frameOutput.label)
    }

    // Ce qui change ce que voit la salle sans changer de diapositive (cadre sur l'Assemblée seulement).
    readonly property var frameFlags: frameIsAudience ? liveFlags : []
    readonly property var liveFlags: {
        const flags = []
        if (Live.rehearsal)
            return flags
        // Retouches faites depuis l'envoi : elles ne sont pas à l'antenne.
        if (Live.programPending)
            flags.push({ label: qsTr("RETOUCHES EN ATTENTE"), tone: Theme.selection })
        // Au programme, mais pas projeté : la raison, à côté de l'étiquette.
        if (Air.program === "program")
            flags.push({ label: Air.programNote.toUpperCase(), tone: Air.room === "lost" ? Theme.error : Theme.warn })
        if (Live.black)
            flags.push({ label: qsTr("NOIR"), tone: Theme.live })
        if (Live.safety)
            flags.push({ label: qsTr("SÉCURITÉ"), tone: Theme.warn })
        if (Live.textCleared)
            flags.push({ label: qsTr("TEXTE EFFACÉ"), tone: Theme.textDim })
        if (Live.mediaCleared)
            flags.push({ label: qsTr("MÉDIA EFFACÉ"), tone: Theme.textDim })
        // Les annonces recouvrent le programme : le titre dit ce qui est dessous, l'étiquette ce qui se voit.
        if (Live.announcementsOn)
            flags.push({ label: qsTr("ANNONCES"), tone: Theme.preview })
        return flags
    }

    // L'étiquette du programme et ses états (SORTIE FERMÉE, NOIR, SÉCURITÉ…) passent à la ligne quand le
    // moniteur est étroit : aucun n'est jamais coupé. Leur largeur est mesurée ici pour réserver d'avance le
    // nombre de lignes voulu, sans que la taille de l'image dépende d'elle-même.
    FontMetrics {
        id: zoneMetrics
        font.pixelSize: Theme.fontZone
        font.weight: Font.Bold
        font.letterSpacing: 0.8
    }
    FontMetrics {
        id: flagMetrics
        font.pixelSize: 9
        font.weight: Font.Bold
    }
    readonly property string frameZone: frameIsAudience ? Air.programBadge
                                      : (frameKey === "stage" ? qsTr("RETOUR SCÈNE") : qsTr("ÉCRAN DE TEST"))
    readonly property var headerPieces: {
        const pieces = [zoneMetrics.advanceWidth(frameZone) + 16]
        for (const flag of frameFlags)
            pieces.push(flagMetrics.advanceWidth(flag.label) + 12)
        return pieces
    }
    function headerRowsFor(available) {
        let rows = 1
        let used = 0
        for (const piece of headerPieces) {
            if (used > 0 && used + 6 + piece > available) {
                rows += 1
                used = piece
            } else {
                used += (used > 0 ? 6 : 0) + piece
            }
        }
        return rows
    }

    // Un moniteur : l'étiquette de la zone et ses états, le titre sur ses propres lignes (un titre long n'est
    // plus coincé à côté des étiquettes), l'image, puis l'état en clair.
    component Monitor: Column {
        id: card

        property string zone: ""
        property color tone: Theme.live
        property color ink: "white"
        property bool filled: true
        property string heading: ""
        property string caption: ""
        property color captionTone: Theme.textDim
        property var flags: []
        // Le signal de ce moniteur (U2), dit par l'état d'antenne : SIGNAL ACTIF 1080p30, IMAGE FIXE, AUCUN SIGNAL…
        property string signal: ""
        property color signalTone: Theme.textDim
        property string signalHint: ""
        default property alias screen: frame.data
        // Pied du moniteur : remplace la légende quand il est fourni (sélecteur de sortie et état de l'image).
        property alias footer: footerSlot.data

        // La carte occupe sa moitié de la zone ; l'image peut être plus étroite quand la hauteur manque. Les
        // textes gardent ainsi toute la largeur de la carte, même au-dessus d'une petite image.
        width: monitors.cardWidth
        spacing: 3

        Flow {
            width: parent.width
            height: monitors.headerHeight
            spacing: 6
            clip: true

            Rectangle {
                objectName: "monitorZone"
                width: zoneText.implicitWidth + 14
                height: monitors.rowHeight - 4
                radius: 4
                color: card.filled ? card.tone : "transparent"
                border.width: card.filled ? 0 : 1
                border.color: card.tone

                Text {
                    id: zoneText
                    anchors.centerIn: parent
                    text: card.zone
                    color: card.filled ? card.ink : (card.tone === Theme.textDim ? Theme.textDim : Theme.text)
                    font.pixelSize: Theme.fontZone
                    font.weight: Font.Bold
                    font.letterSpacing: 0.8
                }
            }

            Repeater {
                model: card.flags

                Item {
                    id: flagCell
                    required property var modelData
                    width: flagText.implicitWidth + 10
                    height: monitors.rowHeight - 4

                    Rectangle {
                        anchors.centerIn: parent
                        width: parent.width
                        height: parent.height - 4
                        radius: 3
                        color: "transparent"
                        border.width: 1
                        border.color: flagCell.modelData.tone

                        Text {
                            id: flagText
                            anchors.centerIn: parent
                            text: flagCell.modelData.label
                            color: flagCell.modelData.tone === Theme.textDim ? Theme.text : flagCell.modelData.tone
                            font.pixelSize: 9
                            font.weight: Font.Bold
                        }
                    }
                }
            }
        }

        FullText {
            objectName: "monitorHeading"
            width: parent.width
            height: monitors.titleHeight
            verticalAlignment: Text.AlignBottom
            text: card.heading
            color: Theme.text
            font.pixelSize: Theme.fontBase
            font.weight: Font.DemiBold
            // Deux lignes avant d'être coupé quand la hauteur le permet : « élément — diapositive » se lit alors
            // en entier dans presque tous les cas. Coupé, le titre entier vient au survol.
            wrapMode: monitors.titleLines > 1 ? Text.Wrap : Text.NoWrap
            maximumLineCount: monitors.titleLines
        }

        Rectangle {
            id: frame
            width: monitors.cellWidth
            height: monitors.cellHeight
            color: "black"
            border.width: 2
            border.color: card.tone

            // En bas à droite de l'image, au-dessus d'elle : l'étiquette de la source reste seule en haut à gauche.
            Rectangle {
                objectName: card.objectName + "Signal"   // liveMonitorSignal, nextMonitorSignal
                property string text: card.signal
                visible: card.signal.length > 0
                z: 10
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 6
                width: signalText.implicitWidth + 12
                height: 17
                radius: 3
                color: "#e6121418"
                border.width: 1
                border.color: card.signalTone

                Text {
                    id: signalText
                    anchors.centerIn: parent
                    text: card.signal
                    color: card.signalTone === Theme.textDim ? Theme.text : card.signalTone
                    font.pixelSize: 9
                    font.weight: Font.Bold
                    font.letterSpacing: 0.4
                }
                HoverHandler { id: signalHover }
                ToolTip.visible: signalHover.hovered && card.signalHint.length > 0
                ToolTip.delay: 300
                ToolTip.text: card.signalHint
            }
        }

        FullText {
            objectName: "monitorCaption"
            visible: footerSlot.children.length === 0
            width: parent.width
            height: monitors.captionHeight
            text: card.caption
            color: card.captionTone
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
            maximumLineCount: 2
        }

        Item {
            id: footerSlot
            visible: children.length > 0
            width: parent.width
            height: monitors.captionHeight
        }
    }

    Item {
        id: monitors
        objectName: "previewMonitors"
        anchors.fill: parent

        readonly property int rowHeight: 24
        readonly property int captionHeight: 30
        // Chaque moniteur a la moitié de la zone pour ses textes.
        readonly property real cardWidth: Math.max(120, (width - Theme.gap) / 2)
        // L'étiquette et ses états : autant de lignes qu'il en faut dans cette largeur (une, presque toujours).
        readonly property int headerRows: Math.min(3, root.headerRowsFor(cardWidth))
        readonly property int headerHeight: headerRows * rowHeight
        // Largeur de l'image selon la place laissée au titre : la largeur de la carte, ou ce que la hauteur permet.
        function cellFor(titleSpace) {
            return Math.max(120, Math.min(cardWidth, (height - headerHeight - titleSpace - captionHeight - 10) * 16 / 9))
        }
        // Le titre prend deux lignes seulement si cela ne rétrécit pas l'image : l'image d'abord.
        readonly property int titleLines: cellFor(36) >= cardWidth - 0.5 ? 2 : 1
        readonly property int titleHeight: titleLines > 1 ? 36 : 20
        readonly property real cellWidth: cellFor(titleHeight)
        readonly property real cellHeight: cellWidth * 9 / 16

        Row {
            spacing: Theme.gap

            // --- CADRE DE SORTIE : l'image réelle de la sortie choisie ----------------------------------
            Monitor {
                objectName: "liveMonitor"
                zone: root.frameZone
                tone: root.frameIsAudience ? Theme.tone(Air.programTone)
                                           : (root.frameState === "showing" ? Theme.ok : (root.frameState === "closed" ? Theme.textDim : Theme.warn))
                filled: root.frameIsAudience ? (Air.program === "live" || Air.program === "rehearsal") : root.frameState === "showing"
                ink: root.frameIsAudience && Air.program === "rehearsal" ? Theme.onBright : (root.frameIsAudience ? "white" : Theme.onBright)
                flags: root.frameFlags
                // Ce qui est à l'antenne, en une lecture (base + superpositions), comme la barre d'état.
                heading: root.frameIsAudience ? Air.programSummary : root.frameOutput.statusText
                signal: root.frameIsAudience ? Air.programSignal : ""
                signalTone: Theme.tone(Air.programSignalTone)
                signalHint: Air.programSignalHint

                // L'image que la sortie vient d'afficher, relue sur sa fenêtre.
                OutputMirror {
                    id: outputMirror
                    objectName: "outputMirror"
                    anchors.fill: parent
                    anchors.margins: 2
                    tap: root.frameOutput.tap
                    visible: root.frameState === "showing"
                }

                // Pas d'image réelle : ce qui est au programme, calculé à la régie — et marqué comme tel.
                SlideView {
                    objectName: "computedProgram"
                    anchors.fill: parent
                    anchors.margins: 2
                    visible: root.computedImage
                    slide: Live.currentSlide
                    pinnedBackground: Live.rehearsal ? ({}) : Live.pinnedBackground
                    ticker: Live.rehearsal ? ({}) : Live.ticker
                    band: Live.rehearsal ? ({}) : Live.bandSlide
                    pip: Live.rehearsal ? ({}) : Live.pip
                    baseSource: Live.rehearsal ? ({}) : Live.cameraBase
                    // En répétition, les sécurités du programme ne masquent pas ce qu'on répète.
                    black: !Live.rehearsal && Live.black
                    safety: !Live.rehearsal && Live.safety
                    safetySlide: Live.safetySlide
                    textCleared: Live.textCleared
                    mediaCleared: !Live.rehearsal && (Live.mediaCleared || Live.mediaEnded)
                    announcementSlide: Live.rehearsal ? ({}) : Live.announcementSlide
                    sequencePlayer: Live.rehearsal ? null : ProgramSequence
                    liveSince: Live.rehearsal ? 0 : Live.programSince
                    showVideo: !Live.rehearsal
                    operatorView: true
                    animated: true
                    guides: true
                }

                Text {
                    anchors.centerIn: parent
                    width: parent.width - 24
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    visible: (root.computedImage && !Live.onAir && !Live.rehearsal)
                             || (!root.frameIsAudience && root.frameState !== "showing")
                             || (root.frameState === "showing" && !outputMirror.hasFrame)
                    text: root.frameState === "showing" ? qsTr("Réception de l'image…")
                        : (root.computedImage ? qsTr("Rien au programme")
                        : (root.frameState === "lost" ? qsTr("Écran déconnecté") : (root.frameState === "opening" ? qsTr("Ouverture…") : qsTr("Sortie fermée"))))
                    color: "#8892a0"
                    font.pixelSize: Theme.fontTitle
                }

                // Ce que montre le cadre, en un coup d'œil : l'image réelle, ou un aperçu calculé non projeté.
                Rectangle {
                    objectName: "frameSourceTag"
                    visible: root.realImage || (root.computedImage && (Live.onAir || Live.rehearsal))
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.margins: 6
                    width: sourceTag.implicitWidth + 12
                    height: 17
                    radius: 3
                    color: "#e6121418"
                    border.width: 1
                    border.color: root.realImage ? (root.frameIsAudience && Air.live ? Theme.live : Theme.ok) : Theme.warn

                    Text {
                        id: sourceTag
                        anchors.centerIn: parent
                        text: root.realImage ? qsTr("IMAGE DE LA SORTIE") : qsTr("APERÇU CALCULÉ · NON PROJETÉ")
                        color: root.realImage ? Theme.text : Theme.warn
                        font.pixelSize: 9
                        font.weight: Font.Bold
                        font.letterSpacing: 0.4
                    }
                }

                footer: RowLayout {
                    anchors.fill: parent
                    spacing: 6

                    LComboBox {
                        objectName: "frameOutputBox"
                        Layout.preferredWidth: 132
                        Layout.alignment: Qt.AlignTop
                        implicitHeight: 26
                        font.pixelSize: Theme.fontSmall
                        textRole: "label"
                        valueRole: "key"
                        model: root.frameChoices
                        readonly property string wanted: RegieView.frameOutput
                        onWantedChanged: currentIndex = Math.max(0, indexOfValue(wanted))
                        Component.onCompleted: currentIndex = Math.max(0, indexOfValue(wanted))
                        onActivated: RegieView.frameOutput = currentValue
                    }

                    FullText {
                        objectName: "frameCaption"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        text: root.frameCaption
                        color: root.frameState === "lost" ? Theme.error
                             : ((root.frameIsAudience && Air.program === "program") || root.frameState === "opening" ? Theme.warn
                             : (root.frameOutput.tap.error.length > 0 ? Theme.error : Theme.textDim))
                        font.pixelSize: Theme.fontSmall
                        wrapMode: Text.WordWrap
                        maximumLineCount: 2
                    }
                }
            }

            // --- SUIVANT ------------------------------------------------------------
            Monitor {
                objectName: "nextMonitor"
                zone: root.regieMode ? qsTr("PREVIEW") : qsTr("SUIVANT")
                tone: Theme.preview
                ink: Theme.onBright
                // Régie : la scène préparée en une lecture ; ailleurs, la diapositive qui vient.
                heading: root.regieMode ? Air.previewSummary : (Live.hasNext ? Live.nextLabel : qsTr("Fin du déroulé"))
                signal: Air.previewSignal
                signalTone: Theme.tone(Air.previewSignalTone)
                signalHint: Air.previewSignalHint
                caption: Live.hasNext ? (root.regieMode ? qsTr("Passera à l'antenne avec « Prendre » ou « Suivant » (%1).").arg(Shortcuts.labels.next)
                                                         : qsTr("Passera au programme avec « Suivant » (%1).").arg(Shortcuts.labels.next))
                                      : (Live.serviceOpen ? qsTr("Plus rien après la diapositive au programme.") : qsTr("Aucun service ouvert."))

                // PREVIEW composé : la base préparée et ce qui passera par-dessus (bandeau, bande défilante).
                SlideView {
                    objectName: "previewComposed"
                    anchors.fill: parent
                    anchors.margins: 2
                    slide: Live.nextSlide
                    pinnedBackground: Live.pinnedBackground
                    band: root.preview.bandSlide || ({})
                    pip: root.preview.pip || ({})
                    baseSource: root.preview.baseSource || ({})
                    ticker: root.preview.tickerShown === true ? Object.assign({}, Live.ticker, { shown: true }) : ({})
                    textCleared: root.preview.textCleared === true
                    mediaCleared: root.preview.mediaCleared === true
                    operatorView: true
                    guides: true
                }

                Text {
                    anchors.centerIn: parent
                    visible: !Live.hasNext
                    text: qsTr("Fin du déroulé")
                    color: "#8892a0"
                    font.pixelSize: Theme.fontTitle
                }
            }
        }
    }
}
