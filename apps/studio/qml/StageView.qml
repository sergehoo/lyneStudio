import QtQuick
import Lyne.Backend

// Retour scène : ce que voit le présentateur. Diapositive en cours,
// suivante, notes, horloge, minuterie et message privé de la régie ; chaque
// élément s'active séparément. En mode miroir, il reproduit la sortie Assemblée.
Item {
    id: root

    property QtObject controller: null

    focus: true
    Keys.onEscapePressed: {
        if (root.controller)
            root.controller.close()
    }

    Rectangle { anchors.fill: parent; color: "#06080b" }

    function formatClock(date) {
        return Qt.formatTime(date, "HH:mm:ss")
    }

    function formatElapsed(ms) {
        const total = Math.max(0, Math.floor(ms / 1000))
        const minutes = Math.floor(total / 60)
        const seconds = total % 60
        return minutes + ":" + (seconds < 10 ? "0" : "") + seconds
    }

    Timer {
        id: ticker
        property date now: new Date()
        interval: 250
        repeat: true
        running: true
        onTriggered: now = new Date()
    }

    // --- Mode miroir -------------------------------------------------------------
    SlideView {
        anchors.fill: parent
        visible: StageDisplay.mirror
        slide: Live.programSlide
        pinnedBackground: Live.pinnedBackground
        ticker: Live.ticker
        band: Live.bandSlide
        pip: Live.pip
        baseSource: Live.cameraBase
        black: Live.black
        safety: Live.safety
        safetySlide: Live.safetySlide
        textCleared: Live.textCleared
        mediaCleared: Live.mediaCleared || Live.mediaEnded
        announcementSlide: Live.announcementSlide
        sequencePlayer: ProgramSequence
        liveSince: Live.programSince
        showVideo: true
    }

    // --- Mise en page du présentateur ---------------------------------------------
    Item {
        id: layout
        anchors.fill: parent
        anchors.margins: root.width * 0.02
        visible: !StageDisplay.mirror

        readonly property real gap: root.width * 0.015
        readonly property real sideWidth: StageDisplay.showNext || StageDisplay.showNotes || StageDisplay.showClock
                                          || StageDisplay.showTimer || stagePlayback.wanted ? width * 0.32 : 0
        readonly property real unit: root.height / 1080

        // Message privé de la régie, en tête.
        Rectangle {
            id: messageBar
            visible: StageDisplay.message.length > 0
            width: parent.width
            height: visible ? messageText.implicitHeight + 28 * layout.unit : 0
            radius: 10 * layout.unit
            color: Theme.preview

            Text {
                id: messageText
                anchors.centerIn: parent
                width: parent.width - 40 * layout.unit
                text: StageDisplay.message
                color: "#1a1200"
                font.pixelSize: 54 * layout.unit
                font.weight: Font.Bold
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
            }
        }

        // Diapositive en cours.
        Item {
            id: currentArea
            visible: StageDisplay.showCurrent
            x: 0
            y: messageBar.height + (messageBar.visible ? layout.gap : 0)
            width: parent.width - layout.sideWidth - (layout.sideWidth > 0 ? layout.gap : 0)
            height: parent.height - y

            Text {
                id: currentLabel
                text: (Live.rehearsal ? qsTr("RÉPÉTITION") : qsTr("EN COURS"))
                      + (Live.liveItemTitle.length > 0 ? "  ·  " + Live.liveItemTitle + " — " + Live.liveSlideLabel : "")
                color: Live.rehearsal ? Theme.preview : Theme.live
                font.pixelSize: 30 * layout.unit
                font.weight: Font.Bold
                elide: Text.ElideRight
                width: parent.width
            }

            Rectangle {
                anchors.top: currentLabel.bottom
                anchors.topMargin: 8 * layout.unit
                width: parent.width
                height: Math.min(parent.height - currentLabel.height - 8 * layout.unit, width * 9 / 16)
                color: "black"
                border.width: 3
                border.color: Live.rehearsal ? Theme.preview : Theme.live

                SlideView {
                    anchors.fill: parent
                    anchors.margins: 3
                    slide: Live.currentSlide
                    pinnedBackground: Live.pinnedBackground
                    textCleared: Live.textCleared
                    mediaCleared: Live.mediaCleared || Live.mediaEnded
                    // Une séquence au programme se voit ici telle qu'elle joue (en répétition : immobile).
                    sequencePlayer: Live.rehearsal ? null : ProgramSequence
                    liveSince: Live.rehearsal ? 0 : Live.programSince
                    operatorView: true
                }

                // Ce que le public voit réellement quand une sécurité est active.
                Rectangle {
                    visible: !Live.rehearsal && (Live.black || Live.safety)
                    anchors.bottom: parent.bottom
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottomMargin: 16 * layout.unit
                    radius: 8 * layout.unit
                    color: "#e6000000"
                    border.width: 2
                    border.color: Theme.warn
                    width: safetyNote.implicitWidth + 40 * layout.unit
                    height: safetyNote.implicitHeight + 20 * layout.unit

                    Text {
                        id: safetyNote
                        anchors.centerIn: parent
                        text: Live.black ? qsTr("Le public voit un écran noir") : qsTr("Le public voit la diapositive de sécurité")
                        color: Theme.warn
                        font.pixelSize: 34 * layout.unit
                        font.weight: Font.Bold
                    }
                }
            }
        }

        // Colonne latérale : suivant, notes, horloge, minuterie.
        Column {
            visible: layout.sideWidth > 0
            x: parent.width - layout.sideWidth
            y: currentArea.y
            width: layout.sideWidth
            spacing: layout.gap

            Column {
                visible: StageDisplay.showNext
                width: parent.width
                spacing: 8 * layout.unit

                Text {
                    width: parent.width
                    text: qsTr("SUIVANT") + (Live.nextLabel.length > 0 ? "  ·  " + Live.nextLabel : "")
                    color: Theme.preview
                    font.pixelSize: 26 * layout.unit
                    font.weight: Font.Bold
                    elide: Text.ElideRight
                }

                Rectangle {
                    width: parent.width
                    height: width * 9 / 16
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
                        font.pixelSize: 30 * layout.unit
                    }
                }
            }

            Row {
                visible: StageDisplay.showClock || StageDisplay.showTimer
                width: parent.width
                spacing: layout.gap

                Column {
                    visible: StageDisplay.showClock
                    width: StageDisplay.showTimer ? (parent.width - layout.gap) / 2 : parent.width

                    Text { text: qsTr("HEURE"); color: "#8892a0"; font.pixelSize: 22 * layout.unit; font.weight: Font.Bold }
                    Text {
                        text: root.formatClock(ticker.now)
                        color: "white"
                        font.pixelSize: 52 * layout.unit
                        font.weight: Font.DemiBold
                        font.family: "Menlo"
                    }
                }

                Column {
                    visible: StageDisplay.showTimer
                    width: StageDisplay.showClock ? (parent.width - layout.gap) / 2 : parent.width

                    Text { text: qsTr("DEPUIS"); color: "#8892a0"; font.pixelSize: 22 * layout.unit; font.weight: Font.Bold }
                    Text {
                        text: Live.onAir ? root.formatElapsed(ticker.now.getTime() - Live.programSince) : "–:––"
                        color: "white"
                        font.pixelSize: 52 * layout.unit
                        font.weight: Font.DemiBold
                        font.family: "Menlo"
                    }
                }
            }

            // Le média ou la séquence au programme : son état et le temps qui reste, pour finir avec l'image.
            Column {
                id: stagePlayback
                objectName: "stagePlayback"
                readonly property bool wanted: RegieView.playbackActive && !Live.rehearsal
                visible: wanted
                width: parent.width

                Text {
                    width: parent.width
                    text: (RegieView.sequenceOnAir ? qsTr("SÉQUENCE") : qsTr("MÉDIA")) + "  ·  " + RegieView.playbackStateLabel.toUpperCase()
                    color: RegieView.playbackState === "ended" ? Theme.warn : "#8892a0"
                    font.pixelSize: 22 * layout.unit
                    font.weight: Font.Bold
                    elide: Text.ElideRight
                }
                Text {
                    objectName: "stagePlaybackTime"
                    text: RegieView.playbackState === "ended" ? "0:00"
                          : (RegieView.playbackLooping ? qsTr("en boucle") : "−" + RegieView.playbackRemaining)
                    color: RegieView.playbackState === "playing" ? "white" : "#8892a0"
                    font.pixelSize: 52 * layout.unit
                    font.weight: Font.DemiBold
                    font.family: "Menlo"
                }
            }

            Column {
                visible: StageDisplay.showNotes
                width: parent.width
                spacing: 6 * layout.unit

                Text { text: qsTr("NOTES"); color: "#8892a0"; font.pixelSize: 22 * layout.unit; font.weight: Font.Bold }
                Text {
                    width: parent.width
                    text: Live.currentNotes.length > 0 ? Live.currentNotes : qsTr("Aucune note pour cette diapositive.")
                    color: Live.currentNotes.length > 0 ? "white" : "#5f6875"
                    font.pixelSize: 40 * layout.unit
                    wrapMode: Text.WordWrap
                    lineHeight: 1.15
                }
            }
        }
    }
}
