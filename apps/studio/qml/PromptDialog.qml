import QtQuick
import QtQuick.Layouts

// Demande un nom à l'opérateur. `submitted(text)` n'est émis que pour un
// texte non vide ; Échap ou « Annuler » ne fait rien.
LDialog {
    id: root

    property string label: ""
    property string confirmText: qsTr("Valider")
    property alias text: field.text

    signal submitted(string text)

    width: 460

    function ask(initialText) {
        field.text = initialText || ""
        open()
        field.forceActiveFocus()
        field.selectAll()
    }
    // Une fois le dialogue entièrement ouvert, le champ reprend le clavier : ce qu'on tape va toujours au nom.
    onOpened: {
        if (!field.activeFocus) {
            field.forceActiveFocus()
            field.selectAll()
        }
    }

    function submit() {
        const value = field.text.trim()
        if (value.length === 0)
            return
        root.close()
        root.submitted(value)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        Text {
            Layout.fillWidth: true
            visible: root.label.length > 0
            text: root.label
            color: Theme.textDim
            font.pixelSize: Theme.fontBase
            wrapMode: Text.WordWrap
        }

        LField {
            id: field
            objectName: "promptField"
            Layout.fillWidth: true
            onAccepted: root.submit()
        }
    }

    actions: [
        LButton {
            text: qsTr("Annuler")
            onClicked: root.close()
        },
        LButton {
            text: root.confirmText
            primary: enabled
            enabled: field.text.trim().length > 0
            disabledReason: qsTr("Saisissez un nom")
            onClicked: root.submit()
        }
    ]
}
