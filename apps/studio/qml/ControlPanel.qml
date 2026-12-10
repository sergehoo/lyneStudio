import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Télécommandes Lyne Remote : serveur local, QR code de jumelage, demandes à
// confirmer sur ce poste, sessions et rôles.
Flickable {
    id: root

    contentWidth: width
    contentHeight: content.implicitHeight
    clip: true
    boundsBehavior: Flickable.StopAtBounds

    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

    ColumnLayout {
        id: content
        width: root.width - 12
        spacing: Theme.gap

        Text {
            Layout.fillWidth: true
            text: qsTr("Un téléphone ou une tablette du même réseau peut piloter le direct. Aucune commande n'est acceptée sans jumelage, et chaque appareil est confirmé ici. Par défaut, seul ce poste peut se connecter.")
            color: Theme.textDim
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }

        // --- Serveur ---------------------------------------------------------------------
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
                text: ControlServer.listening
                      ? (ControlServer.lanEnabled ? qsTr("À l'écoute sur le réseau local — %1").arg(ControlServer.address)
                                                  : qsTr("À l'écoute sur ce poste uniquement — %1").arg(ControlServer.address))
                      : (ControlServer.errorText.length > 0 ? ControlServer.errorText : qsTr("Serveur arrêté"))
                color: ControlServer.errorText.length > 0 && !ControlServer.listening ? Theme.error : Theme.text
                font.pixelSize: Theme.fontBase
                wrapMode: Text.WordWrap
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            LCheck {
                id: lanBox
                objectName: "lanBox"
                Layout.fillWidth: true
                text: qsTr("Ouvrir au réseau local (téléphones et tablettes)")
                enabled: !ControlServer.listening
                checked: ControlServer.lanEnabled
            }

            LButton {
                objectName: "serverButton"
                text: ControlServer.listening ? qsTr("Arrêter le serveur") : qsTr("Démarrer le serveur")
                active: ControlServer.listening
                accent: Theme.ok
                onClicked: ControlServer.listening ? ControlServer.stop() : ControlServer.start(48620, lanBox.checked)
            }
        }

        Text {
            Layout.fillWidth: true
            visible: lanBox.checked || ControlServer.lanEnabled
            text: qsTr("Sur le réseau local, la liaison n'est pas chiffrée : à réserver à un réseau de régie de confiance, jamais à un Wi-Fi ouvert au public.")
            color: Theme.warn
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }

        LCheck {
            Layout.fillWidth: true
            text: qsTr("Confirmer chaque nouvel appareil sur ce poste (recommandé)")
            checked: ControlServer.approvalRequired
            onToggled: ControlServer.approvalRequired = checked
        }

        Text {
            Layout.fillWidth: true
            visible: !ControlServer.approvalRequired
            text: qsTr("Sans confirmation, toute personne qui voit le code obtient toutes les commandes.")
            color: Theme.warn
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }

        // --- Jumelage : QR code et code --------------------------------------------------------
        Rectangle {
            Layout.fillWidth: true
            visible: ControlServer.listening
            implicitHeight: pairing.implicitHeight + 24
            radius: Theme.radius
            color: Theme.field
            border.width: 1
            border.color: Theme.border

            RowLayout {
                id: pairing
                anchors.fill: parent
                anchors.margins: 12
                spacing: 14

                Rectangle {
                    visible: ControlServer.pairingUrl.length > 0
                    Layout.preferredWidth: 188
                    Layout.preferredHeight: 188
                    Layout.alignment: Qt.AlignTop
                    radius: 6
                    color: "white"

                    Image {
                        objectName: "pairingQr"
                        anchors.centerIn: parent
                        width: 180
                        height: 180
                        // Calculé sur ce poste : rien n'est demandé à un service extérieur.
                        source: ControlServer.pairingUrl.length > 0
                                ? "image://qr/" + encodeURIComponent(ControlServer.pairingUrl) : ""
                        sourceSize.width: 360
                        sourceSize.height: 360
                        fillMode: Image.PreserveAspectFit
                        smooth: false
                        cache: false
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    spacing: 4

                    Text {
                        Layout.fillWidth: true
                        visible: ControlServer.pairingUrl.length > 0
                        text: qsTr("Scannez ce QR code avec l'appareil photo du téléphone, ou ouvrez l'adresse ci-dessous puis saisissez le code.")
                        color: Theme.textDim
                        font.pixelSize: Theme.fontSmall
                        wrapMode: Text.WordWrap
                    }

                    Text {
                        Layout.fillWidth: true
                        visible: ControlServer.remoteUrl.length > 0
                        text: ControlServer.remoteUrl
                        color: Theme.selection
                        font.pixelSize: Theme.fontBase
                        font.family: "Menlo"
                        wrapMode: Text.WrapAnywhere
                    }

                    Text {
                        Layout.fillWidth: true
                        visible: ControlServer.remoteStatus.length > 0
                        text: ControlServer.remoteStatus
                        color: Theme.warn
                        font.pixelSize: Theme.fontSmall
                        wrapMode: Text.WordWrap
                    }

                    Text {
                        Layout.topMargin: 6
                        text: qsTr("Code de jumelage")
                        color: Theme.textDim
                        font.pixelSize: Theme.fontSmall
                    }

                    Text {
                        objectName: "pairingCode"
                        text: ControlServer.pairingCode.length > 0
                              ? ControlServer.pairingCode.substring(0, 3) + " " + ControlServer.pairingCode.substring(3)
                              : qsTr("suspendu")
                        color: ControlServer.pairingCode.length > 0 ? Theme.text : Theme.warn
                        font.pixelSize: 26
                        font.weight: Font.Bold
                        font.family: "Menlo"
                    }

                    Text {
                        Layout.fillWidth: true
                        text: ControlServer.pairingCode.length > 0
                              ? qsTr("Valable encore %1 s, à usage unique").arg(ControlServer.pairingSecondsLeft)
                              : qsTr("Trop d'essais refusés : nouveau code dans un instant")
                        color: Theme.textDim
                        font.pixelSize: Theme.fontSmall
                        wrapMode: Text.WordWrap
                    }

                    LButton {
                        Layout.topMargin: 4
                        text: qsTr("Nouveau code")
                        hint: qsTr("Annule le code affiché et en tire un autre")
                        onClicked: ControlServer.renewPairingCode()
                    }
                }
            }
        }

        // --- Demandes à confirmer ------------------------------------------------------------------
        Repeater {
            model: ControlServer.pendingRequests

            delegate: Rectangle {
                id: request

                required property var modelData

                Layout.fillWidth: true
                implicitHeight: requestColumn.implicitHeight + 20
                radius: Theme.radius
                color: Qt.rgba(Theme.warn.r, Theme.warn.g, Theme.warn.b, 0.14)
                border.width: 1
                border.color: Theme.warn

                ColumnLayout {
                    id: requestColumn
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 8

                    Text {
                        Layout.fillWidth: true
                        text: qsTr("« %1 » (%2) demande à se jumeler. Quel rôle lui donner ?")
                                  .arg(request.modelData.name).arg(request.modelData.address)
                        color: Theme.text
                        font.pixelSize: Theme.fontBase
                        font.weight: Font.DemiBold
                        wrapMode: Text.WordWrap
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: 6

                        LButton {
                            text: qsTr("Régisseur")
                            hint: qsTr("Toutes les commandes : diapositives, noir, sécurité, effacements, médias")
                            primary: true
                            onClicked: ControlServer.approve(request.modelData.sessionId, "operator")
                        }
                        LButton {
                            text: qsTr("Assistant")
                            hint: qsTr("Précédent et suivant uniquement")
                            onClicked: ControlServer.approve(request.modelData.sessionId, "assistant")
                        }
                        LButton {
                            text: qsTr("Lecture seule")
                            hint: qsTr("Voit le direct, ne commande rien")
                            onClicked: ControlServer.approve(request.modelData.sessionId, "viewer")
                        }
                        LButton {
                            text: qsTr("Refuser")
                            accent: Theme.error
                            onClicked: ControlServer.refuse(request.modelData.sessionId)
                        }
                    }
                }
            }
        }

        // --- Sessions ---------------------------------------------------------------------------------
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                Layout.fillWidth: true
                text: qsTr("Appareils jumelés (%1)").arg(ControlServer.sessionCount)
                color: Theme.text
                font.pixelSize: Theme.fontBase
                font.weight: Font.DemiBold
            }

            LButton {
                text: qsTr("Tout révoquer")
                enabled: ControlServer.sessionCount > 0
                disabledReason: qsTr("Aucun appareil jumelé")
                onClicked: ControlServer.revokeAll()
            }
        }

        Text {
            Layout.fillWidth: true
            visible: ControlServer.sessionCount === 0
            text: ControlServer.listening ? qsTr("Aucune télécommande connectée.") : qsTr("Serveur arrêté.")
            color: Theme.textDim
            font.pixelSize: Theme.fontBase
        }

        Repeater {
            model: ControlServer.sessions

            delegate: Rectangle {
                id: session

                required property var modelData

                Layout.fillWidth: true
                implicitHeight: 48
                radius: Theme.radius
                color: Theme.panelAlt
                border.width: 1
                border.color: Theme.border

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
                            text: qsTr("%1 · %2 · depuis %3").arg(session.modelData.roleLabel)
                                      .arg(session.modelData.address).arg(session.modelData.since)
                            color: Theme.textDim
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideRight
                        }
                    }

                    LButton {
                        text: qsTr("Révoquer")
                        hint: qsTr("Déconnecte cet appareil ; il devra être jumelé de nouveau")
                        implicitHeight: 26
                        onClicked: ControlServer.revokeSession(session.modelData.sessionId)
                    }
                }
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
