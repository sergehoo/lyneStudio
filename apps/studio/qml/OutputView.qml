import QtQuick
import Lyne.Backend

// Contenu de la sortie Assemblée : le programme, et rien d'autre.
Item {
    id: root

    // Contrôleur de cette sortie, fourni à la création de la fenêtre.
    property QtObject controller: null

    focus: true

    // Si la sortie recouvre l'écran de la régie, elle reçoit le clavier :
    // Échap la ferme et les commandes de base restent disponibles.
    Keys.onPressed: (event) => {
        switch (event.key) {
        case Qt.Key_Escape:
            if (root.controller)
                root.controller.close()
            break
        case Qt.Key_Right:
        case Qt.Key_PageDown:
            Live.next()
            break
        case Qt.Key_Left:
        case Qt.Key_PageUp:
            Live.previous()
            break
        case Qt.Key_F12:
            Live.toggleBlack()
            break
        case Qt.Key_F9:
            Live.toggleSafety()
            break
        default:
            return
        }
        event.accepted = true
    }

    SlideView {
        anchors.fill: parent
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
        animated: true
        reportsFrames: true
    }

    // Pendant une animation, chaque image dessinée dit sa durée au garde-fou : si la sortie
    // peine, les animations sont suspendues et les titres s'affichent immobiles.
    FrameAnimation {
        running: Motion.animating
        onTriggered: Motion.reportFrame(frameTime)
    }

    Rectangle {
        visible: root.controller !== null && root.controller.coversControlScreen && hintTimer.running
        anchors.top: parent.top
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.topMargin: 24
        radius: 8
        color: "#cc000000"
        border.width: 1
        border.color: "#66ffffff"
        width: hintText.implicitWidth + 36
        height: hintText.implicitHeight + 20

        Text {
            id: hintText
            anchors.centerIn: parent
            text: qsTr("Cette sortie recouvre l'écran de régie — Échap pour la fermer")
            color: "white"
            font.pixelSize: 18
        }
    }

    Timer {
        id: hintTimer
        interval: 4000
        running: true
    }
}
