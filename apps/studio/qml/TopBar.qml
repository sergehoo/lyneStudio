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

    // --- Projection en salle : ce que montre l'écran de l'Assemblée ------------------
    readonly property string roomLabel: AudienceOutput.targetLost ? qsTr("écran déconnecté")
                                      : (!AudienceOutput.active ? qsTr("sortie fermée")
                                      : (Live.black ? qsTr("noir")
                                      : (Live.safety ? qsTr("sécurité")
                                      : (Live.onAir ? qsTr("à l'antenne") : qsTr("rien à l'antenne")))))
    readonly property color roomTone: AudienceOutput.targetLost ? Theme.error
                                    : (!AudienceOutput.active ? (Live.onAir ? Theme.warn : Theme.textDim)
                                    : (Live.black ? Theme.live
                                    : (Live.safety ? Theme.warn
                                    : (Live.onAir ? Theme.live : Theme.ok))))
    readonly property bool roomFilled: AudienceOutput.active && !AudienceOutput.targetLost && !Live.black && (Live.safety || Live.onAir)
    readonly property string roomHint: AudienceOutput.targetLost
        ? qsTr("L'écran de l'Assemblée est déconnecté. Le direct et le déroulé sont conservés ; la sortie reprendra dès qu'il sera rebranché.")
        : (!AudienceOutput.active
           ? (Live.onAir ? qsTr("Une diapositive est à l'antenne, mais aucune sortie n'est ouverte : la salle ne voit rien. Ouvrez la sortie dans « Écrans ».")
                         : qsTr("Aucune sortie n'est ouverte : la salle ne voit rien. Choisissez l'écran de l'Assemblée dans « Écrans »."))
           : qsTr("%1. Cliquez pour régler les écrans.").arg(AudienceOutput.statusText))

    // --- Diffusion en ligne : état lu auprès d'OBS, jamais commandé d'ici --------------
    readonly property bool obsFailed: ObsAdapter.connection === "failed"
    readonly property bool streaming: ObsAdapter.connected && ObsAdapter.streamKnown && ObsAdapter.streamActive
    readonly property string streamLabel: (ObsAdapter.connected
                                           ? (ObsAdapter.streamKnown
                                              ? (ObsAdapter.streamActive ? qsTr("en diffusion %1").arg(String(ObsAdapter.streamTimecode).split(".")[0])
                                                                         : qsTr("à l'arrêt"))
                                              : qsTr("état inconnu"))
                                           : (root.obsFailed ? qsTr("OBS injoignable") : qsTr("non relié")))
                                          + (ObsAdapter.connected && ObsAdapter.simulator ? qsTr(" · simulateur") : "")
    readonly property color streamTone: root.streaming ? Theme.stream
                                      : (ObsAdapter.connected ? (ObsAdapter.streamKnown ? Theme.ok : Theme.warn)
                                                              : (root.obsFailed ? Theme.error : Theme.textDim))
    readonly property string streamHint: (ObsAdapter.connected
        ? (ObsAdapter.simulator ? qsTr("État lu auprès d'un SIMULATEUR d'OBS : aucune diffusion réelle n'a lieu.") : qsTr("État lu auprès d'OBS (%1).").arg(ObsAdapter.displayName))
        : (root.obsFailed ? qsTr("La connexion à OBS a échoué : voir « Régie AV ».") : qsTr("Aucun encodeur n'est relié : Lyne Studio ne sait rien de la diffusion en ligne.")))
        + " " + qsTr("Lyne Studio lit cet état ; il ne démarre ni n'arrête la diffusion. Sans rapport avec la projection en salle.")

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
            hint: qsTr("Avancement du service. « En cours » : il a été mis à l'antenne au moins une fois. Se change dans le menu Présentation.")
        }
    }

    // --- États de l'antenne et accès rapides : groupe fixe, toujours sur une ligne ------
    Row {
        Layout.alignment: Qt.AlignTop
        spacing: 8

        StateChip {
            objectName: "roomChip"
            family: qsTr("Salle")
            label: root.roomLabel
            tone: root.roomTone
            filled: root.roomFilled
            ink: Live.safety && !Live.black ? Theme.onBright : "white"
            hint: root.roomHint
            clickable: true
            onClicked: root.screensRequested()
        }

        StateChip {
            objectName: "streamChip"
            family: qsTr("Streaming")
            label: root.streamLabel
            tone: root.streamTone
            filled: root.streaming
            ink: Theme.onBright
            hint: root.streamHint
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
