import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Test de connexion à OBS Studio (obs-websocket 5). Lecture seule en Phase 0.
Item {
    id: root

    readonly property color stateColor: ObsAdapter.connected ? Theme.ok
                                        : (ObsAdapter.busy ? Theme.preview
                                           : (ObsAdapter.connection === "failed" ? Theme.error : Theme.textDim))

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.gap

        Text {
            Layout.fillWidth: true
            text: qsTr("Phase 0 : connexion, authentification et lecture d'état. Démarrer ou arrêter un direct viendra en Phase 2, avec confirmation renforcée. Le mot de passe reste en mémoire : il n'est ni journalisé ni enregistré.")
            color: Theme.textDim
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 8
            rowSpacing: 8

            Text { text: qsTr("Adresse"); color: Theme.textDim; font.pixelSize: Theme.fontBase }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                LField {
                    id: hostField
                    Layout.fillWidth: true
                    text: ObsAdapter.host
                    enabled: !ObsAdapter.connected && !ObsAdapter.busy
                    onEditingFinished: ObsAdapter.host = text
                }

                LField {
                    id: portField
                    Layout.preferredWidth: 76
                    text: ObsAdapter.port
                    enabled: !ObsAdapter.connected && !ObsAdapter.busy
                    validator: IntValidator { bottom: 1; top: 65535 }
                    onEditingFinished: ObsAdapter.port = parseInt(text)
                }
            }

            Text { text: qsTr("Mot de passe"); color: Theme.textDim; font.pixelSize: Theme.fontBase }
            LField {
                id: passwordField
                Layout.fillWidth: true
                echoMode: TextInput.Password
                placeholderText: qsTr("Laisser vide si OBS n'en exige pas")
                enabled: !ObsAdapter.connected && !ObsAdapter.busy
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            LButton {
                Layout.fillWidth: true
                text: ObsAdapter.busy ? qsTr("Connexion en cours…") : qsTr("Tester la connexion")
                primary: !ObsAdapter.connected
                enabled: !ObsAdapter.busy && !ObsAdapter.connected
                disabledReason: ObsAdapter.busy ? qsTr("Connexion en cours") : qsTr("Déjà connecté")
                onClicked: {
                    ObsAdapter.host = hostField.text
                    ObsAdapter.port = parseInt(portField.text)
                    ObsAdapter.setPassword(passwordField.text)
                    ObsAdapter.connectDevice()
                }
            }

            LButton {
                text: qsTr("Déconnecter")
                enabled: ObsAdapter.connected || ObsAdapter.busy
                disabledReason: qsTr("Aucune connexion ouverte")
                onClicked: ObsAdapter.disconnectDevice()
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: stateColumn.implicitHeight + 18
            radius: Theme.radius
            color: Theme.field
            border.width: 1
            border.color: root.stateColor

            ColumnLayout {
                id: stateColumn
                anchors.fill: parent
                anchors.margins: 9
                spacing: 4

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Rectangle { width: 10; height: 10; radius: 5; color: root.stateColor }

                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        color: ObsAdapter.connection === "failed" ? Theme.error : Theme.text
                        font.pixelSize: Theme.fontBase
                        font.weight: Font.DemiBold
                        text: ObsAdapter.connected ? qsTr("Connecté — %1").arg(ObsAdapter.displayName)
                              : (ObsAdapter.busy ? qsTr("Connexion en cours…")
                                 : (ObsAdapter.connection === "failed" ? ObsAdapter.lastError : qsTr("Non connecté")))
                    }
                }

                Text {
                    Layout.fillWidth: true
                    visible: ObsAdapter.connected
                    wrapMode: Text.WordWrap
                    color: Theme.textDim
                    font.pixelSize: Theme.fontSmall
                    text: qsTr("%1 · obs-websocket %2 · aller-retour %3 ms")
                              .arg(ObsAdapter.platform).arg(ObsAdapter.webSocketVersion).arg(ObsAdapter.latencyMs)
                }

                Text {
                    Layout.fillWidth: true
                    visible: ObsAdapter.connected
                    wrapMode: Text.WordWrap
                    color: ObsAdapter.simulator ? Theme.warn : Theme.textDim
                    font.pixelSize: Theme.fontSmall
                    text: qsTr("Statut de compatibilité : %1").arg(ObsAdapter.certification)
                }
            }
        }

        GridLayout {
            Layout.fillWidth: true
            visible: ObsAdapter.connected
            columns: 2
            columnSpacing: 12
            rowSpacing: 4

            Text { text: qsTr("Flux"); color: Theme.textDim; font.pixelSize: Theme.fontBase }
            Text {
                Layout.fillWidth: true
                color: ObsAdapter.streamActive ? Theme.live : Theme.text
                font.pixelSize: Theme.fontBase
                font.weight: ObsAdapter.streamActive ? Font.Bold : Font.Normal
                text: !ObsAdapter.streamKnown ? qsTr("état inconnu")
                      : (ObsAdapter.streamActive ? qsTr("EN DIRECT · %1").arg(ObsAdapter.streamTimecode) : qsTr("arrêté"))
            }

            Text { text: qsTr("Enregistrement"); color: Theme.textDim; font.pixelSize: Theme.fontBase }
            Text {
                Layout.fillWidth: true
                color: ObsAdapter.recordActive ? Theme.live : Theme.text
                font.pixelSize: Theme.fontBase
                text: !ObsAdapter.recordKnown ? qsTr("état inconnu")
                      : (ObsAdapter.recordActive ? qsTr("en cours · %1").arg(ObsAdapter.recordTimecode) : qsTr("arrêté"))
            }

            Text { text: qsTr("Scène"); color: Theme.textDim; font.pixelSize: Theme.fontBase }
            Text {
                Layout.fillWidth: true
                color: Theme.text
                font.pixelSize: Theme.fontBase
                wrapMode: Text.WordWrap
                text: ObsAdapter.currentScene.length > 0
                      ? qsTr("%1 (parmi : %2)").arg(ObsAdapter.currentScene).arg(ObsAdapter.scenes.join(", "))
                      : qsTr("inconnue")
            }
        }

        Text {
            visible: ObsAdapter.connected
            text: qsTr("Capacités constatées sur cette instance")
            color: Theme.text
            font.pixelSize: Theme.fontBase
            font.weight: Font.DemiBold
        }

        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: ObsAdapter.connected
            clip: true
            spacing: 2
            model: ObsAdapter.capabilities

            delegate: Text {
                required property string modelData
                width: ListView.view.width
                text: "• " + ObsAdapter.capabilityLabel(modelData)
                color: modelData.endsWith(".declared") ? Theme.textDim : Theme.text
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.WordWrap
            }
        }

        Item {
            Layout.fillHeight: true
            visible: !ObsAdapter.connected
        }
    }
}
