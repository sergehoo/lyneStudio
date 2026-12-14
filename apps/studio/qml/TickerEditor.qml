import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Réglages de la bande défilante : les messages (un par ligne), l'afficher ou la retirer, sa vitesse, sa place, sa
// taille et ses couleurs. Elle passe au-dessus du contenu, indépendante des diapositives.
Popup {
    id: editor
    objectName: "tickerEditor"

    readonly property var ticker: Live.ticker
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent ? parent.width - 80 : 560, 560)
    modal: false
    padding: 14
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    background: Rectangle { color: Theme.panel; radius: Theme.radius; border.width: 1; border.color: Theme.border }
    onOpened: messages.text = editor.ticker.text || ""

    ColumnLayout {
        objectName: "tickerEditorContent"
        width: parent.width
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                text: qsTr("Bande défilante")
                color: Theme.text
                font.pixelSize: Theme.fontTitle
                font.weight: Font.DemiBold
            }
            LButton {
                objectName: "tickerClose"
                text: qsTr("Fermer")
                onClicked: editor.close()
            }
        }
        Text {
            Layout.fillWidth: true
            text: qsTr("Un message par ligne. En cours de défilement, une nouvelle liste part à la fin du passage en cours, sans à-coup.")
            color: Theme.textDim
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }
        TextArea {
            id: messages
            objectName: "tickerMessages"
            Layout.fillWidth: true
            Layout.preferredHeight: 96
            wrapMode: TextEdit.Wrap
            color: Theme.text
            font.pixelSize: Theme.fontBase
            placeholderText: qsTr("Bienvenue à toutes et à tous\nRepas partagé dimanche à midi")
            placeholderTextColor: Theme.textDim
            background: Rectangle { color: Theme.field; radius: Theme.radius; border.width: 1; border.color: messages.activeFocus ? Theme.selection : Theme.border }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            LButton {
                objectName: "tickerApply"
                Layout.fillWidth: true
                text: qsTr("Mettre à jour les messages")
                enabled: messages.text !== (editor.ticker.text || "")
                disabledReason: qsTr("Les messages n'ont pas changé")
                onClicked: Live.setTickerMessages(messages.text)
            }
            LButton {
                objectName: "tickerShowButton"
                Layout.fillWidth: true
                text: editor.ticker.shown ? qsTr("Retirer de l'antenne") : qsTr("Afficher")
                active: editor.ticker.shown === true
                accent: Theme.live
                enabled: editor.ticker.shown === true || (editor.ticker.messages || []).length > 0
                disabledReason: qsTr("Écrivez au moins un message, puis « Mettre à jour les messages »")
                onClicked: Live.setTickerShown(!editor.ticker.shown)
            }
        }
        ValueControl {
            objectName: "tickerSpeed"
            Layout.fillWidth: true
            label: qsTr("Vitesse")
            value: editor.ticker.speed || 120
            from: 20; to: 800; step: 10; unit: "px/s"
            onEdited: (v) => Live.setTickerOption("speed", v)
        }
        ValueControl {
            objectName: "tickerSize"
            Layout.fillWidth: true
            label: qsTr("Taille")
            value: editor.ticker.size || 44
            from: 16; to: 160; step: 2; unit: "px"
            onEdited: (v) => Live.setTickerOption("size", Math.round(v))
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Repeater {
                model: [{ key: "bottom", label: qsTr("En bas") }, { key: "top", label: qsTr("En haut") }]
                LButton {
                    required property var modelData
                    objectName: "tickerPosition-" + modelData.key
                    Layout.fillWidth: true
                    text: modelData.label
                    active: (editor.ticker.position || "bottom") === modelData.key
                    onClicked: Live.setTickerOption("position", modelData.key)
                }
            }
        }
        ColorPicker {
            objectName: "tickerColor"
            Layout.fillWidth: true
            label: qsTr("Texte")
            allowTheme: false
            allowAlpha: false
            color: editor.ticker.color || "#ffffff"
            onPicked: (value) => Live.setTickerOption("color", value)
        }
        ColorPicker {
            objectName: "tickerBackground"
            Layout.fillWidth: true
            label: qsTr("Bande")
            allowTheme: false
            allowAlpha: false
            color: editor.ticker.background || "#000000"
            onPicked: (value) => Live.setTickerOption("background", value)
        }
        ValueControl {
            objectName: "tickerOpacity"
            Layout.fillWidth: true
            label: qsTr("Opacité")
            value: Math.round((editor.ticker.backgroundOpacity === undefined ? 0.65 : editor.ticker.backgroundOpacity) * 100)
            from: 0; to: 100; step: 5; unit: "%"
            onEdited: (v) => Live.setTickerOption("backgroundOpacity", v / 100)
        }
    }
}
