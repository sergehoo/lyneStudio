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
                text: qsTr("Console audio — non prise en charge\n\nAucun adaptateur de console n'existe : Lyne Studio ne commande ni ne lit aucune console. Un adaptateur ne sera annoncé qu'après avoir été écrit pour un modèle précis et essayé sur le matériel réel.\n\nLe volume des médias lus par Lyne se règle depuis la barre de commande (« Média au programme ») ; il reste distinct du mixage de la console.")
                color: Theme.textDim
                font.pixelSize: Theme.fontBase
                wrapMode: Text.WordWrap
                lineHeight: 1.25
            }

            Text {
                text: qsTr("Caméras et commutateurs vidéo — non pris en charge\n\nAucun adaptateur de caméra ni de commutateur n'existe : Lyne Studio ne pilote aucune caméra et ne commute aucune source. Un adaptateur (ONVIF, VISCA sur IP, NDI ou interface constructeur) ne sera annoncé qu'après avoir été écrit pour un modèle précis et essayé sur le matériel réel.")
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
