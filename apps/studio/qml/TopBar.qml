import QtQuick
import QtQuick.Layouts
import Lyne.Backend

// Barre supérieure : service courant et son état, réseau, accès rapides et
// indicateurs compacts. Les deux groupes passent à la ligne quand la fenêtre
// est étroite, pour ne jamais pousser un bouton hors de l'écran.
RowLayout {
    id: root

    signal newServiceRequested()
    signal renameRequested()
    signal screensRequested()
    signal remoteRequested()
    signal cloudRequested()
    signal avRequested()
    signal helpRequested()

    spacing: 10

    // Pastille d'état, centrée sur la hauteur d'un bouton.
    component Chip: Item {
        property string label: ""
        property color tone: Theme.textDim
        property bool filled: false

        width: pill.width
        height: 32

        Rectangle {
            id: pill
            anchors.verticalCenter: parent.verticalCenter
            width: chipText.implicitWidth + 16
            height: 22
            radius: 11
            color: parent.filled ? parent.tone : "transparent"
            border.width: 1
            border.color: parent.tone

            Text {
                id: chipText
                anchors.centerIn: parent
                text: pill.parent.label
                color: pill.parent.filled ? "white" : pill.parent.tone
                font.pixelSize: Theme.fontSmall
                font.weight: Font.DemiBold
            }
        }
    }

    component Gauge: Text {
        height: 32
        verticalAlignment: Text.AlignVCenter
        color: Theme.textDim
        font.pixelSize: Theme.fontSmall
    }

    // --- Service courant ----------------------------------------------------------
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
            width: 240
            textRole: "name"
            valueRole: "serviceId"
            model: Studio.services
            displayText: Live.serviceOpen ? Live.serviceName
                                          : (Studio.services.count > 0 ? qsTr("Choisir un service…") : qsTr("Aucun service"))
            enabled: Studio.services.count > 0
            onActivated: Studio.openService(currentValue)

            // La liste se cale sur le service ouvert.
            readonly property string wanted: Studio.currentServiceId
            function align() { currentIndex = indexOfValue(wanted) }
            onWantedChanged: align()
            onCountChanged: align()
        }

        LButton {
            text: qsTr("Nouveau service")
            onClicked: root.newServiceRequested()
        }

        LButton {
            text: qsTr("Renommer")
            visible: Live.serviceOpen
            onClicked: root.renameRequested()
        }

        Chip {
            visible: Live.serviceOpen
            label: Live.serviceStatusLabel
            tone: Live.serviceStatus === "live" ? Theme.live : (Live.serviceStatus === "done" ? Theme.textDim : Theme.selection)
            filled: Live.serviceStatus === "live"
        }
    }

    // --- Indicateurs et accès rapides : groupe fixe, toujours sur une ligne ------------
    Row {
        Layout.alignment: Qt.AlignTop
        spacing: 8

        Gauge {
            visible: SystemMonitor.cpuPercent >= 0
            text: qsTr("CPU %1 %").arg(SystemMonitor.cpuPercent)
            color: SystemMonitor.cpuPercent > 85 ? Theme.warn : Theme.textDim
            font.family: "Menlo"
        }

        Gauge {
            visible: SystemMonitor.memoryMegabytes >= 0
            text: qsTr("%1 Mo").arg(SystemMonitor.memoryMegabytes)
            font.family: "Menlo"
        }

        Gauge {
            visible: SystemMonitor.storageFreeText.length > 0
            text: SystemMonitor.storageFreeText
            color: SystemMonitor.storageLow ? Theme.error : Theme.textDim
        }

        Chip {
            label: ControlServer.listening
                   ? (ControlServer.secure ? qsTr("Réseau local chiffré") : qsTr("Contrôle : ce poste"))
                   : qsTr("Télécommande arrêtée")
            tone: ControlServer.listening ? Theme.ok : Theme.textDim
        }

        Chip {
            visible: ObsAdapter.connected || ObsAdapter.connection === "failed"
            label: ObsAdapter.connected ? qsTr("OBS") : qsTr("OBS : échec")
            tone: ObsAdapter.connected ? Theme.ok : Theme.error
        }

        LButton {
            text: qsTr("Écrans")
            hint: qsTr("Configuration des écrans et du retour scène")
            active: AudienceOutput.active
            accent: Theme.live
            onClicked: root.screensRequested()
        }

        LButton {
            text: qsTr("Télécommande")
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
            text: qsTr("Régie AV")
            hint: qsTr("Périphériques et connexion OBS")
            onClicked: root.avRequested()
        }

        LButton {
            text: qsTr("Aide")
            onClicked: root.helpRequested()
        }
    }
}
