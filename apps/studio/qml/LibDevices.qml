import QtQuick
import QtQuick.Layouts
import Lyne.Backend

// Périphériques : état résumé. Le détail (ports série, OBS) s'ouvre dans la
// fenêtre « Régie audiovisuelle ».
Item {
    id: root

    signal devicesRequested()

    component Line: RowLayout {
        property string label: ""
        property string value: ""
        property color tone: Theme.textDim

        Layout.fillWidth: true
        spacing: 8

        Rectangle { width: 9; height: 9; radius: 4.5; color: parent.tone }
        Text {
            Layout.fillWidth: true
            text: parent.label + " : " + parent.value
            color: Theme.text
            font.pixelSize: Theme.fontBase
            wrapMode: Text.WordWrap
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 9

        Line {
            label: qsTr("Écrans")
            value: qsTr("%n détecté(s)", "", ScreenManager.count)
            tone: Theme.ok
        }

        Line {
            label: qsTr("Sortie Assemblée")
            // Le même état que partout ailleurs : « ouverte » ne se dit qu'une fois l'affichage confirmé.
            value: Air.room === "showing" ? AudienceOutput.targetScreenName
                 : (Air.room === "opening" ? qsTr("ouverture sur %1…").arg(AudienceOutput.targetScreenName)
                 : (Air.room === "lost" ? qsTr("écran déconnecté") : qsTr("fermée")))
            tone: Air.room === "showing" ? Theme.live : (Air.room === "closed" ? Theme.textDim : Theme.warn)
        }

        Line {
            label: qsTr("Retour scène")
            value: Air.stage === "showing" ? StageOutput.targetScreenName
                 : (Air.stage === "opening" ? qsTr("ouverture sur %1…").arg(StageOutput.targetScreenName)
                 : (Air.stage === "lost" ? qsTr("écran déconnecté") : qsTr("fermé")))
            tone: Air.stage === "showing" ? Theme.ok : (Air.stage === "closed" ? Theme.textDim : Theme.warn)
        }

        Line {
            label: qsTr("Ports série")
            value: qsTr("%n port(s)", "", SerialPorts.count)
        }

        Line {
            label: qsTr("OBS")
            value: ObsAdapter.connected ? ObsAdapter.displayName
                                        : (ObsAdapter.connection === "failed" ? qsTr("échec de connexion") : qsTr("non connecté"))
            tone: ObsAdapter.connected ? Theme.ok : (ObsAdapter.connection === "failed" ? Theme.error : Theme.textDim)
        }

        Line {
            label: qsTr("Télécommandes")
            value: ControlServer.listening ? qsTr("%1 jumelée(s), %2 connectée(s)").arg(ControlServer.deviceCount).arg(ControlServer.sessionCount)
                                           : qsTr("serveur arrêté, %1 jumelée(s)").arg(ControlServer.deviceCount)
            tone: ControlServer.listening ? Theme.ok : Theme.textDim
        }

        LButton {
            Layout.fillWidth: true
            text: qsTr("Régie audiovisuelle…")
            hint: qsTr("Ports série et connexion OBS")
            onClicked: root.devicesRequested()
        }

        Text {
            Layout.fillWidth: true
            text: qsTr("Consoles audio, caméras, commutateurs, cartes de capture et processeurs LED : aucun adaptateur n'existe encore. Ils viendront en Phase 2, une fois les modèles pilotes choisis et essayés.")
            color: Theme.textDim
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }

        Item { Layout.fillHeight: true }
    }
}
