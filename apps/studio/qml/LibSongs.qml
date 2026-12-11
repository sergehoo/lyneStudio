import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Chants de la bibliothèque : recherche, ajout au déroulé, saisie et import.
Item {
    id: root

    property string selectedId: ""

    signal editSongRequested(string songId)   // chaîne vide : nouveau chant
    signal deleteSongRequested(string songId, string title)

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        LField {
            objectName: "songSearch"
            Layout.fillWidth: true
            placeholderText: qsTr("Titre, auteur ou paroles…")
            onTextChanged: Studio.songSearch = text
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            LButton {
                Layout.fillWidth: true
                text: qsTr("Nouveau chant…")
                hint: qsTr("Saisir ou coller les paroles d'un chant")
                onClicked: root.editSongRequested("")
            }

            LButton {
                text: qsTr("Modifier")
                enabled: root.selectedId.length > 0
                disabledReason: qsTr("Sélectionnez un chant")
                onClicked: root.editSongRequested(root.selectedId)
            }
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 5
            model: Studio.songs
            ScrollBar.vertical: ScrollBar { }

            delegate: LibraryRow {
                required property string songId
                required property string author
                required property int sectionCount
                required property string rights
                required property string rightsLabel
                required property var model

                width: list.width - 10
                title: model.title
                subtitle: (author.length > 0 ? author + " · " : "") + qsTr("%n section(s)", "", sectionCount)
                badge: rights === "unknown" ? rightsLabel : ""
                badgeColor: Theme.warn
                selected: root.selectedId === songId
                payload: ({ kind: "song", id: songId })
                onActivated: root.selectedId = songId
                onAddRequested: Studio.addSong(songId)
            }

            Text {
                anchors.centerIn: parent
                width: parent.width - 30
                visible: list.count === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                color: Theme.textDim
                font.pixelSize: Theme.fontBase
                text: Studio.songSearch.length > 0 ? qsTr("Aucun chant ne correspond à cette recherche.")
                                                   : qsTr("Aucun chant. Lyne n'en fournit pas : saisissez ou importez ceux que votre organisation a le droit d'utiliser.")
            }
        }

        LButton {
            Layout.fillWidth: true
            text: qsTr("Supprimer le chant sélectionné")
            enabled: root.selectedId.length > 0
            disabledReason: qsTr("Sélectionnez un chant")
            onClicked: {
                const details = Studio.songDetails(root.selectedId)
                root.deleteSongRequested(root.selectedId, details.title || "")
            }
        }
    }
}
