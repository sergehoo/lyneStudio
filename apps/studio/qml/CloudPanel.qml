import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Lyne Admin : relier ce poste à une organisation, publier des services,
// recevoir ceux des autres postes, trancher les conflits. Rien ici n'est
// nécessaire pour projeter, et rien de ce qui vient du serveur ne remplace
// le service ouvert sans un geste de l'opérateur.
Flickable {
    id: root

    property bool confirmUnlink: false
    property string chosenOrganization: ""
    // Résultat de la dernière action demandée ici.
    property string message: ""
    property bool messageIsError: false

    function report(answer) {
        root.message = answer.message
        root.messageIsError = !answer.ok
    }

    // Une seule organisation possible : elle est choisie d'office.
    Connections {
        target: Cloud
        function onChanged() {
            if (!Cloud.signedIn) {
                root.chosenOrganization = ""
                return
            }
            if (root.chosenOrganization.length > 0)
                return
            const allowed = Cloud.organizations.filter(organization => organization.canEnroll)
            if (allowed.length === 1)
                root.chosenOrganization = allowed[0].organizationId
        }
    }

    function stateColor(state) {
        if (state === "synced")
            return Theme.ok
        if (state === "conflict" || state === "rejected")
            return Theme.error
        if (state === "update" || state === "queued" || state === "modified")
            return Theme.warn
        return Theme.textDim
    }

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

    component Fact: RowLayout {
        property string label: ""
        property string value: ""
        Layout.fillWidth: true
        spacing: 8
        Text {
            Layout.preferredWidth: 150
            text: parent.label
            color: Theme.textDim
            font.pixelSize: Theme.fontSmall
        }
        Text {
            Layout.fillWidth: true
            text: parent.value
            color: Theme.text
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WrapAnywhere
        }
    }

    ColumnLayout {
        id: content
        width: root.width - 12
        spacing: Theme.gap

        Caption {
            text: qsTr("Lyne Admin garde les services de votre organisation et les partage entre ses postes. Ce poste n'en a pas besoin pour projeter : sans réseau, il continue seul, et ce que vous publiez part dès que le serveur répond.")
        }

        Caption {
            objectName: "cloudUnavailable"
            visible: !Cloud.available
            color: Theme.error
            text: Cloud.unavailableReason
        }

        // === Poste non relié =================================================================
        ColumnLayout {
            Layout.fillWidth: true
            visible: !Cloud.linked
            spacing: Theme.gap

            Heading { text: qsTr("Relier ce poste à une organisation") }

            Caption {
                text: qsTr("Connectez-vous avec un compte administrateur ou propriétaire de l'organisation. Le mot de passe sert seulement à inscrire ce poste : il n'est ni gardé ni journalisé. Le poste reçoit ensuite sa propre clé, gardée ici (%1) et jamais envoyée ; le serveur n'en connaît que la partie publique.").arg(Cloud.keyLocation)
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: !Cloud.signedIn
                spacing: 6

                LField {
                    id: serverField
                    objectName: "cloudServerField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Adresse du serveur, par exemple https://admin.mon-eglise.org")
                    enabled: Cloud.available && !Cloud.signingIn
                }
                LField {
                    id: emailField
                    objectName: "cloudEmailField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Adresse e-mail du compte")
                    enabled: Cloud.available && !Cloud.signingIn
                    inputMethodHints: Qt.ImhEmailCharactersOnly | Qt.ImhNoAutoUppercase
                }
                LField {
                    id: passwordField
                    objectName: "cloudPasswordField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Mot de passe")
                    echoMode: TextInput.Password
                    enabled: Cloud.available && !Cloud.signingIn
                    onAccepted: signInButton.clicked()
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    LButton {
                        id: signInButton
                        objectName: "cloudSignInButton"
                        text: Cloud.signingIn ? qsTr("Connexion…") : qsTr("Se connecter")
                        primary: true
                        enabled: Cloud.available && !Cloud.signingIn
                        disabledReason: Cloud.available ? qsTr("Connexion en cours") : Cloud.unavailableReason
                        onClicked: {
                            root.message = ""
                            Cloud.signIn(serverField.text, emailField.text, passwordField.text)
                            passwordField.text = ""   // ne reste pas affiché ni en mémoire de l'écran
                        }
                    }
                    Caption {
                        text: qsTr("Seul HTTPS est accepté (sauf vers ce poste lui-même).")
                    }
                }
            }

            // Connecté : choisir l'organisation et nommer le poste.
            ColumnLayout {
                Layout.fillWidth: true
                visible: Cloud.signedIn
                spacing: 6

                Caption {
                    color: Theme.text
                    text: qsTr("Connecté. Choisissez l'organisation à laquelle relier ce poste :")
                }

                Repeater {
                    model: Cloud.organizations
                    delegate: LButton {
                        required property var modelData
                        Layout.fillWidth: true
                        text: modelData.canEnroll ? modelData.name : qsTr("%1 — rôle insuffisant").arg(modelData.name)
                        active: root.chosenOrganization === modelData.organizationId
                        enabled: modelData.canEnroll
                        disabledReason: qsTr("Il faut être administrateur ou propriétaire de cette organisation pour y inscrire un poste")
                        onClicked: root.chosenOrganization = modelData.organizationId
                    }
                }

                LField {
                    id: stationField
                    objectName: "cloudStationField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Nom de ce poste, par exemple « Régie principale »")
                    enabled: !Cloud.signingIn
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    LButton {
                        objectName: "cloudEnrollButton"
                        text: Cloud.signingIn ? qsTr("Inscription…") : qsTr("Inscrire ce poste")
                        primary: true
                        enabled: !Cloud.signingIn && root.chosenOrganization.length > 0 && stationField.text.trim().length > 0
                        disabledReason: Cloud.signingIn ? qsTr("Inscription en cours")
                                                        : qsTr("Choisissez une organisation et donnez un nom au poste")
                        onClicked: Cloud.enroll(root.chosenOrganization, stationField.text)
                    }
                    LButton {
                        text: qsTr("Annuler")
                        enabled: !Cloud.signingIn
                        disabledReason: qsTr("Inscription en cours")
                        onClicked: {
                            root.chosenOrganization = ""
                            Cloud.cancelSignIn()
                        }
                    }
                }
            }

            Caption {
                objectName: "cloudEnrollError"
                visible: Cloud.enrollError.length > 0
                color: Theme.error
                text: Cloud.enrollError
            }
        }

        // === Poste relié ======================================================================
        ColumnLayout {
            Layout.fillWidth: true
            visible: Cloud.linked
            spacing: Theme.gap

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Rectangle {
                    width: 10
                    height: 10
                    radius: 5
                    color: Cloud.status === "idle" ? Theme.ok
                         : (Cloud.status === "syncing" ? Theme.selection
                         : (Cloud.status === "offline" ? Theme.warn : Theme.error))
                }
                Text {
                    objectName: "cloudStatusText"
                    Layout.fillWidth: true
                    text: Cloud.statusText
                    color: Theme.text
                    font.pixelSize: Theme.fontBase
                    wrapMode: Text.WordWrap
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: facts.implicitHeight + 20
                radius: Theme.radius
                color: Theme.panelAlt
                border.width: 1
                border.color: Theme.border

                ColumnLayout {
                    id: facts
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 4

                    Fact { label: qsTr("Serveur"); value: Cloud.serverUrl }
                    Fact { label: qsTr("Organisation"); value: Cloud.organizationName }
                    Fact { label: qsTr("Nom de ce poste"); value: Cloud.installationName }
                    Fact {
                        label: qsTr("Empreinte de la clé")
                        value: qsTr("%1… — gardée ici : %2").arg(Cloud.keyFingerprint).arg(Cloud.keyLocation)
                    }
                    Fact { label: qsTr("Dernière synchronisation"); value: Cloud.lastSyncText }
                }
            }

            Flow {
                Layout.fillWidth: true
                spacing: 6
                visible: !root.confirmUnlink

                LButton {
                    objectName: "cloudSyncButton"
                    text: qsTr("Synchroniser maintenant")
                    enabled: Cloud.status !== "revoked" && !Cloud.busy
                    disabledReason: Cloud.busy ? qsTr("Synchronisation en cours")
                                               : qsTr("Ce poste a été révoqué : il ne se synchronise plus")
                    onClicked: {
                        root.message = ""
                        Cloud.syncNow()
                    }
                }
                LButton {
                    text: qsTr("Délier ce poste…")
                    accent: Theme.error
                    enabled: !Cloud.busy
                    disabledReason: qsTr("Synchronisation en cours")
                    onClicked: root.confirmUnlink = true
                }
            }

            RowLayout {
                Layout.fillWidth: true
                visible: root.confirmUnlink
                spacing: 6

                Caption {
                    color: Theme.warn
                    text: Cloud.pendingCount > 0
                          ? qsTr("Délier détruit la clé de ce poste et abandonne %n publication(s) en attente. Vos services restent sur ce poste.", "", Cloud.pendingCount)
                          : qsTr("Délier détruit la clé de ce poste. Vos services restent sur ce poste. Il faudra l'inscrire de nouveau pour synchroniser.")
                }
                LButton {
                    text: qsTr("Délier")
                    primary: true
                    accent: Theme.error
                    onClicked: {
                        root.confirmUnlink = false
                        root.report(Cloud.unlink())
                    }
                }
                LButton {
                    text: qsTr("Annuler")
                    onClicked: root.confirmUnlink = false
                }
            }

            Heading { text: qsTr("Services") }

            Caption {
                text: qsTr("Publier est un geste de votre part : rien ne part tout seul. Un service reçu d'un autre poste s'ajoute à votre bibliothèque ; s'il concerne le service ouvert, il attend votre accord. Les fichiers médias qu'un service cite voyagent avec lui ; un média reçu passe le même test de lecture qu'à l'import avant d'entrer dans la bibliothèque.")
            }

            Caption {
                visible: Cloud.services.length === 0
                text: qsTr("Aucun service sur ce poste pour l'instant.")
            }

            Repeater {
                model: Cloud.services
                delegate: Rectangle {
                    id: row
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: rowContent.implicitHeight + 16
                    radius: Theme.radius
                    color: Theme.panelAlt
                    border.width: 1
                    border.color: row.modelData.state === "conflict" || row.modelData.state === "rejected" ? Theme.error : Theme.border

                    ColumnLayout {
                        id: rowContent
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 4

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1
                                FullText {
                                    Layout.fillWidth: true
                                    text: row.modelData.open ? qsTr("%1 (ouvert)").arg(row.modelData.name) : row.modelData.name
                                    color: Theme.text
                                    font.pixelSize: Theme.fontBase
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                }
                                FullText {
                                    Layout.fillWidth: true
                                    text: row.modelData.date.length > 0 ? qsTr("%1 · %2").arg(row.modelData.date).arg(row.modelData.stateLabel)
                                                                        : row.modelData.stateLabel
                                    color: root.stateColor(row.modelData.state)
                                    font.pixelSize: Theme.fontSmall
                                    elide: Text.ElideRight
                                }
                            }

                            LButton {
                                visible: row.modelData.state !== "conflict" && row.modelData.state !== "update"
                                         && row.modelData.state !== "rejected"
                                text: qsTr("Publier")
                                enabled: row.modelData.canPublish
                                disabledReason: row.modelData.publishHint
                                onClicked: root.report(Cloud.publish(row.modelData.serviceId))
                            }
                            LButton {
                                visible: row.modelData.state === "update"
                                text: qsTr("Appliquer la révision %1").arg(row.modelData.remoteRevision)
                                primary: true
                                enabled: row.modelData.canApply
                                disabledReason: qsTr("Ce service est à l'antenne : appliquez la révision après le direct")
                                onClicked: root.report(Cloud.applyUpdate(row.modelData.serviceId))
                            }
                            LButton {
                                visible: row.modelData.state === "rejected"
                                text: qsTr("Réessayer")
                                onClicked: root.report(Cloud.publish(row.modelData.serviceId))
                            }
                            LButton {
                                visible: row.modelData.state === "rejected"
                                text: qsTr("J'ai compris")
                                hint: qsTr("Efface ce refus ; le service reste sur ce poste")
                                onClicked: root.report(Cloud.dismissRejection(row.modelData.serviceId))
                            }
                        }

                        Caption {
                            visible: row.modelData.detail.length > 0
                            text: row.modelData.detail
                            color: row.modelData.state === "rejected" ? Theme.error : Theme.textDim
                        }

                        // Les fichiers médias voyagent avec le service : ce qui manque encore est dit ici.
                        Caption {
                            visible: row.modelData.mediaNote.length > 0
                            text: row.modelData.mediaNote
                            color: row.modelData.mediaWarning ? Theme.warn : Theme.textDim
                        }

                        // Conflit : les deux issues, et ce que chacune fait.
                        ColumnLayout {
                            Layout.fillWidth: true
                            visible: row.modelData.state === "conflict"
                            spacing: 4

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                LButton {
                                    text: qsTr("Garder ma version")
                                    enabled: row.modelData.canResolve && row.modelData.remoteRevision > 0
                                    disabledReason: row.modelData.canResolve
                                                    ? qsTr("La révision du serveur n'est pas encore connue : synchronisez d'abord")
                                                    : qsTr("Ce poste a été révoqué : il ne peut plus publier")
                                    onClicked: root.report(Cloud.keepMine(row.modelData.serviceId))
                                }
                                LButton {
                                    text: qsTr("Prendre celle du serveur")
                                    enabled: row.modelData.hasRemoteContent && row.modelData.canReplace
                                    disabledReason: row.modelData.canReplace
                                                    ? qsTr("Le contenu de la révision du serveur n'est pas encore arrivé : synchronisez d'abord")
                                                    : qsTr("Ce service est à l'antenne : choisissez après le direct")
                                    onClicked: root.report(Cloud.takeTheirs(row.modelData.serviceId))
                                }
                            }
                            Caption {
                                text: qsTr("« Garder ma version » la publie au-dessus de la révision %1 du serveur, qui reste dans l'historique. « Prendre celle du serveur » met d'abord votre version de côté, dans un service à part.").arg(row.modelData.remoteRevision)
                            }
                        }
                    }
                }
            }
        }

        Caption {
            objectName: "cloudMessage"
            visible: root.message.length > 0
            color: root.messageIsError ? Theme.error : Theme.ok
            text: root.message
        }

        Item { Layout.preferredHeight: 4 }
    }
}
