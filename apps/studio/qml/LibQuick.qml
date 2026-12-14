import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Annonces et comptes à rebours : création directe dans le déroulé.
Item {
    id: root

    ScrollView {
        id: scroll
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth

        ColumnLayout {
            width: scroll.availableWidth
            spacing: 8

            // Bande défilante : des messages en continu par-dessus le programme, réglés ici.
            LButton {
                objectName: "tickerEditorButton"
                Layout.fillWidth: true
                text: Live.ticker.shown === true ? qsTr("Bande défilante… (à l'antenne)") : qsTr("Bande défilante…")
                active: Live.ticker.shown === true
                accent: Theme.live
                hint: qsTr("Messages qui défilent par-dessus le programme, indépendants des diapositives : texte, vitesse, place, couleurs")
                onClicked: tickerEditor.opened ? tickerEditor.close() : tickerEditor.open()
            }
            TickerEditor { id: tickerEditor }

            Text {
                Layout.fillWidth: true
                text: qsTr("Annonce")
                color: Theme.text
                font.pixelSize: Theme.fontBase
                font.weight: Font.DemiBold
            }

            LField {
                id: announcementTitle
                Layout.fillWidth: true
                placeholderText: qsTr("Titre de l'annonce")
            }

            LTextArea {
                id: announcementBody
                Layout.fillWidth: true
                implicitHeight: 96
                placeholderText: qsTr("Texte de l'annonce")
            }

            LButton {
                Layout.fillWidth: true
                text: qsTr("Ajouter l'annonce au déroulé")
                primary: enabled
                enabled: Live.serviceOpen && (announcementTitle.text.trim().length > 0 || announcementBody.text.trim().length > 0)
                disabledReason: Live.serviceOpen ? qsTr("Saisissez un titre ou un texte") : qsTr("Ouvrez ou créez d'abord un service")
                onClicked: {
                    if (Studio.addAnnouncement(announcementTitle.text, announcementBody.text) >= 0) {
                        announcementTitle.text = ""
                        announcementBody.text = ""
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.border; Layout.topMargin: 6 }

            Text {
                Layout.fillWidth: true
                text: qsTr("Compte à rebours")
                color: Theme.text
                font.pixelSize: Theme.fontBase
                font.weight: Font.DemiBold
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                LField {
                    id: minutesField
                    Layout.preferredWidth: 64
                    text: "5"
                    validator: IntValidator { bottom: 0; top: 600 }
                    horizontalAlignment: TextInput.AlignRight
                }

                Text { text: qsTr("min"); color: Theme.textDim; font.pixelSize: Theme.fontBase }

                LField {
                    id: secondsField
                    Layout.preferredWidth: 56
                    text: "0"
                    validator: IntValidator { bottom: 0; top: 59 }
                    horizontalAlignment: TextInput.AlignRight
                }

                Text { text: qsTr("s"); color: Theme.textDim; font.pixelSize: Theme.fontBase }
                Item { Layout.fillWidth: true }
            }

            LField {
                id: countdownCaption
                Layout.fillWidth: true
                placeholderText: qsTr("Texte sous le décompte (facultatif)")
            }

            LButton {
                readonly property int total: (parseInt(minutesField.text) || 0) * 60 + (parseInt(secondsField.text) || 0)

                Layout.fillWidth: true
                text: qsTr("Ajouter le compte à rebours au déroulé")
                primary: enabled
                enabled: Live.serviceOpen && total > 0
                disabledReason: Live.serviceOpen ? qsTr("Indiquez une durée supérieure à zéro") : qsTr("Ouvrez ou créez d'abord un service")
                onClicked: Studio.addCountdown(total, countdownCaption.text)
            }

            Text {
                Layout.fillWidth: true
                text: qsTr("Le décompte démarre quand la diapositive passe au programme.")
                color: Theme.textDim
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.WordWrap
            }
        }
    }
}
