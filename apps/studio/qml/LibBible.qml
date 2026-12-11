import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import Lyne.Backend

// Bible, côté bibliothèque : les traductions installées, avec les droits que
// l'organisation a déclarés, leur import et leur retrait. La recherche, le
// parcours et l'envoi à l'antenne se font dans l'espace Bible, au centre de la
// régie ; ce volet y mène, avec une référence déjà saisie si l'on veut.
Item {
    id: root

    property string importReport: ""
    property bool importFailed: false

    signal bibleRequested(string query)
    signal deleteTranslationRequested(string translationId, string name)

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

        // Référence rapide : ouvre l'espace Bible avec ce passage.
        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            LField {
                id: quickField
                objectName: "libBibleField"
                Layout.fillWidth: true
                enabled: Studio.translations.count > 0
                placeholderText: Studio.translations.count > 0 ? qsTr("Jean 3:16-18, ou des mots…") : qsTr("Aucune traduction")
                onAccepted: root.bibleRequested(text)
            }

            LButton {
                objectName: "openBibleButton"
                text: qsTr("Ouvrir")
                hint: qsTr("Ouvre l'espace Bible au centre de la régie : recherche, parcours, comparaison, envoi au programme")
                primary: enabled
                accent: "#8b6fd6"
                enabled: Studio.translations.count > 0
                disabledReason: qsTr("Importez d'abord une traduction")
                onClicked: root.bibleRequested(quickField.text)
            }
        }

        Text {
            Layout.fillWidth: true
            text: qsTr("Traductions installées")
            color: Theme.text
            font.pixelSize: Theme.fontBase
            font.weight: Font.DemiBold
        }

        ListView {
            id: list
            objectName: "translationList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 5
            model: Studio.translations
            ScrollBar.vertical: ScrollBar { }

            delegate: Rectangle {
                id: row

                required property string translationId
                required property string name
                required property string abbreviation
                required property string language
                required property int verseCount
                required property int bookCount
                required property string rights
                required property string rightsLabel
                required property string source
                required property string license

                readonly property bool current: Bible.translationId === translationId

                width: list.width - 10
                height: rowColumn.implicitHeight + 14
                radius: Theme.radius
                color: current ? Qt.rgba(Theme.selection.r, Theme.selection.g, Theme.selection.b, 0.18) : Theme.panelAlt
                border.width: 1
                border.color: current ? Theme.selection : Theme.border

                TapHandler { onTapped: Bible.translationId = row.translationId }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 9
                    anchors.rightMargin: 7
                    spacing: 6

                    ColumnLayout {
                        id: rowColumn
                        Layout.fillWidth: true
                        spacing: 1

                        FullText {
                            Layout.fillWidth: true
                            text: row.name + (row.abbreviation.length > 0 ? " (" + row.abbreviation + ")" : "")
                            color: Theme.text
                            font.pixelSize: Theme.fontBase
                            font.weight: Font.DemiBold
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("%n livre(s)", "", row.bookCount) + " · " + qsTr("%n verset(s)", "", row.verseCount)
                                  + (row.language.length > 0 ? " · " + row.language : "")
                            color: Theme.textDim
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.Wrap
                        }
                        // Les droits déclarés à l'import, toujours visibles ; « non renseigné » est signalé.
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("Droits : %1").arg(row.rightsLabel)
                            color: row.rights === "unknown" ? Theme.warn : Theme.textDim
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.Wrap
                        }
                        // Source et conditions d'usage, telles que déclarées dans le fichier importé.
                        FullText {
                            Layout.fillWidth: true
                            text: qsTr("Source : %1").arg(row.source.length > 0 ? row.source : qsTr("non renseignée"))
                            color: Theme.textDim
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                        }
                        FullText {
                            Layout.fillWidth: true
                            text: qsTr("Conditions : %1").arg(row.license.length > 0 ? row.license : qsTr("non renseignées"))
                            color: row.license.length > 0 ? Theme.textDim : Theme.warn
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.Wrap
                            maximumLineCount: 3
                            elide: Text.ElideRight
                        }
                    }

                    LButton {
                        text: "✕"
                        implicitWidth: 28
                        implicitHeight: 28
                        hint: qsTr("Retirer cette traduction de ce poste")
                        onClicked: root.deleteTranslationRequested(row.translationId, row.name)
                    }
                }
            }

            Text {
                anchors.centerIn: parent
                width: parent.width - 30
                visible: list.count === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                color: Theme.textDim
                font.pixelSize: Theme.fontBase
                text: qsTr("Aucune traduction installée. Lyne n'en fournit aucune : importez un fichier « lyne-bible » d'une traduction que votre organisation a le droit d'utiliser.")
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

        LButton {
            objectName: "importBibleButton"
            Layout.fillWidth: true
            text: qsTr("Importer une traduction…")
            hint: qsTr("Fichier au format « lyne-bible » (voir docs/formats/bible-json.md), avec les droits d'utilisation déclarés")
            onClicked: importDialog.open()
        }

        Text {
            Layout.fillWidth: true
            text: qsTr("La recherche se fait sur ce poste, sans Internet. Aucun texte biblique n'est fourni ni envoyé ailleurs par Lyne.")
            color: Theme.textDim
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }
    }
}
