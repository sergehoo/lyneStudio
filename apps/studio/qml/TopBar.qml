import QtQuick
import QtQuick.Layouts
import Lyne.Backend

// Barre supérieure : le service ouvert, puis les deux états que la régie ne
// doit jamais confondre — la projection en salle et la diffusion en ligne —
// et les accès aux réglages. Le groupe de gauche passe à la ligne quand la
// fenêtre est étroite, pour ne jamais pousser un bouton hors de l'écran.
RowLayout {
    id: root

    signal newServiceRequested()
    signal renameRequested()
    signal screensRequested()
    signal remoteRequested()
    signal cloudRequested()
    signal avRequested()

    spacing: 10

    // La projection en salle et la diffusion en ligne viennent de l'état d'antenne (Air), comme les étiquettes
    // du déroulé, les moniteurs et la barre d'état : une seule lecture, donc aucune contradiction possible.

    // --- Service ouvert ---------------------------------------------------------------
    Flow {
        Layout.fillWidth: true
        spacing: 8

        Text {
            height: 32
            verticalAlignment: Text.AlignVCenter
            text: qsTr("Lyne Studio")
            color: Theme.text
            font.pixelSize: 18
            font.weight: Font.Bold
        }

        LComboBox {
            id: serviceBox
            objectName: "serviceBox"
            width: 204
            textRole: "name"
            valueRole: "serviceId"
            model: Studio.services
            displayText: Live.serviceOpen ? Live.serviceName
                                          : (Studio.services.count > 0 ? qsTr("Choisir un service…") : qsTr("Aucun service"))
            enabled: Studio.services.count > 0
            disabledReason: qsTr("Aucun service dans la bibliothèque : créez-en un avec « Nouveau service »")
            onActivated: Studio.openService(currentValue)

            // La liste se cale sur le service ouvert.
            readonly property string wanted: Studio.currentServiceId
            function align() { currentIndex = indexOfValue(wanted) }
            onWantedChanged: align()
            onCountChanged: align()
        }

        LButton {
            objectName: "newServiceButton"
            text: qsTr("Nouveau service")
            hint: qsTr("Créer un service vide et l'ouvrir")
            onClicked: root.newServiceRequested()
        }

        LButton {
            objectName: "renameServiceButton"
            text: qsTr("Renommer")
            enabled: Live.serviceOpen
            disabledReason: qsTr("Aucun service ouvert")
            onClicked: root.renameRequested()
        }

        // L'avancement du service (préparation, en cours, terminé) : ce n'est pas l'état de l'antenne.
        StateChip {
            visible: Live.serviceOpen
            family: qsTr("Service")
            label: Live.serviceStatus === "live" ? qsTr("en cours") : (Live.serviceStatus === "done" ? qsTr("terminé") : qsTr("en préparation"))
            tone: Live.serviceStatus === "live" ? Theme.selection : Theme.textDim
            hint: qsTr("Avancement du service, pas état de la projection. « En cours » : une diapositive a été envoyée au programme au moins une fois. Se change dans le menu Présentation.")
        }
    }

    // --- États de l'antenne et accès rapides : groupe fixe, toujours sur une ligne ------
    Row {
        Layout.alignment: Qt.AlignTop
        spacing: 8

        StateChip {
            objectName: "roomChip"
            family: qsTr("Salle")
            label: Air.roomLabel
            tone: Theme.tone(Air.roomTone)
            filled: Air.roomFilled
            ink: Air.roomTone === "warn" ? Theme.onBright : "white"
            hint: Air.roomHint
            clickable: true
            onClicked: root.screensRequested()
        }

        StateChip {
            objectName: "streamChip"
            family: qsTr("Streaming")
            label: Air.streamLabel
            tone: Theme.tone(Air.streamTone)
            filled: Air.streamFilled
            ink: Theme.onBright
            hint: Air.streamHint
            clickable: true
            onClicked: root.avRequested()
        }

        LButton {
            objectName: "screensButton"
            text: qsTr("Écrans")
            hint: qsTr("Choisir les écrans de l'Assemblée et du retour scène, ouvrir ou fermer les sorties")
            onClicked: root.screensRequested()
        }

        LButton {
            objectName: "remoteButton"
            text: qsTr("Télécommande")
            hint: ControlServer.listening
                  ? (ControlServer.secure ? qsTr("Télécommande ouverte au réseau local, liaison chiffrée")
                                          : qsTr("Télécommande ouverte sur ce poste seulement"))
                  : qsTr("Télécommande arrêtée")
            active: ControlServer.listening
            accent: Theme.ok
            onClicked: root.remoteRequested()
        }

        LButton {
            objectName: "cloudButton"
            text: Cloud.attentionCount > 0 ? qsTr("Lyne Admin (%1)").arg(Cloud.attentionCount) : qsTr("Lyne Admin")
            hint: Cloud.chipText
            active: Cloud.linked
            accent: Cloud.attentionCount > 0 || Cloud.status === "revoked" || Cloud.status === "error" ? Theme.error
                  : (Cloud.status === "offline" || Cloud.pendingCount > 0 ? Theme.warn : Theme.ok)
            onClicked: root.cloudRequested()
        }

        LButton {
            objectName: "avButton"
            text: qsTr("Régie AV")
            hint: qsTr("Périphériques détectés et connexion à OBS")
            onClicked: root.avRequested()
        }
    }
}
