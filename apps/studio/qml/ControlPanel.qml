import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Télécommandes Lyne Remote : serveur local, liaison chiffrée, jumelage par
// QR code, demandes à approuver sur ce poste, appareils jumelés et capacités.
Flickable {
    id: root

    // Appareil dont la révocation attend confirmation, et celui dont les capacités sont dépliées.
    property string confirmRevokeId: ""
    property string expandedId: ""
    property bool confirmRevokeAll: false
    property string tlsMessage: ""
    property bool tlsMessageIsError: false

    contentWidth: width
    contentHeight: content.implicitHeight
    clip: true
    boundsBehavior: Flickable.StopAtBounds

    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

    component Caption: Text {
        Layout.fillWidth: true
        color: Theme.textDim
        font.pixelSize: Theme.fontSmall
        wrapMode: Text.WordWrap
    }

    component Heading: Text {
        Layout.fillWidth: true
        Layout.topMargin: 6
        color: Theme.text
        font.pixelSize: Theme.fontBase
        font.weight: Font.DemiBold
    }

    ColumnLayout {
        id: content
        width: root.width - 12
        spacing: Theme.gap

        Caption {
            text: qsTr("Un téléphone ou une tablette peut piloter le direct. Chaque appareil est approuvé ici, reçoit des capacités précises et prouve son identité à chaque connexion. Par défaut, seul ce poste peut se connecter.")
        }

        Caption {
            visible: !ControlServer.cryptoAvailable
            color: Theme.error
            text: qsTr("La vérification des signatures d'appareils n'est pas disponible sur cette plateforme : la télécommande reste fermée plutôt que mal protégée.")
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
                      ? (ControlServer.secure ? qsTr("Réseau local, liaison chiffrée — %1").arg(ControlServer.address)
                                              : qsTr("Ce poste uniquement — %1").arg(ControlServer.address))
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
                text: qsTr("Ouvrir au réseau local, en liaison chiffrée")
                enabled: !ControlServer.listening && ControlServer.lanAvailable
                disabledReason: ControlServer.listening ? qsTr("Arrêtez d'abord le serveur pour changer ce réglage")
                                                        : ControlServer.lanUnavailableReason
                checked: ControlServer.lanEnabled
            }

            LButton {
                objectName: "serverButton"
                text: ControlServer.listening ? qsTr("Arrêter le serveur") : qsTr("Démarrer le serveur")
                active: ControlServer.listening
                accent: Theme.ok
                enabled: ControlServer.cryptoAvailable
                disabledReason: qsTr("Télécommande indisponible sur cette plateforme")
                onClicked: ControlServer.listening ? ControlServer.stop() : ControlServer.start(48620, lanBox.checked && ControlServer.lanAvailable)
            }
        }

        // Pourquoi le réseau local est indisponible : jamais de repli en clair.
        Caption {
            objectName: "lanReason"
            visible: !ControlServer.lanAvailable
            color: Theme.warn
            text: ControlServer.lanUnavailableReason
        }

        // --- Certificat du poste ------------------------------------------------------------
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: tls.implicitHeight + 20
            radius: Theme.radius
            color: Theme.panelAlt
            border.width: 1
            border.color: Theme.border

            ColumnLayout {
                id: tls
                anchors.fill: parent
                anchors.margins: 10
                spacing: 6

                readonly property var status: ControlServer.tlsStatus

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Certificat du poste (liaison chiffrée)")
                    color: Theme.text
                    font.pixelSize: Theme.fontBase
                    font.weight: Font.DemiBold
                }

                Caption {
                    text: qsTr("Fourni par votre organisation : un certificat émis par une autorité reconnue des téléphones, pour le nom DNS de ce poste. Lyne n'accepte pas de certificat auto-signé et ne demande jamais d'ignorer un avertissement.")
                }

                Caption {
                    visible: tls.status.ok === true
                    color: Theme.ok
                    text: tls.status.ok === true
                          ? qsTr("En place : %1 — émis par %2 — valable jusqu'au %3 (%4 jour(s)).")
                                .arg(tls.status.description.hostName).arg(tls.status.description.issuer)
                                .arg(tls.status.description.validTo).arg(tls.status.description.daysLeft)
                          : ""
                }

                Caption {
                    visible: tls.status.configured === true && tls.status.ok !== true
                    color: Theme.error
                    text: tls.status.error || ""
                }

                Repeater {
                    model: tls.status.warnings || []
                    Caption {
                        required property string modelData
                        color: Theme.warn
                        text: modelData
                    }
                }

                LField {
                    id: hostField
                    Layout.fillWidth: true
                    placeholderText: qsTr("Nom DNS du poste, par exemple regie.mon-eglise.org")
                    text: tls.status.hostName || ""
                    enabled: !ControlServer.listening
                }
                LField {
                    id: certField
                    Layout.fillWidth: true
                    placeholderText: qsTr("Chemin du certificat (chaîne PEM)")
                    text: tls.status.certificatePath || ""
                    enabled: !ControlServer.listening
                }
                LField {
                    id: keyField
                    Layout.fillWidth: true
                    placeholderText: qsTr("Chemin de la clé privée (PEM, lisible par votre seul compte)")
                    text: tls.status.keyPath || ""
                    enabled: !ControlServer.listening
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 6

                    LButton {
                        text: qsTr("Vérifier et enregistrer")
                        hint: qsTr("Contrôle le certificat, la clé et le nom, puis fait un essai réel de connexion chiffrée sur ce poste")
                        enabled: !ControlServer.listening && hostField.text.length > 0 && certField.text.length > 0 && keyField.text.length > 0
                        disabledReason: ControlServer.listening ? qsTr("Arrêtez d'abord le serveur") : qsTr("Renseignez le nom, le certificat et la clé")
                        onClicked: {
                            const result = ControlServer.setTlsFiles(certField.text, keyField.text, hostField.text)
                            root.tlsMessageIsError = !result.ok
                            root.tlsMessage = result.ok ? qsTr("Certificat vérifié par un essai réel et enregistré.") : result.error
                        }
                    }
                    LButton {
                        text: qsTr("Retirer")
                        enabled: !ControlServer.listening && tls.status.configured === true
                        disabledReason: ControlServer.listening ? qsTr("Arrêtez d'abord le serveur") : qsTr("Aucun certificat configuré")
                        onClicked: {
                            ControlServer.clearTls()
                            root.tlsMessage = ""
                        }
                    }
                }

                Caption {
                    visible: root.tlsMessage.length > 0
                    color: root.tlsMessageIsError ? Theme.error : Theme.ok
                    text: root.tlsMessage
                }
            }
        }

        // --- Jumelage : QR code et code de secours ------------------------------------------------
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
                    Layout.preferredWidth: 208
                    Layout.preferredHeight: 208
                    Layout.alignment: Qt.AlignTop
                    radius: 6
                    color: "white"

                    Image {
                        objectName: "pairingQr"
                        anchors.centerIn: parent
                        width: 200
                        height: 200
                        // Calculé sur ce poste : rien n'est demandé à un service extérieur.
                        source: ControlServer.pairingUrl.length > 0
                                ? "image://qr/" + encodeURIComponent(ControlServer.pairingUrl) : ""
                        sourceSize.width: 400
                        sourceSize.height: 400
                        fillMode: Image.PreserveAspectFit
                        smooth: false
                        cache: false
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    spacing: 4

                    Caption {
                        visible: ControlServer.pairingUrl.length > 0
                        text: qsTr("Scannez ce QR code avec l'appareil photo du téléphone : il porte un secret à usage unique. À défaut, ouvrez l'adresse ci-dessous et saisissez le code de secours.")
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

                    Caption {
                        visible: ControlServer.remoteStatus.length > 0
                        color: Theme.warn
                        text: ControlServer.remoteStatus
                    }

                    Text {
                        Layout.topMargin: 6
                        text: qsTr("Code de secours")
                        color: Theme.textDim
                        font.pixelSize: Theme.fontSmall
                    }

                    Text {
                        objectName: "pairingCode"
                        text: ControlServer.pairingCode.length > 0
                              ? ControlServer.pairingCode.substring(0, 3) + " " + ControlServer.pairingCode.substring(3)
                              : qsTr("indisponible")
                        color: ControlServer.pairingCode.length > 0 ? Theme.text : Theme.warn
                        font.pixelSize: 26
                        font.weight: Font.Bold
                        font.family: "Menlo"
                    }

                    Caption {
                        text: qsTr("Valable encore %1 s, à usage unique ; cinq essais refusés l'annulent.").arg(ControlServer.pairingSecondsLeft)
                    }

                    LButton {
                        Layout.topMargin: 4
                        text: qsTr("Nouveau QR code")
                        hint: qsTr("Annule le QR code et le code affichés et en tire d'autres")
                        onClicked: ControlServer.renewPairing()
                    }
                }
            }
        }

        // --- Demandes à approuver ------------------------------------------------------------------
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
                        text: qsTr("« %1 »%2, depuis %3, demande à se jumeler. Rien ne lui est permis avant votre approbation.")
                                  .arg(request.modelData.name)
                                  .arg(request.modelData.platform.length > 0 ? " (" + request.modelData.platform + ")" : "")
                                  .arg(request.modelData.address)
                        color: Theme.text
                        font.pixelSize: Theme.fontBase
                        font.weight: Font.DemiBold
                        wrapMode: Text.WordWrap
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: 6

                        LButton {
                            text: qsTr("Approuver : Régisseur")
                            hint: qsTr("Toutes les capacités de pilotage du direct")
                            primary: true
                            onClicked: ControlServer.approve(request.modelData.pairingId, "operator")
                        }
                        LButton {
                            text: qsTr("Approuver : Assistant")
                            hint: qsTr("Précédent, suivant, noir et sécurité")
                            onClicked: ControlServer.approve(request.modelData.pairingId, "assistant")
                        }
                        LButton {
                            text: qsTr("Approuver : Lecture seule")
                            hint: qsTr("Voit le direct, ne commande rien")
                            onClicked: ControlServer.approve(request.modelData.pairingId, "viewer")
                        }
                        LButton {
                            text: qsTr("Refuser")
                            accent: Theme.error
                            onClicked: ControlServer.refuse(request.modelData.pairingId)
                        }
                    }
                }
            }
        }

        // --- Télécommandes jumelées -----------------------------------------------------------------
        Heading {
            objectName: "devicesHeading"
            text: qsTr("Télécommandes jumelées (%1) — %2 connectée(s)").arg(ControlServer.deviceCount).arg(ControlServer.sessionCount)
        }

        Caption {
            text: qsTr("Un appareil jumelé le reste après la fermeture de Lyne Studio, jusqu'à ce que vous lui retiriez l'accès.")
        }

        Caption {
            visible: ControlServer.devices.length === 0
            font.pixelSize: Theme.fontBase
            text: qsTr("Aucun appareil jumelé.")
        }

        Repeater {
            model: ControlServer.devices

            delegate: Rectangle {
                id: device

                required property var modelData

                readonly property bool expanded: root.expandedId === modelData.id
                readonly property bool confirming: root.confirmRevokeId === modelData.id

                Layout.fillWidth: true
                implicitHeight: deviceColumn.implicitHeight + 16
                radius: Theme.radius
                color: Theme.panelAlt
                border.width: 1
                border.color: modelData.connected ? Theme.ok : Theme.border
                opacity: modelData.active ? 1.0 : 0.6

                ColumnLayout {
                    id: deviceColumn
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 6

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        BoundField {
                            Layout.fillWidth: true
                            value: device.modelData.name
                            enabled: device.modelData.active
                            onCommit: (text) => ControlServer.renameDevice(device.modelData.id, text)
                        }

                        Text {
                            text: !device.modelData.active ? qsTr("Accès retiré")
                                  : (device.modelData.connected ? qsTr("Connectée") : qsTr("Hors ligne"))
                            color: !device.modelData.active ? Theme.error : (device.modelData.connected ? Theme.ok : Theme.textDim)
                            font.pixelSize: Theme.fontSmall
                            font.weight: Font.DemiBold
                        }
                    }

                    Caption {
                        text: [device.modelData.platform, device.modelData.roleLabel,
                               device.modelData.active
                                   ? (device.modelData.lastSeen.length > 0 ? qsTr("dernier accès %1").arg(device.modelData.lastSeen) : qsTr("jamais reconnectée"))
                                   : qsTr("accès retiré le %1").arg(device.modelData.revokedAt),
                               device.modelData.connected ? device.modelData.address : ""]
                              .filter(part => part.length > 0).join(" · ")
                    }

                    Flow {
                        Layout.fillWidth: true
                        visible: device.modelData.active && !device.confirming
                        spacing: 6

                        Repeater {
                            model: [
                                { key: "operator", label: qsTr("Régisseur") },
                                { key: "assistant", label: qsTr("Assistant") },
                                { key: "viewer", label: qsTr("Lecture seule") }
                            ]
                            LButton {
                                required property var modelData
                                text: modelData.label
                                implicitHeight: 26
                                active: device.modelData.role === modelData.key
                                hint: qsTr("Donne à cet appareil les capacités habituelles de ce rôle")
                                onClicked: ControlServer.setDeviceRole(device.modelData.id, modelData.key)
                            }
                        }
                        LButton {
                            text: device.expanded ? qsTr("Masquer les capacités") : qsTr("Capacités…")
                            implicitHeight: 26
                            onClicked: root.expandedId = device.expanded ? "" : device.modelData.id
                        }
                        LButton {
                            text: qsTr("Révoquer")
                            hint: qsTr("Retire l'accès : la session se ferme aussitôt et l'appareil ne pourra plus se reconnecter")
                            implicitHeight: 26
                            accent: Theme.error
                            onClicked: root.confirmRevokeId = device.modelData.id
                        }
                    }

                    // Capacités accordées, une par une.
                    Flow {
                        Layout.fillWidth: true
                        visible: device.expanded && device.modelData.active && !device.confirming
                        spacing: 4

                        Repeater {
                            model: ControlServer.allScopes()
                            LCheck {
                                required property string modelData
                                width: Math.max(200, (deviceColumn.width - 8) / 2)
                                text: ControlServer.scopeLabel(modelData)
                                checked: device.modelData.scopes.indexOf(modelData) >= 0
                                onToggled: ControlServer.setDeviceScope(device.modelData.id, modelData, checked)
                            }
                        }
                    }

                    // Confirmation de la révocation, avec le nom de l'appareil.
                    RowLayout {
                        Layout.fillWidth: true
                        visible: device.confirming
                        spacing: 6

                        Text {
                            Layout.fillWidth: true
                            text: qsTr("Retirer l'accès de « %1 » ? Il devra être jumelé de nouveau.").arg(device.modelData.name)
                            color: Theme.warn
                            font.pixelSize: Theme.fontBase
                            wrapMode: Text.WordWrap
                        }
                        LButton {
                            text: qsTr("Oui, révoquer")
                            implicitHeight: 26
                            primary: true
                            accent: Theme.error
                            onClicked: {
                                ControlServer.revokeDevice(device.modelData.id)
                                root.confirmRevokeId = ""
                            }
                        }
                        LButton {
                            text: qsTr("Annuler")
                            implicitHeight: 26
                            onClicked: root.confirmRevokeId = ""
                        }
                    }
                }
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: 6
            visible: !root.confirmRevokeAll

            LButton {
                text: qsTr("Fermer toutes les sessions")
                hint: qsTr("Déconnecte les télécommandes sans retirer leur autorisation")
                enabled: ControlServer.sessionCount > 0
                disabledReason: qsTr("Aucune télécommande connectée")
                onClicked: ControlServer.closeAllSessions()
            }
            LButton {
                text: qsTr("Révoquer tous les appareils")
                accent: Theme.error
                enabled: ControlServer.deviceCount > 0
                disabledReason: qsTr("Aucun appareil jumelé")
                onClicked: root.confirmRevokeAll = true
            }
            LButton {
                text: qsTr("Effacer les appareils révoqués")
                hint: qsTr("Retire de cette liste les appareils dont l'accès a été retiré ; le journal de contrôle les garde")
                enabled: ControlServer.devices.length > ControlServer.deviceCount
                disabledReason: qsTr("Aucun appareil révoqué dans la liste")
                onClicked: ControlServer.purgeRevokedDevices()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: root.confirmRevokeAll
            spacing: 6

            Text {
                Layout.fillWidth: true
                text: qsTr("Retirer l'accès des %1 appareil(s) jumelé(s) ? Chacun devra être jumelé de nouveau.").arg(ControlServer.deviceCount)
                color: Theme.warn
                font.pixelSize: Theme.fontBase
                wrapMode: Text.WordWrap
            }
            LButton {
                text: qsTr("Oui, tout révoquer")
                primary: true
                accent: Theme.error
                onClicked: {
                    ControlServer.revokeAllDevices()
                    root.confirmRevokeAll = false
                }
            }
            LButton {
                text: qsTr("Annuler")
                onClicked: root.confirmRevokeAll = false
            }
        }

        Caption {
            visible: ControlServer.lastCommand.length > 0
            text: qsTr("Dernière commande : %1").arg(ControlServer.lastCommand)
        }
    }
}
