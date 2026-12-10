import QtQuick
import QtQuick.Layouts
import Lyne.Backend

// Régie audiovisuelle : périphériques détectés et connexion OBS. Les
// consoles audio et les caméras n'ont pas encore d'adaptateur : c'est dit,
// pas simulé.
LDialog {
    id: root

    title: qsTr("Régie audiovisuelle")
    width: Math.min(620, parent ? parent.width - 60 : 620)
    height: Math.min(680, parent ? parent.height - 60 : 680)

    property int tab: 0

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            Repeater {
                model: [qsTr("Périphériques"), qsTr("Diffusion (OBS)"), qsTr("Audio"), qsTr("Caméras")]

                LButton {
                    required property int index
                    required property string modelData
                    text: modelData
                    active: root.tab === index
                    onClicked: root.tab = index
                }
            }

            Item { Layout.fillWidth: true }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: root.tab

            DevicesPanel { }
            ObsPanel { }

            Text {
                text: qsTr("Console audio\n\nAucun adaptateur de console n'existe encore. Il sera écrit en Phase 2 pour le modèle pilote que vous aurez choisi, puis essayé sur le matériel réel avant d'être annoncé comme pris en charge.\n\nLe volume des médias lus par Lyne se règle déjà depuis la barre de commande ; il reste distinct du mixage de la console.")
                color: Theme.textDim
                font.pixelSize: Theme.fontBase
                wrapMode: Text.WordWrap
                lineHeight: 1.25
            }

            Text {
                text: qsTr("Caméras et commutateurs vidéo\n\nAucun adaptateur de caméra ni de commutateur n'existe encore. Il sera écrit en Phase 2 (ONVIF, VISCA sur IP, NDI ou interface constructeur selon le modèle pilote retenu), puis essayé sur le matériel réel.")
                color: Theme.textDim
                font.pixelSize: Theme.fontBase
                wrapMode: Text.WordWrap
                lineHeight: 1.25
            }
        }
    }

    actions: [
        LButton {
            text: qsTr("Fermer")
            onClicked: root.close()
        }
    ]
}
