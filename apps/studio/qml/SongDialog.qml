import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import Lyne.Backend

// Saisie, modification ou import des paroles d'un chant, en texte simple.
LDialog {
    id: root

    property string songId: ""
    property string report: ""
    property bool reportIsError: false

    title: songId.length > 0 ? qsTr("Modifier le chant") : qsTr("Nouveau chant")
    width: Math.min(760, parent ? parent.width - 60 : 760)
    height: Math.min(640, parent ? parent.height - 60 : 640)
    note: root.report
    noteIsError: root.reportIsError

    // Ouvre le dialogue pour un chant existant, ou vide pour un nouveau.
    function edit(id) {
        songId = id
        report = ""
        reportIsError = false
        if (id.length > 0) {
            const details = Studio.songDetails(id)
            editor.text = details.text || ""
            rightsBox.currentIndex = Math.max(0, rightsBox.indexOfValue(details.rights || "unknown"))
        } else {
            editor.text = qsTr("Titre: \nAuteur: \n\nCouplet 1\n\n\nRefrain\n")
            rightsBox.currentIndex = rightsBox.indexOfValue("unknown")
        }
        open()
    }

    function save(addToRundown) {
        const result = Studio.saveSong(root.songId, editor.text, rightsBox.currentValue)
        if (!result.ok) {
            root.report = result.error
            root.reportIsError = true
            return
        }
        if (addToRundown)
            Studio.addSong(result.songId)
        root.close()
    }

    FileDialog {
        id: fileDialog
        title: qsTr("Importer des paroles depuis un fichier texte")
        nameFilters: [qsTr("Texte (*.txt)"), qsTr("Tous les fichiers (*)")]
        onAccepted: {
            const result = Studio.readTextFile(selectedFile)
            if (!result.ok) {
                root.report = result.error
                root.reportIsError = true
                return
            }
            // Sans ligne « Titre: », le nom du fichier sert de titre.
            editor.text = /^\s*titre\s*:/im.test(result.text) ? result.text : "Titre: " + result.name + "\n\n" + result.text
            root.report = qsTr("Texte importé : relisez-le avant d'enregistrer.")
            root.reportIsError = false
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        Text {
            Layout.fillWidth: true
            text: qsTr("Une ligne « Titre: … » en tête, puis les sections séparées par une ligne vide. Un intitulé (Couplet 1, Refrain, Pont…) nomme la section ; un intitulé seul, sans paroles, reprend une section déjà écrite.")
            color: Theme.textDim
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }

        LTextArea {
            id: editor
            objectName: "songEditor"
            Layout.fillWidth: true
            Layout.fillHeight: true
            font.pixelSize: 14
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                text: qsTr("Droits d'utilisation")
                color: Theme.textDim
                font.pixelSize: Theme.fontBase
            }

            LComboBox {
                id: rightsBox
                Layout.preferredWidth: 240
                textRole: "label"
                valueRole: "key"
                model: Studio.rightsChoices()
            }

            Item { Layout.fillWidth: true }

            LButton {
                text: qsTr("Importer un fichier texte…")
                onClicked: fileDialog.open()
            }
        }

        Text {
            Layout.fillWidth: true
            visible: rightsBox.currentValue === "unknown"
            text: qsTr("Droits non renseignés : vérifiez que votre organisation peut projeter ces paroles.")
            color: Theme.warn
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }
    }

    actions: [
        LButton {
            text: qsTr("Annuler")
            onClicked: root.close()
        },
        LButton {
            text: qsTr("Enregistrer")
            onClicked: root.save(false)
        },
        LButton {
            text: qsTr("Enregistrer et ajouter au déroulé")
            primary: enabled
            accent: Theme.preview
            enabled: Live.serviceOpen
            disabledReason: qsTr("Ouvrez d'abord un service")
            onClicked: root.save(true)
        }
    ]
}
