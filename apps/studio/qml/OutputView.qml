import QtQuick
import Lyne.Backend

// Contenu de la fenêtre de sortie publique (écran Assemblée).
Item {
    id: root

    focus: true

    // Si la sortie recouvre l'écran de la régie (poste à un seul écran), elle
    // reçoit le clavier : Échap la ferme et les commandes de base restent
    // disponibles.
    Keys.onPressed: (event) => {
        switch (event.key) {
        case Qt.Key_Escape:
            OutputController.close()
            break
        case Qt.Key_Right:
        case Qt.Key_PageDown:
            LiveState.next()
            break
        case Qt.Key_Left:
        case Qt.Key_PageUp:
            LiveState.previous()
            break
        case Qt.Key_F12:
            LiveState.toggleBlack()
            break
        case Qt.Key_F9:
            LiveState.toggleSafety()
            break
        default:
            return
        }
        event.accepted = true
    }

    SlideSurface {
        anchors.fill: parent
        title: LiveState.slideTitle
        body: LiveState.slideBody
        mode: LiveState.contentMode
        black: LiveState.black
        safety: LiveState.safety
        textCleared: LiveState.textCleared
        safetyTitle: LiveState.safetyTitle
        safetyBody: LiveState.safetyBody
        patternCaption: OutputController.targetScreenName
        showVideo: true
    }

    Rectangle {
        id: hint
        visible: OutputController.coversControlScreen && hintTimer.running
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
