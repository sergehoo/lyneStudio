import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Titres animés : les modèles de Lyne (paroles, sous-titre, bandeau, annonce,
// verset, compte à rebours, bumper, ouverture de prédication). On choisit un
// modèle, on saisit ses textes, on regarde l'animation se jouer dans l'aperçu,
// puis on l'ajoute au déroulé. Une fois ajouté, tout se retouche dans
// l'inspecteur : texte, taille, couleur, position, mouvement, transition.
Item {
    id: root

    readonly property var templates: Studio.titleTemplates()
    property int current: 0
    property var typed: ({})       // par modèle : ce que l'opérateur a saisi
    property int replay: 0

    readonly property var chosen: templates[current] || ({})
    readonly property var values: typed[chosen.templateId] || ({})
    // L'aperçu garde le même identifiant tant qu'on reste sur le modèle : taper un texte ne relance pas l'animation.
    readonly property var preview: {
        const revision = Live.revision
        const resolved = Studio.titlePreview(chosen.templateId || "", values)
        return Object.assign({}, resolved, { id: "apercu-" + (chosen.templateId || "") })
    }

    // Ouvre ce modèle (depuis l'onglet Contenus, par exemple).
    function choose(templateId) {
        for (let i = 0; i < root.templates.length; ++i) {
            if (root.templates[i].templateId === templateId) {
                root.current = i
                templateBox.currentIndex = i
                root.replay += 1
                return
            }
        }
    }

    function setValue(key, text) {
        const all = Object.assign({}, root.typed)
        const mine = Object.assign({}, all[root.chosen.templateId] || {})
        mine[key] = text
        all[root.chosen.templateId] = mine
        root.typed = all
    }

    ScrollView {
        id: scroll
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth

        ColumnLayout {
            width: scroll.availableWidth - 10
            spacing: 8

            LComboBox {
                id: templateBox
                objectName: "titleTemplateBox"
                Layout.fillWidth: true
                textRole: "label"
                valueRole: "templateId"
                model: root.templates.map(entry => ({ templateId: entry.templateId, label: entry.name }))
                onActivated: {
                    root.current = currentIndex
                    root.replay += 1
                }
            }

            Text {
                Layout.fillWidth: true
                text: (root.chosen.categoryLabel || "") + " — " + (root.chosen.description || "")
                color: Theme.textDim
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.WordWrap
            }

            // Aperçu animé : ce que jouera l'antenne, avec le thème du service.
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: width * 9 / 16
                color: "black"
                border.width: 1
                border.color: Theme.border

                SlideView {
                    objectName: "titlePreview"
                    anchors.fill: parent
                    anchors.margins: 1
                    slide: root.preview
                    operatorView: true
                    animated: true
                    playToken: root.replay
                    guides: true
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                LButton {
                    objectName: "titleReplayButton"
                    Layout.fillWidth: true
                    text: qsTr("▶ Rejouer l'animation")
                    hint: qsTr("Rejoue l'entrée du titre dans l'aperçu, avant de l'envoyer au programme")
                    enabled: Motion.active
                    disabledReason: Motion.statusText
                    onClicked: root.replay += 1
                }

                LButton {
                    text: qsTr("Zones")
                    hint: qsTr("Zones de sécurité sur les aperçus (jamais sur les sorties)")
                    active: RegieView.safeZones
                    onClicked: RegieView.safeZones = !RegieView.safeZones
                }
            }

            Repeater {
                model: root.chosen.fields || []

                ColumnLayout {
                    id: fieldBlock
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 2

                    Text {
                        text: fieldBlock.modelData.label
                        color: Theme.textDim
                        font.pixelSize: Theme.fontSmall
                    }

                    LField {
                        objectName: "titleField-" + fieldBlock.modelData.key
                        Layout.fillWidth: true
                        visible: !fieldBlock.modelData.multiline
                        placeholderText: fieldBlock.modelData.sample
                        text: root.values[fieldBlock.modelData.key] || ""
                        onTextEdited: root.setValue(fieldBlock.modelData.key, text)
                    }

                    LTextArea {
                        objectName: "titleArea-" + fieldBlock.modelData.key
                        Layout.fillWidth: true
                        Layout.preferredHeight: 84
                        visible: fieldBlock.modelData.multiline
                        placeholderText: fieldBlock.modelData.sample
                        text: root.values[fieldBlock.modelData.key] || ""
                        onTextChanged: {
                            if (editing)
                                root.setValue(fieldBlock.modelData.key, text)
                        }
                    }
                }
            }

            LButton {
                objectName: "addTitleButton"
                Layout.fillWidth: true
                text: qsTr("Ajouter au déroulé")
                hint: qsTr("Place ce titre après l'élément sélectionné ; il se retouche ensuite dans l'inspecteur")
                primary: enabled
                accent: Theme.preview
                enabled: Live.serviceOpen
                disabledReason: qsTr("Ouvrez ou créez d'abord un service")
                onClicked: Studio.addTitle(root.chosen.templateId, root.values)
            }

            Text {
                Layout.fillWidth: true
                text: qsTr("Tant qu'un champ est vide, l'aperçu montre un texte d'exemple ; seul ce que vous saisissez va au déroulé. %1").arg(Motion.statusText)
                color: Motion.active ? Theme.textDim : Theme.warn
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.WordWrap
            }
        }
    }
}
