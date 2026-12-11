import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Les deux moniteurs de la régie. À gauche, ce qui est AU PROGRAMME : la
// diapositive envoyée par l'opérateur, étiquetée « EN DIRECT » seulement si la
// sortie de l'Assemblée l'affiche réellement (état d'antenne, Air) ; sortie
// fermée ou écran perdu, l'étiquette devient « AU PROGRAMME » et la raison est
// écrite en clair. À droite, SUIVANT : ce que montrera « Suivant ». En
// répétition, le moniteur de gauche montre la répétition et rappelle que les
// sorties publiques ne bougent pas.
Panel {
    id: root

    // Ce qui change ce que voit la salle sans changer de diapositive.
    readonly property var liveFlags: {
        const flags = []
        if (Live.rehearsal)
            return flags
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
    readonly property var headerPieces: {
        const pieces = [zoneMetrics.advanceWidth(Air.programBadge) + 16]
        for (const flag of liveFlags)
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
        default property alias screen: frame.data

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
        }

        FullText {
            objectName: "monitorCaption"
            width: parent.width
            height: monitors.captionHeight
            text: card.caption
            color: card.captionTone
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
            maximumLineCount: 2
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

            // --- AU PROGRAMME : en direct seulement si la salle le voit ------------------
            Monitor {
                objectName: "liveMonitor"
                zone: Air.programBadge
                tone: Theme.tone(Air.programTone)
                filled: Air.program === "live" || Air.program === "rehearsal"
                ink: Air.program === "rehearsal" ? Theme.onBright : "white"
                flags: root.liveFlags
                heading: Live.onAir || Live.rehearsal
                         ? Live.liveItemTitle + (Live.liveSlideLabel.length > 0 ? " — " + Live.liveSlideLabel : "")
                         : qsTr("Rien au programme")
                caption: Air.programCaption
                captionTone: Air.room === "lost" ? Theme.error
                           : (Air.program === "program" ? Theme.warn : Theme.textDim)

                SlideView {
                    anchors.fill: parent
                    anchors.margins: 2
                    slide: Live.currentSlide
                    // En répétition, les sécurités du programme ne masquent pas ce qu'on répète.
                    black: !Live.rehearsal && Live.black
                    safety: !Live.rehearsal && Live.safety
                    safetySlide: Live.safetySlide
                    textCleared: Live.textCleared
                    mediaCleared: !Live.rehearsal && Live.mediaCleared
                    liveSince: Live.rehearsal ? 0 : Live.programSince
                    showVideo: !Live.rehearsal
                    operatorView: true
                    animated: true      // le moniteur joue ce que joue le programme
                    guides: true
                }

                Text {
                    anchors.centerIn: parent
                    visible: !Live.onAir && !Live.rehearsal
                    text: qsTr("Rien au programme")
                    color: "#8892a0"
                    font.pixelSize: Theme.fontTitle
                }
            }

            // --- SUIVANT ------------------------------------------------------------
            Monitor {
                objectName: "nextMonitor"
                zone: qsTr("SUIVANT")
                tone: Theme.preview
                ink: Theme.onBright
                heading: Live.hasNext ? Live.nextLabel : qsTr("Fin du déroulé")
                caption: Live.hasNext ? qsTr("Passera au programme avec « Suivant » (%1).").arg(Shortcuts.labels.next)
                                      : (Live.serviceOpen ? qsTr("Plus rien après la diapositive au programme.") : qsTr("Aucun service ouvert."))

                SlideView {
                    anchors.fill: parent
                    anchors.margins: 2
                    slide: Live.nextSlide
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
