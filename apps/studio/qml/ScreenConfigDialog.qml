import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Configuration des écrans : fonction de chaque écran, identification,
// mire de test, réglages du retour scène. Rien ne change à l'antenne avant
// « Appliquer ».
LDialog {
    id: root

    title: qsTr("Configuration des écrans")
    width: Math.min(820, parent ? parent.width - 60 : 820)
    height: Math.min(660, parent ? parent.height - 60 : 660)
    note: ScreenConfig.lastMessage

    // Fermer sans appliquer abandonne les changements en attente.
    onClosed: ScreenConfig.cancel()

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                Layout.fillWidth: true
                text: qsTr("En service — %1").arg(ScreenConfig.summary)
                color: Theme.text
                font.pixelSize: Theme.fontBase
                wrapMode: Text.WordWrap
            }

            LButton {
                text: qsTr("Identifier")
                hint: qsTr("Affiche un numéro sur chaque écran pendant 3 secondes")
                onClicked: ScreenConfig.identify()
            }
        }

        ListView {
            id: list
            objectName: "screenConfigList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 120
            clip: true
            spacing: 8
            model: ScreenConfig.screens
            ScrollBar.vertical: ScrollBar { }

            delegate: Rectangle {
                id: row

                required property string screenId
                required property int number
                required property string name
                required property string details
                required property string resolution
                required property string position
                required property bool primary
                required property string role
                required property string appliedRole
                required property bool isControl
                required property bool testing

                width: list.width - 10
                height: rowLayout.implicitHeight + 18
                radius: Theme.radius
                color: Theme.panelAlt
                border.width: role !== appliedRole ? 2 : 1
                border.color: role !== appliedRole ? Theme.preview : Theme.border

                RowLayout {
                    id: rowLayout
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.margins: 10
                    spacing: 12

                    Rectangle {
                        Layout.preferredWidth: 34
                        Layout.preferredHeight: 34
                        radius: 17
                        color: Theme.field
                        border.width: 1
                        border.color: Theme.border

                        Text {
                            anchors.centerIn: parent
                            text: row.number
                            color: Theme.text
                            font.pixelSize: 15
                            font.weight: Font.Bold
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        FullText {
                            Layout.fillWidth: true
                            text: row.name + (row.primary ? qsTr("  ·  principal") : "") + (row.isControl ? qsTr("  ·  écran de la régie") : "")
                            color: Theme.text
                            font.pixelSize: Theme.fontBase
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }

                        Text {
                            Layout.fillWidth: true
                            text: row.resolution + qsTr(" · position ") + row.position + (row.details.length > 0 ? " · " + row.details : "")
                            color: Theme.textDim
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.WordWrap
                        }

                        Text {
                            Layout.fillWidth: true
                            visible: row.isControl && row.role !== "none"
                            text: qsTr("Sur l'écran de la régie, la sortie s'ouvre en fenêtre pour ne pas recouvrir le poste de travail.")
                            color: Theme.warn
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.WordWrap
                        }
                    }

                    Repeater {
                        model: [
                            { key: "none", label: qsTr("Aucune"), color: Theme.selection },
                            { key: "audience", label: qsTr("Assemblée"), color: Theme.live },
                            { key: "stage", label: qsTr("Retour scène"), color: Theme.ok }
                        ]

                        LButton {
                            required property var modelData
                            text: modelData.label
                            accent: modelData.color
                            active: row.role === modelData.key
                            onClicked: ScreenConfig.setRole(row.screenId, modelData.key)
                        }
                    }

                    LButton {
                        text: row.testing ? qsTr("Arrêter") : qsTr("Tester")
                        hint: qsTr("Affiche la mire de test sur cet écran pendant 5 secondes")
                        active: row.testing
                        accent: Theme.preview
                        onClicked: row.testing ? ScreenConfig.stopTest() : ScreenConfig.test(row.screenId)
                    }
                }
            }
        }

        // --- Retour scène ---------------------------------------------------------
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.border }

        Text {
            text: qsTr("Retour scène")
            color: Theme.text
            font.pixelSize: Theme.fontBase
            font.weight: Font.DemiBold
        }

        Flow {
            Layout.fillWidth: true
            spacing: 14

            LCheck { text: qsTr("Miroir de l'Assemblée"); checked: StageDisplay.mirror; onToggled: StageDisplay.mirror = checked }
            LCheck { text: qsTr("Diapositive en cours"); enabled: !StageDisplay.mirror; checked: StageDisplay.showCurrent; onToggled: StageDisplay.showCurrent = checked }
            LCheck { text: qsTr("Suivante"); enabled: !StageDisplay.mirror; checked: StageDisplay.showNext; onToggled: StageDisplay.showNext = checked }
            LCheck { text: qsTr("Notes"); enabled: !StageDisplay.mirror; checked: StageDisplay.showNotes; onToggled: StageDisplay.showNotes = checked }
            LCheck { text: qsTr("Horloge"); enabled: !StageDisplay.mirror; checked: StageDisplay.showClock; onToggled: StageDisplay.showClock = checked }
            LCheck { text: qsTr("Minuterie"); enabled: !StageDisplay.mirror; checked: StageDisplay.showTimer; onToggled: StageDisplay.showTimer = checked }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            LField {
                id: messageField
                Layout.fillWidth: true
                placeholderText: qsTr("Message privé pour la scène (ex. : « Encore 5 minutes »)")
                onAccepted: StageDisplay.message = text
            }

            LButton {
                text: qsTr("Afficher")
                enabled: messageField.text.trim().length > 0
                disabledReason: qsTr("Saisissez un message")
                onClicked: StageDisplay.message = messageField.text
            }

            LButton {
                text: qsTr("Retirer")
                enabled: StageDisplay.message.length > 0
                disabledReason: qsTr("Aucun message affiché")
                onClicked: {
                    StageDisplay.message = ""
                    messageField.text = ""
                }
            }
        }
    }

    actions: [
        LButton {
            text: qsTr("Restaurer la configuration précédente")
            enabled: ScreenConfig.hasPrevious
            disabledReason: qsTr("Aucune configuration précédente différente")
            onClicked: ScreenConfig.restorePrevious()
        },
        LButton {
            text: qsTr("Annuler")
            hint: qsTr("Abandonner les changements non appliqués")
            enabled: ScreenConfig.dirty
            disabledReason: qsTr("Aucun changement en attente")
            onClicked: ScreenConfig.cancel()
        },
        LButton {
            text: qsTr("Appliquer")
            primary: ScreenConfig.dirty
            accent: Theme.live
            enabled: ScreenConfig.dirty
            disabledReason: qsTr("Aucun changement en attente")
            onClicked: ScreenConfig.apply()
        },
        LButton {
            text: qsTr("Fermer")
            onClicked: root.close()
        }
    ]
}
