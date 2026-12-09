import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Fenêtre de régie de la preuve technique (Phase 0). Ce n'est pas encore
// l'interface définitive de Lyne Studio : elle expose, avec de vraies
// actions, chaque brique que le MVP assemblera.
ApplicationWindow {
    id: window

    width: 1400
    height: 880
    minimumWidth: 1120
    minimumHeight: 720
    visible: true
    color: Theme.bg
    title: qsTr("Lyne Studio — preuve technique (Phase 0)")

    // --- Raccourcis de régie (valables dans toute l'application) -----------
    Shortcut {
        sequences: ["Right", "PgDown"]
        context: Qt.ApplicationShortcut
        onActivated: LiveState.next()
    }

    Shortcut {
        sequences: ["Left", "PgUp"]
        context: Qt.ApplicationShortcut
        onActivated: LiveState.previous()
    }

    Shortcut {
        sequence: "F12"
        context: Qt.ApplicationShortcut
        onActivated: LiveState.toggleBlack()
    }

    Shortcut {
        sequence: "F9"
        context: Qt.ApplicationShortcut
        onActivated: LiveState.toggleSafety()
    }

    menuBar: MenuBar {
        Menu {
            title: qsTr("Présentation")

            MenuItem { text: qsTr("Diapositive précédente  (←)"); enabled: LiveState.hasPrevious; onTriggered: LiveState.previous() }
            MenuItem { text: qsTr("Diapositive suivante  (→)"); enabled: LiveState.hasNext; onTriggered: LiveState.next() }
            MenuSeparator { }
            MenuItem { text: qsTr("Écran noir  (F12)"); checkable: true; checked: LiveState.black; onTriggered: LiveState.toggleBlack() }
            MenuItem { text: qsTr("Diapositive de sécurité  (F9)"); checkable: true; checked: LiveState.safety; onTriggered: LiveState.toggleSafety() }
            MenuItem { text: qsTr("Effacer le calque texte"); checkable: true; checked: LiveState.textCleared; onTriggered: LiveState.setTextCleared(!LiveState.textCleared) }
            MenuSeparator { }
            MenuItem { text: qsTr("Arrêter le média"); enabled: MediaEngine.state !== "stopped"; onTriggered: MediaEngine.stop() }
        }

        Menu {
            title: qsTr("Affichage")

            MenuItem { text: qsTr("Identifier les écrans"); onTriggered: OutputController.identifyScreens() }
            MenuItem {
                text: qsTr("Fermer la sortie")
                enabled: OutputController.active || OutputController.targetLost
                onTriggered: OutputController.close()
            }
        }

        Menu {
            title: qsTr("Aide")

            MenuItem { text: qsTr("Raccourcis"); onTriggered: shortcutsDialog.open() }
            MenuItem { text: qsTr("À propos de Lyne Studio"); onTriggered: aboutDialog.open() }
        }
    }

    Dialog {
        id: shortcutsDialog
        anchors.centerIn: parent
        modal: true
        title: qsTr("Raccourcis")
        standardButtons: Dialog.Close
        width: 420

        Text {
            width: parent.width
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.fontBase
            lineHeight: 1.3
            text: qsTr("F12 — écran noir immédiat ; réappuyer restaure le contenu\nF9 — diapositive de sécurité\nFlèche droite / Page suivante — diapositive suivante\nFlèche gauche / Page précédente — diapositive précédente\nÉchap — ferme la sortie quand elle recouvre l'écran de régie")
        }
    }

    Dialog {
        id: aboutDialog
        anchors.centerIn: parent
        modal: true
        title: qsTr("À propos de Lyne Studio")
        standardButtons: Dialog.Close
        width: 460

        Text {
            width: parent.width
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.fontBase
            lineHeight: 1.3
            text: qsTr("Lyne Studio %1 — preuve technique (Phase 0)\nQt %2 · %3\n\nCette version vérifie les briques de base : écrans, sortie plein écran, lecture vidéo, ports série, contrôle local et connexion OBS. Ce n'est pas encore la régie complète.")
                      .arg(AppInfo.version).arg(AppInfo.qtVersion).arg(AppInfo.system)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.gap
        spacing: Theme.gap

        // --- Barre supérieure -------------------------------------------------
        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            Text {
                text: qsTr("Lyne Studio")
                color: Theme.text
                font.pixelSize: 20
                font.weight: Font.Bold
            }

            Rectangle {
                radius: 4
                color: Theme.panelAlt
                border.width: 1
                border.color: Theme.border
                implicitHeight: 22
                implicitWidth: phaseText.implicitWidth + 16

                Text {
                    id: phaseText
                    anchors.centerIn: parent
                    text: qsTr("Phase 0 · preuve technique")
                    color: Theme.textDim
                    font.pixelSize: Theme.fontSmall
                }
            }

            Item { Layout.fillWidth: true }

            Repeater {
                model: [
                    {
                        label: OutputController.active ? qsTr("Sortie : %1").arg(OutputController.targetScreenName)
                               : (OutputController.targetLost ? qsTr("Sortie : écran perdu") : qsTr("Sortie fermée")),
                        color: OutputController.active ? Theme.live : (OutputController.targetLost ? Theme.warn : Theme.textDim)
                    },
                    {
                        label: ControlServer.listening
                               ? (ControlServer.lanEnabled ? qsTr("Réseau local actif") : qsTr("Contrôle : ce poste"))
                               : qsTr("Hors ligne"),
                        color: ControlServer.listening ? Theme.ok : Theme.textDim
                    },
                    {
                        label: ObsAdapter.connected ? qsTr("OBS connecté") : (ObsAdapter.connection === "failed" ? qsTr("OBS : échec") : qsTr("OBS non connecté")),
                        color: ObsAdapter.connected ? Theme.ok : (ObsAdapter.connection === "failed" ? Theme.error : Theme.textDim)
                    }
                ]

                Row {
                    required property var modelData
                    spacing: 6

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 9
                        height: 9
                        radius: 4.5
                        color: parent.modelData.color
                    }

                    Text {
                        text: parent.modelData.label
                        color: Theme.text
                        font.pixelSize: Theme.fontSmall
                    }
                }
            }
        }

        // --- Alerte écran perdu -------------------------------------------------
        Rectangle {
            Layout.fillWidth: true
            visible: OutputController.targetLost
            implicitHeight: lostText.implicitHeight + 16
            radius: Theme.radius
            color: Qt.rgba(Theme.warn.r, Theme.warn.g, Theme.warn.b, 0.18)
            border.width: 1
            border.color: Theme.warn

            Text {
                id: lostText
                anchors.fill: parent
                anchors.margins: 8
                wrapMode: Text.WordWrap
                color: Theme.warn
                font.pixelSize: Theme.fontBase
                font.weight: Font.DemiBold
                text: qsTr("Écran de sortie « %1 » déconnecté. Le direct et le déroulé sont conservés ; la sortie reprendra dès que l'écran sera rebranché.")
                          .arg(OutputController.targetScreenName)
            }
        }

        // --- Zone de travail ----------------------------------------------------
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Theme.gap

            ScreensPanel {
                Layout.preferredWidth: 330
                Layout.fillHeight: true
            }

            LivePanel {
                Layout.fillWidth: true
                Layout.fillHeight: true
            }

            Panel {
                Layout.preferredWidth: 400
                Layout.fillHeight: true

                ColumnLayout {
                    anchors.fill: parent
                    spacing: Theme.gap

                    TabBar {
                        id: tabs
                        objectName: "sideTabs"
                        Layout.fillWidth: true
                        background: Rectangle { color: "transparent" }

                        Repeater {
                            model: [qsTr("Média"), qsTr("Ports série"), qsTr("Contrôle"), qsTr("OBS")]

                            TabButton {
                                id: tab
                                required property string modelData
                                text: modelData
                                font.pixelSize: Theme.fontBase

                                contentItem: Text {
                                    text: tab.text
                                    font: tab.font
                                    color: tab.checked ? Theme.text : Theme.textDim
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                    elide: Text.ElideRight
                                }

                                background: Rectangle {
                                    implicitHeight: 30
                                    color: tab.checked ? Theme.panelAlt : "transparent"
                                    radius: Theme.radius

                                    Rectangle {
                                        anchors.bottom: parent.bottom
                                        width: parent.width
                                        height: 2
                                        color: tab.checked ? Theme.selection : "transparent"
                                    }
                                }
                            }
                        }
                    }

                    StackLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        currentIndex: tabs.currentIndex

                        MediaPanel { }
                        DevicesPanel { }
                        ControlPanel { }
                        ObsPanel { }
                    }
                }
            }
        }

        JournalPanel {
            Layout.fillWidth: true
            Layout.preferredHeight: 170
        }

        // --- Barre d'état ---------------------------------------------------------
        Text {
            Layout.fillWidth: true
            elide: Text.ElideRight
            color: Theme.textDim
            font.pixelSize: Theme.fontSmall
            text: qsTr("Écrans : %1  ·  %2  ·  Média : %3  ·  Télécommandes : %4  ·  Ports série : %5")
                      .arg(ScreenManager.count)
                      .arg(OutputController.statusText)
                      .arg(MediaEngine.sourceName.length > 0 ? MediaEngine.sourceName : qsTr("aucun"))
                      .arg(ControlServer.sessionCount)
                      .arg(SerialPorts.count)
        }
    }
}
