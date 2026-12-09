import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Écrans détectés et ouverture de la sortie Assemblée.
Panel {
    id: root

    title: qsTr("Écrans et sortie")
    badge: qsTr("%n écran(s)", "", ScreenManager.count)

    property string selectedId: ScreenManager.primaryId()
    readonly property string selectedMode: modeBox.currentValue
    readonly property bool selectionValid: ScreenManager.count > 0 && ScreenManager.nameOf(selectedId).length > 0
    readonly property bool willCover: selectionValid
                                      && OutputController.wouldCoverControlScreen(selectedId, selectedMode)

    // Mode proposé par défaut : sans bordure sur un écran dédié, fenêtre de
    // test quand l'écran choisi est celui de la régie.
    function suggestMode() {
        if (!selectionValid)
            return
        modeBox.currentIndex = OutputController.wouldCoverControlScreen(selectedId, "borderless") ? 0 : 1
    }

    onSelectedIdChanged: suggestMode()
    Component.onCompleted: Qt.callLater(suggestMode)

    // Si l'écran sélectionné disparaît, on retombe sur l'écran principal.
    Connections {
        target: ScreenManager
        function onCountChanged() {
            if (ScreenManager.nameOf(root.selectedId).length === 0)
                root.selectedId = ScreenManager.primaryId()
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.gap

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 90
            clip: true
            spacing: 6
            model: ScreenManager

            delegate: Rectangle {
                id: row

                required property int index
                required property string screenId
                required property string name
                required property string details
                required property string resolution
                required property string position
                required property bool primary

                readonly property bool selected: root.selectedId === screenId
                readonly property bool isTarget: OutputController.active && OutputController.targetScreenId === screenId

                width: list.width
                height: rowLayout.implicitHeight + 16
                radius: Theme.radius
                color: selected ? Qt.rgba(Theme.selection.r, Theme.selection.g, Theme.selection.b, 0.18) : Theme.panelAlt
                border.width: isTarget ? 2 : 1
                border.color: isTarget ? Theme.live : (selected ? Theme.selection : Theme.border)

                RowLayout {
                    id: rowLayout
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 10

                    Rectangle {
                        Layout.preferredWidth: 30
                        Layout.preferredHeight: 30
                        radius: 15
                        color: Theme.field
                        border.width: 1
                        border.color: Theme.border

                        Text {
                            anchors.centerIn: parent
                            text: row.index + 1
                            color: Theme.text
                            font.pixelSize: 14
                            font.weight: Font.Bold
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Text {
                            Layout.fillWidth: true
                            text: row.name + (row.primary ? qsTr("  ·  principal") : "")
                            color: Theme.text
                            font.pixelSize: Theme.fontBase
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }

                        Text {
                            Layout.fillWidth: true
                            text: row.resolution + qsTr(" · position ") + row.position
                            color: Theme.textDim
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.WordWrap
                        }

                        Text {
                            Layout.fillWidth: true
                            visible: row.details.length > 0
                            text: row.details
                            color: Theme.textDim
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideRight
                        }
                    }

                    Text {
                        visible: row.isTarget
                        text: qsTr("EN DIRECT")
                        color: Theme.live
                        font.pixelSize: Theme.fontSmall
                        font.weight: Font.Bold
                    }
                }

                TapHandler {
                    onTapped: root.selectedId = row.screenId
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                text: qsTr("Mode")
                color: Theme.textDim
                font.pixelSize: Theme.fontBase
            }

            LComboBox {
                id: modeBox
                objectName: "outputModeBox"
                Layout.fillWidth: true
                textRole: "label"
                valueRole: "key"
                model: [
                    { key: "windowed", label: qsTr("Fenêtre de test") },
                    { key: "borderless", label: qsTr("Plein écran sans bordure (recommandé)") },
                    { key: "native", label: qsTr("Plein écran système (déconseillé)") }
                ]
            }
        }

        Text {
            Layout.fillWidth: true
            visible: root.willCover
            text: qsTr("Cet écran est celui de la régie : la sortie le recouvrira entièrement. Échap la referme.")
            color: Theme.warn
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }

        Text {
            Layout.fillWidth: true
            visible: root.selectedMode === "native"
            text: qsTr("Le plein écran système laisse macOS choisir l'écran : il s'est trompé d'écran lors des essais. Lyne referme la sortie si cela se produit.")
            color: Theme.warn
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            LButton {
                text: qsTr("Identifier")
                hint: qsTr("Affiche un numéro sur chaque écran pendant 3 secondes")
                enabled: ScreenManager.count > 0
                disabledReason: qsTr("Aucun écran détecté")
                onClicked: OutputController.identifyScreens()
            }

            LButton {
                Layout.fillWidth: true
                text: OutputController.active ? qsTr("Déplacer la sortie ici") : qsTr("Ouvrir la sortie")
                primary: true
                accent: Theme.live
                enabled: root.selectionValid
                disabledReason: qsTr("Sélectionnez un écran")
                onClicked: OutputController.open(root.selectedId, root.selectedMode)
            }

            LButton {
                text: qsTr("Fermer")
                enabled: OutputController.active || OutputController.targetLost
                disabledReason: qsTr("Aucune sortie ouverte")
                onClicked: OutputController.close()
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: statusText.implicitHeight + 14
            radius: Theme.radius
            readonly property bool failed: OutputController.lastError.length > 0 && !OutputController.active

            color: OutputController.targetLost ? Qt.rgba(Theme.warn.r, Theme.warn.g, Theme.warn.b, 0.16) : Theme.field
            border.width: 1
            border.color: failed ? Theme.error
                                 : (OutputController.targetLost ? Theme.warn : (OutputController.active ? Theme.live : Theme.border))

            Text {
                id: statusText
                anchors.fill: parent
                anchors.margins: 7
                text: OutputController.statusText
                color: parent.failed ? Theme.error : (OutputController.targetLost ? Theme.warn : Theme.text)
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.WordWrap
                verticalAlignment: Text.AlignVCenter
            }
        }
    }
}
