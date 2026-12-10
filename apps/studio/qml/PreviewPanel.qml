import QtQuick
import QtQuick.Layouts
import Lyne.Backend

// Moniteurs EN DIRECT et SUIVANT, avec l'état de la sortie Assemblée.
// En répétition, le moniteur de gauche montre la répétition et rappelle que
// les sorties publiques ne bougent pas.
Panel {
    id: root

    title: qsTr("Aperçu")
    badge: Live.black ? qsTr("NOIR") : (Live.safety ? qsTr("SÉCURITÉ") : (Live.rehearsal ? qsTr("RÉPÉTITION") : ""))
    badgeColor: Live.rehearsal && !Live.black && !Live.safety ? Theme.preview : Theme.live

    readonly property string outputState: AudienceOutput.active
                                          ? AudienceOutput.targetScreenName
                                          : (AudienceOutput.targetLost ? qsTr("écran déconnecté") : qsTr("aucune sortie ouverte"))

    Item {
        id: monitors
        objectName: "previewMonitors"
        anchors.fill: parent

        readonly property int headerHeight: 22
        readonly property real cellWidth: Math.max(80, Math.min((width - Theme.gap) / 2, (height - headerHeight - 4) * 16 / 9))
        readonly property real cellHeight: cellWidth * 9 / 16

        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: Theme.gap

            // --- EN DIRECT (ou RÉPÉTITION) --------------------------------------
            Column {
                width: monitors.cellWidth
                spacing: 4

                Row {
                    width: parent.width
                    height: monitors.headerHeight
                    spacing: 8

                    Rectangle {
                        id: liveTag
                        width: liveTagText.implicitWidth + 14
                        height: parent.height - 2
                        radius: 4
                        color: Live.rehearsal ? Theme.preview : Theme.live

                        Text {
                            id: liveTagText
                            anchors.centerIn: parent
                            text: Live.rehearsal ? qsTr("RÉPÉTITION") : qsTr("EN DIRECT")
                            color: Live.rehearsal ? "#1a1200" : "white"
                            font.pixelSize: Theme.fontSmall
                            font.weight: Font.Bold
                        }
                    }

                    Text {
                        width: parent.width - liveTag.width - parent.spacing
                        anchors.verticalCenter: parent.verticalCenter
                        elide: Text.ElideRight
                        color: Theme.textDim
                        font.pixelSize: Theme.fontSmall
                        text: Live.rehearsal
                              ? qsTr("Sorties publiques inchangées (%1)").arg(root.outputState)
                              : qsTr("Assemblée : %1").arg(root.outputState)
                                + (Live.liveSlideLabel.length > 0 ? " — " + Live.liveSlideLabel : "")
                    }
                }

                Rectangle {
                    width: monitors.cellWidth
                    height: monitors.cellHeight
                    color: "black"
                    border.width: 2
                    border.color: Live.rehearsal ? Theme.preview : Theme.live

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
                    }

                    Text {
                        anchors.centerIn: parent
                        visible: !Live.onAir && !Live.rehearsal
                        text: qsTr("Rien à l'antenne")
                        color: "#8892a0"
                        font.pixelSize: Theme.fontTitle
                    }
                }
            }

            // --- SUIVANT ------------------------------------------------------------
            Column {
                width: monitors.cellWidth
                spacing: 4

                Row {
                    width: parent.width
                    height: monitors.headerHeight
                    spacing: 8

                    Rectangle {
                        id: nextTag
                        width: nextTagText.implicitWidth + 14
                        height: parent.height - 2
                        radius: 4
                        color: Theme.preview

                        Text {
                            id: nextTagText
                            anchors.centerIn: parent
                            text: qsTr("SUIVANT")
                            color: "#1a1200"
                            font.pixelSize: Theme.fontSmall
                            font.weight: Font.Bold
                        }
                    }

                    Text {
                        width: parent.width - nextTag.width - parent.spacing
                        anchors.verticalCenter: parent.verticalCenter
                        elide: Text.ElideRight
                        color: Theme.textDim
                        font.pixelSize: Theme.fontSmall
                        text: Live.hasNext ? Live.nextLabel : qsTr("Fin du déroulé")
                    }
                }

                Rectangle {
                    width: monitors.cellWidth
                    height: monitors.cellHeight
                    color: "black"
                    border.width: 2
                    border.color: Theme.preview

                    SlideView {
                        anchors.fill: parent
                        anchors.margins: 2
                        slide: Live.nextSlide
                        operatorView: true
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
}
