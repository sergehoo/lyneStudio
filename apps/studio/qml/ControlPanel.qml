import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Serveur de contrôle local : état, code de jumelage, sessions.
Item {
    id: root

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.gap

        Text {
            Layout.fillWidth: true
            text: qsTr("Socle de la future télécommande Lyne Remote. Aucune commande n'est acceptée sans jumelage. Par défaut, seul ce poste peut se connecter.")
            color: Theme.textDim
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Rectangle {
                width: 10
                height: 10
                radius: 5
                color: ControlServer.listening ? Theme.ok : (ControlServer.errorText.length > 0 ? Theme.error : Theme.textDim)
            }

            Text {
                Layout.fillWidth: true
                text: ControlServer.listening ? ControlServer.address
                                              : (ControlServer.errorText.length > 0 ? ControlServer.errorText : qsTr("Serveur arrêté"))
                color: ControlServer.errorText.length > 0 && !ControlServer.listening ? Theme.error : Theme.text
                font.pixelSize: Theme.fontBase
                wrapMode: Text.WordWrap
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            CheckBox {
                id: lanBox
                text: qsTr("Ouvrir au réseau local")
                enabled: !ControlServer.listening
                checked: ControlServer.lanEnabled
                palette.windowText: Theme.text
                font.pixelSize: Theme.fontBase
            }

            Item { Layout.fillWidth: true }

            LButton {
                text: ControlServer.listening ? qsTr("Arrêter le serveur") : qsTr("Démarrer le serveur")
                active: ControlServer.listening
                accent: Theme.ok
                onClicked: ControlServer.listening ? ControlServer.stop() : ControlServer.start(48620, lanBox.checked)
            }
        }

        Text {
            Layout.fillWidth: true
            visible: lanBox.checked && !ControlServer.listening
            text: qsTr("Sur le réseau local, la liaison n'est pas chiffrée en Phase 0 : à réserver à un réseau de régie de confiance.")
            color: Theme.warn
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }

        Rectangle {
            Layout.fillWidth: true
            visible: ControlServer.listening
            implicitHeight: pairing.implicitHeight + 20
            radius: Theme.radius
            color: Theme.field
            border.width: 1
            border.color: Theme.border

            RowLayout {
                id: pairing
                anchors.fill: parent
                anchors.margins: 10
                spacing: 12

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Text {
                        text: qsTr("Code de jumelage")
                        color: Theme.textDim
                        font.pixelSize: Theme.fontSmall
                    }

                    Text {
                        text: ControlServer.pairingCode.length > 0
                              ? ControlServer.pairingCode.substring(0, 3) + " " + ControlServer.pairingCode.substring(3)
                              : qsTr("suspendu")
                        color: ControlServer.pairingCode.length > 0 ? Theme.text : Theme.warn
                        font.pixelSize: 26
                        font.weight: Font.Bold
                        font.family: "Menlo"
                    }

                    Text {
                        text: ControlServer.pairingCode.length > 0
                              ? qsTr("Valable encore %1 s, à usage unique").arg(ControlServer.pairingSecondsLeft)
                              : qsTr("Trop d'essais refusés : nouveau code dans un instant")
                        color: Theme.textDim
                        font.pixelSize: Theme.fontSmall
                    }
                }

                LButton {
                    text: qsTr("Nouveau code")
                    onClicked: ControlServer.renewPairingCode()
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                Layout.fillWidth: true
                text: qsTr("Sessions (%1 jumelée(s))").arg(ControlServer.sessionCount)
                color: Theme.text
                font.pixelSize: Theme.fontBase
                font.weight: Font.DemiBold
            }

            LButton {
                text: qsTr("Tout révoquer")
                enabled: ControlServer.sessionCount > 0
                disabledReason: qsTr("Aucune session jumelée")
                onClicked: ControlServer.revokeAll()
            }
        }

        ListView {
            id: sessions
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 6
            model: ControlServer.sessions

            delegate: Rectangle {
                id: session

                required property var modelData

                width: sessions.width
                height: 44
                radius: Theme.radius
                color: Theme.panelAlt
                border.width: 1
                border.color: session.modelData.authenticated ? Theme.ok : Theme.border

                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 8

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0

                        Text {
                            Layout.fillWidth: true
                            text: session.modelData.name
                            color: Theme.text
                            font.pixelSize: Theme.fontBase
                            elide: Text.ElideRight
                        }

                        Text {
                            Layout.fillWidth: true
                            text: qsTr("%1 · depuis %2").arg(session.modelData.address).arg(session.modelData.since)
                            color: Theme.textDim
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideRight
                        }
                    }

                    LButton {
                        text: qsTr("Révoquer")
                        implicitHeight: 26
                        onClicked: ControlServer.revokeSession(session.modelData.sessionId)
                    }
                }
            }

            Text {
                anchors.centerIn: parent
                visible: sessions.count === 0
                text: ControlServer.listening ? qsTr("Aucune télécommande connectée.") : qsTr("Serveur arrêté.")
                color: Theme.textDim
                font.pixelSize: Theme.fontBase
            }
        }

        Text {
            Layout.fillWidth: true
            visible: ControlServer.lastCommand.length > 0
            text: qsTr("Dernière commande : %1").arg(ControlServer.lastCommand)
            color: Theme.textDim
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }
    }
}
