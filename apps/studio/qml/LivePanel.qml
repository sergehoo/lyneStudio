import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Aperçus EN DIRECT / SUIVANT, diapositives de démonstration et barre de
// commande directe.
Panel {
    id: root

    title: qsTr("Direct")
    badge: LiveState.black ? qsTr("NOIR") : (LiveState.safety ? qsTr("SÉCURITÉ") : "")
    badgeColor: Theme.live

    function contentLabel() {
        if (LiveState.black)
            return qsTr("Écran noir")
        if (LiveState.safety)
            return qsTr("Diapositive de sécurité")
        if (LiveState.contentMode === "pattern")
            return qsTr("Mire de test")
        if (LiveState.contentMode === "video")
            return MediaEngine.sourceName.length > 0 ? MediaEngine.sourceName : qsTr("Vidéo (aucun média)")
        return LiveState.textCleared ? qsTr("Texte effacé") : LiveState.slideTitle
    }

    // Lire LiveState.revision rend ces fonctions sensibles aux modifications
    // de texte, même quand l'index de diapositive ne change pas.
    function titleOf(index) {
        LiveState.revision
        return LiveState.titleAt(index)
    }

    function bodyOf(index) {
        LiveState.revision
        return LiveState.bodyAt(index)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.gap

        // --- Aperçus -------------------------------------------------------
        // Deux moniteurs 16:9 de même taille, aussi grands que la place le permet.
        Item {
            id: monitors

            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 150

            readonly property int headerHeight: 24
            readonly property real cellWidth: Math.max(80, Math.min((width - Theme.gap) / 2,
                                                                    (height - headerHeight) * 16 / 9))
            readonly property real cellHeight: cellWidth * 9 / 16

            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
                spacing: Theme.gap

                Repeater {
                    model: [
                        { live: true, label: qsTr("EN DIRECT"), color: Theme.live },
                        { live: false, label: qsTr("SUIVANT"), color: Theme.preview }
                    ]

                    Column {
                        id: monitor

                        required property var modelData

                        width: monitors.cellWidth
                        spacing: 4

                        Row {
                            width: parent.width
                            height: monitors.headerHeight - 4
                            spacing: 8

                            Rectangle {
                                id: tagBox
                                width: tag.implicitWidth + 14
                                height: parent.height
                                radius: 4
                                color: monitor.modelData.color

                                Text {
                                    id: tag
                                    anchors.centerIn: parent
                                    text: monitor.modelData.label
                                    color: monitor.modelData.live ? "white" : "#1a1200"
                                    font.pixelSize: Theme.fontSmall
                                    font.weight: Font.Bold
                                }
                            }

                            Text {
                                width: parent.width - tagBox.width - parent.spacing
                                anchors.verticalCenter: parent.verticalCenter
                                elide: Text.ElideRight
                                color: Theme.textDim
                                font.pixelSize: Theme.fontSmall
                                text: monitor.modelData.live
                                      ? (OutputController.active
                                         ? qsTr("%1 — %2").arg(OutputController.targetScreenName).arg(root.contentLabel())
                                         : (OutputController.targetLost
                                            ? qsTr("Écran déconnecté — %1").arg(root.contentLabel())
                                            : qsTr("Aucune sortie ouverte — %1").arg(root.contentLabel())))
                                      : (LiveState.hasNext ? LiveState.nextTitle : qsTr("Fin du déroulé"))
                            }
                        }

                        Rectangle {
                            width: monitors.cellWidth
                            height: monitors.cellHeight
                            color: "black"
                            border.width: 2
                            border.color: monitor.modelData.color

                            SlideSurface {
                                anchors.fill: parent
                                anchors.margins: 2

                                title: monitor.modelData.live ? LiveState.slideTitle : LiveState.nextTitle
                                body: monitor.modelData.live ? LiveState.slideBody : LiveState.nextBody
                                mode: monitor.modelData.live ? LiveState.contentMode : "slide"
                                black: monitor.modelData.live ? LiveState.black : !LiveState.hasNext
                                safety: monitor.modelData.live && LiveState.safety
                                textCleared: monitor.modelData.live && LiveState.textCleared
                                safetyTitle: LiveState.safetyTitle
                                safetyBody: LiveState.safetyBody
                                patternCaption: OutputController.targetScreenName
                                showVideo: monitor.modelData.live
                            }
                        }
                    }
                }
            }
        }

        // --- Diapositives --------------------------------------------------
        ListView {
            id: slides
            Layout.fillWidth: true
            Layout.preferredHeight: 62
            orientation: ListView.Horizontal
            spacing: 8
            clip: true
            model: LiveState.slideCount

            delegate: Rectangle {
                id: thumb

                required property int index

                readonly property bool isLive: LiveState.slideIndex === index && LiveState.contentMode === "slide"
                readonly property bool isNext: LiveState.slideIndex + 1 === index

                width: 150
                height: slides.height
                radius: Theme.radius
                color: Theme.panelAlt
                border.width: isLive || isNext ? 2 : 1
                border.color: isLive ? Theme.live : (isNext ? Theme.preview : Theme.border)

                Column {
                    anchors.fill: parent
                    anchors.margins: 7
                    spacing: 2

                    Text {
                        width: parent.width
                        text: (thumb.index + 1) + ". " + root.titleOf(thumb.index)
                        color: Theme.text
                        font.pixelSize: Theme.fontBase
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }

                    Text {
                        width: parent.width
                        text: root.bodyOf(thumb.index).replace(/\n/g, " ")
                        color: Theme.textDim
                        font.pixelSize: Theme.fontSmall
                        elide: Text.ElideRight
                    }

                    Text {
                        visible: thumb.isLive || thumb.isNext
                        text: thumb.isLive ? qsTr("EN DIRECT") : qsTr("SUIVANT")
                        color: thumb.isLive ? Theme.live : Theme.preview
                        font.pixelSize: 10
                        font.weight: Font.Bold
                    }
                }

                TapHandler {
                    onTapped: {
                        LiveState.setContentMode("slide")
                        LiveState.goTo(thumb.index)
                    }
                }
            }
        }

        // --- Texte de la diapositive en direct ---------------------------------
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                text: qsTr("Texte")
                color: Theme.textDim
                font.pixelSize: Theme.fontBase
            }

            LField {
                id: titleField
                Layout.preferredWidth: 190
                placeholderText: qsTr("Titre")
                onEditingFinished: editor.apply()
            }

            LField {
                id: bodyField
                Layout.fillWidth: true
                placeholderText: qsTr("Texte de la diapositive (« / » pour un retour à la ligne)")
                onEditingFinished: editor.apply()
            }

            // Les champs suivent la diapositive en direct, sauf pendant la saisie.
            QtObject {
                id: editor

                function apply() {
                    LiveState.setSlideText(LiveState.slideIndex, titleField.text,
                                           bodyField.text.replace(/ \/ /g, "\n"))
                }

                function sync() {
                    if (!titleField.activeFocus) {
                        titleField.text = LiveState.slideTitle
                        titleField.cursorPosition = 0
                    }
                    if (!bodyField.activeFocus) {
                        bodyField.text = LiveState.slideBody.replace(/\n/g, " / ")
                        bodyField.cursorPosition = 0
                    }
                }
            }

            Connections {
                target: LiveState
                function onChanged() { editor.sync() }
            }

            Component.onCompleted: editor.sync()
        }

        // --- Contenu affiché ------------------------------------------------
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                text: qsTr("Contenu")
                color: Theme.textDim
                font.pixelSize: Theme.fontBase
            }

            LButton {
                text: qsTr("Diapositives")
                active: LiveState.contentMode === "slide"
                onClicked: LiveState.setContentMode("slide")
            }

            LButton {
                text: qsTr("Mire de test")
                active: LiveState.contentMode === "pattern"
                hint: qsTr("Affiche la mire sur la sortie pour vérifier cadrage et fluidité")
                onClicked: LiveState.setContentMode("pattern")
            }

            LButton {
                text: qsTr("Vidéo")
                active: LiveState.contentMode === "video"
                enabled: MediaEngine.loaded
                disabledReason: qsTr("Chargez d'abord un média testé (onglet Média)")
                onClicked: LiveState.setContentMode("video")
            }

            Item { Layout.fillWidth: true }
        }

        // --- Barre de commande directe ---------------------------------------
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            LButton {
                text: qsTr("◀ Précédent")
                hint: qsTr("Flèche gauche / Page précédente")
                enabled: LiveState.hasPrevious
                disabledReason: qsTr("Première diapositive déjà affichée")
                onClicked: LiveState.previous()
            }

            LButton {
                text: qsTr("Suivant ▶")
                hint: qsTr("Flèche droite / Page suivante")
                primary: true
                accent: Theme.preview
                enabled: LiveState.hasNext
                disabledReason: qsTr("Dernière diapositive déjà affichée")
                onClicked: LiveState.next()
            }

            Item { Layout.fillWidth: true }

            LButton {
                text: qsTr("Effacer texte")
                active: LiveState.textCleared
                accent: Theme.selection
                enabled: LiveState.contentMode === "slide"
                disabledReason: qsTr("Aucun calque texte en mode mire ou vidéo")
                onClicked: LiveState.setTextCleared(!LiveState.textCleared)
            }

            LButton {
                text: qsTr("Effacer tout")
                hint: qsTr("Vide la sortie ; le déroulé est conservé")
                onClicked: {
                    MediaEngine.stop()
                    LiveState.clearAll()
                }
            }

            LButton {
                text: qsTr("Sécurité  F9")
                active: LiveState.safety
                accent: Theme.warn
                onClicked: LiveState.toggleSafety()
            }

            LButton {
                text: qsTr("Noir  F12")
                active: LiveState.black
                accent: Theme.live
                onClicked: LiveState.toggleBlack()
            }
        }
    }
}
