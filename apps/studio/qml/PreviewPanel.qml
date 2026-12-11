import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Les deux moniteurs de la régie, chacun dans sa zone : EN DIRECT — ce que
// montre l'antenne, avec l'état de la projection en salle — et SUIVANT — ce
// que montrera « Suivant ». En répétition, le moniteur de gauche montre la
// répétition et rappelle que les sorties publiques ne bougent pas.
Panel {
    id: root

    // Indicateurs du direct qui changent ce que voit la salle sans changer de diapositive.
    readonly property var liveFlags: {
        const flags = []
        if (Live.rehearsal)
            return flags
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

    // Un moniteur : nom de la zone, ce qui s'y trouve, l'image, puis son état en clair.
    component Monitor: Column {
        id: card

        property string zone: ""
        property color tone: Theme.live
        property color ink: "white"
        property string heading: ""
        property string caption: ""
        property color captionTone: Theme.textDim
        property var flags: []
        default property alias screen: frame.data

        width: monitors.cellWidth
        spacing: 4

        RowLayout {
            width: parent.width
            height: monitors.headerHeight
            spacing: 6

            Rectangle {
                Layout.preferredWidth: zoneText.implicitWidth + 14
                Layout.preferredHeight: monitors.headerHeight - 2
                radius: 4
                color: card.tone

                Text {
                    id: zoneText
                    anchors.centerIn: parent
                    text: card.zone
                    color: card.ink
                    font.pixelSize: Theme.fontZone
                    font.weight: Font.Bold
                    font.letterSpacing: 0.8
                }
            }

            Repeater {
                model: card.flags

                Rectangle {
                    required property var modelData
                    Layout.preferredWidth: flagText.implicitWidth + 10
                    Layout.preferredHeight: monitors.headerHeight - 6
                    radius: 3
                    color: "transparent"
                    border.width: 1
                    border.color: modelData.tone

                    Text {
                        id: flagText
                        anchors.centerIn: parent
                        text: parent.modelData.label
                        color: parent.modelData.tone === Theme.textDim ? Theme.text : parent.modelData.tone
                        font.pixelSize: 9
                        font.weight: Font.Bold
                    }
                }
            }

            Text {
                id: headingText
                Layout.fillWidth: true
                text: card.heading
                color: Theme.text
                font.pixelSize: Theme.fontBase
                font.weight: Font.DemiBold
                elide: Text.ElideRight

                HoverHandler { id: headingHover }
                ToolTip.visible: headingHover.hovered && headingText.truncated
                ToolTip.delay: 300
                ToolTip.text: card.heading
            }
        }

        Rectangle {
            id: frame
            width: monitors.cellWidth
            height: monitors.cellHeight
            color: "black"
            border.width: 2
            border.color: card.tone
        }

        Text {
            width: parent.width
            height: monitors.captionHeight
            text: card.caption
            color: card.captionTone
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            elide: Text.ElideRight
        }
    }

    Item {
        id: monitors
        objectName: "previewMonitors"
        anchors.fill: parent

        readonly property int headerHeight: 24
        readonly property int captionHeight: 30
        readonly property real cellWidth: Math.max(120, Math.min((width - Theme.gap) / 2,
                                                                 (height - headerHeight - captionHeight - 8) * 16 / 9))
        readonly property real cellHeight: cellWidth * 9 / 16

        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: Theme.gap

            // --- EN DIRECT (ou RÉPÉTITION) --------------------------------------
            Monitor {
                objectName: "liveMonitor"
                zone: Live.rehearsal ? qsTr("RÉPÉTITION") : qsTr("EN DIRECT")
                tone: Live.rehearsal ? Theme.preview : Theme.live
                ink: Live.rehearsal ? Theme.onBright : "white"
                flags: root.liveFlags
                heading: Live.onAir || Live.rehearsal
                         ? Live.liveItemTitle + (Live.liveSlideLabel.length > 0 ? " — " + Live.liveSlideLabel : "")
                         : qsTr("Rien à l'antenne")
                caption: Live.rehearsal
                         ? qsTr("Répétition : les sorties publiques ne bougent pas. Salle — %1").arg(AudienceOutput.statusText)
                         : qsTr("Salle — %1").arg(AudienceOutput.statusText)
                captionTone: AudienceOutput.targetLost ? Theme.error
                           : (!AudienceOutput.active && Live.onAir ? Theme.warn : Theme.textDim)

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
                    animated: true      // le moniteur montre ce que joue l'antenne
                    guides: true
                }

                Text {
                    anchors.centerIn: parent
                    visible: !Live.onAir && !Live.rehearsal
                    text: qsTr("Rien à l'antenne")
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
                caption: Live.hasNext ? qsTr("Passera à l'antenne avec « Suivant » (%1).").arg(Shortcuts.labels.next)
                                      : (Live.serviceOpen ? qsTr("Plus rien après la diapositive à l'antenne.") : qsTr("Aucun service ouvert."))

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
