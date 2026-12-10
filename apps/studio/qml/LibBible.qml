import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import Lyne.Backend

// Bible : import d'une traduction autorisée, recherche par référence ou par
// texte, aperçu des versets et ajout au déroulé.
Item {
    id: root

    property var lookup: ({})          // résultat de la recherche par référence
    property var matches: []           // résultats de la recherche par texte
    property string importReport: ""
    property bool importFailed: false
    readonly property string translationId: translationBox.currentValue || ""

    function search() {
        const query = queryField.text.trim()
        root.lookup = {}
        root.matches = []
        if (query.length === 0 || root.translationId.length === 0)
            return
        // D'abord comme référence (« Jean 3:16-18 ») ; sinon comme texte à chercher.
        const result = Studio.lookupScripture(root.translationId, query)
        if (result.ok) {
            root.lookup = result
        } else {
            root.matches = Studio.searchScripture(root.translationId, query)
            if (root.matches.length === 0)
                root.lookup = result   // garde le message d'erreur de la référence
        }
    }

    FileDialog {
        id: importDialog
        title: qsTr("Importer une traduction biblique (format lyne-bible)")
        nameFilters: [qsTr("Traduction lyne-bible (*.json)")]
        onAccepted: {
            const result = Studio.importBible(selectedFile)
            root.importFailed = !result.ok
            root.importReport = result.ok
                    ? qsTr("« %1 » importée : %2 versets.").arg(result.name).arg(result.verseCount)
                      + ((result.warnings || []).length > 0 ? " " + result.warnings.join(" ") : "")
                    : result.error
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            LComboBox {
                id: translationBox
                Layout.fillWidth: true
                textRole: "name"
                valueRole: "translationId"
                model: Studio.translations
                enabled: Studio.translations.count > 0
                displayText: Studio.translations.count > 0 ? currentText : qsTr("Aucune traduction importée")
            }

            LButton {
                text: qsTr("Importer…")
                hint: qsTr("Importer une traduction que votre organisation a le droit d'utiliser")
                onClicked: importDialog.open()
            }
        }

        Text {
            Layout.fillWidth: true
            visible: root.importReport.length > 0
            text: root.importReport
            color: root.importFailed ? Theme.error : Theme.text
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }

        Text {
            Layout.fillWidth: true
            visible: Studio.translations.count === 0
            text: qsTr("Lyne ne fournit aucune traduction. Importez un fichier au format « lyne-bible » (voir docs/formats/bible-json.md) en déclarant vos droits d'utilisation.")
            color: Theme.textDim
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            LField {
                id: queryField
                Layout.fillWidth: true
                placeholderText: qsTr("Jean 3:16-18, ou des mots à chercher")
                enabled: Studio.translations.count > 0
                onAccepted: root.search()
            }

            LButton {
                text: qsTr("Chercher")
                enabled: Studio.translations.count > 0 && queryField.text.trim().length > 0
                disabledReason: Studio.translations.count === 0 ? qsTr("Importez d'abord une traduction") : qsTr("Saisissez une référence ou des mots")
                onClicked: root.search()
            }
        }

        // --- Résultat par référence ------------------------------------------------
        Text {
            Layout.fillWidth: true
            visible: root.lookup.ok === false && (root.lookup.error || "").length > 0
            text: root.lookup.error || ""
            color: Theme.warn
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            visible: root.lookup.ok === true
            spacing: 6

            Text {
                Layout.fillWidth: true
                text: (root.lookup.title || "") + " — " + (root.lookup.abbreviation || "")
                color: Theme.text
                font.pixelSize: Theme.fontBase
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }

            LButton {
                text: qsTr("Ajouter au déroulé")
                primary: true
                accent: Theme.preview
                onClicked: Studio.addScripture(root.translationId, queryField.text)
            }
        }

        ListView {
            id: verseList
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 6
            model: root.lookup.ok === true ? root.lookup.verses : root.matches
            ScrollBar.vertical: ScrollBar { }

            delegate: Rectangle {
                id: verseRow

                required property var modelData

                readonly property bool isMatch: modelData.reference !== undefined

                width: verseList.width - 10
                height: verseText.implicitHeight + 14
                radius: Theme.radius
                color: Theme.panelAlt
                border.width: 1
                border.color: Theme.border

                Text {
                    id: verseText
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.margins: 8
                    wrapMode: Text.WordWrap
                    color: Theme.text
                    font.pixelSize: Theme.fontSmall
                    textFormat: Text.PlainText
                    text: verseRow.isMatch ? verseRow.modelData.reference + " — " + verseRow.modelData.text
                                           : verseRow.modelData.verse + "  " + verseRow.modelData.text
                }

                // Un résultat de recherche par texte se reprend comme référence.
                TapHandler {
                    enabled: verseRow.isMatch
                    onTapped: {
                        queryField.text = verseRow.modelData.reference
                        root.search()
                    }
                }
            }

            Text {
                anchors.centerIn: parent
                width: parent.width - 30
                visible: verseList.count === 0 && Studio.translations.count > 0 && root.lookup.error === undefined
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                color: Theme.textDim
                font.pixelSize: Theme.fontBase
                text: qsTr("Saisissez une référence pour afficher le passage, ou des mots pour chercher dans le texte.")
            }
        }
    }
}
