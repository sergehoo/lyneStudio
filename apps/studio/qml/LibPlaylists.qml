import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Listes de lecture : des médias dans un ordre, gardés dans la bibliothèque. Une liste s'ajoute au
// déroulé d'un geste : une section à son nom, puis un élément par média, chacun passant au suivant à
// sa fin (le dernier finit au noir). Une seule étape à annuler.
Item {
    id: root

    signal deletePlaylistRequested(string playlistId, string name)

    property string selectedId: ""
    readonly property var selected: Studio.playlists.find(list => list.id === selectedId) || null

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            LField {
                id: nameField
                objectName: "playlistNameField"
                Layout.fillWidth: true
                placeholderText: qsTr("Nom de la nouvelle liste…")
                onAccepted: createButton.clicked()
            }

            LButton {
                id: createButton
                objectName: "createPlaylistButton"
                text: qsTr("Créer")
                hint: qsTr("Créer une liste de lecture vide ; ajoutez-y des médias depuis l'onglet Médias")
                onClicked: {
                    const id = Studio.createPlaylist(nameField.text)
                    if (id.length > 0) {
                        root.selectedId = id
                        nameField.text = ""
                    }
                }
            }
        }

        ListView {
            id: lists
            objectName: "playlistList"
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight, 180)
            Layout.minimumHeight: 52
            clip: true
            spacing: 5
            model: Studio.playlists
            ScrollBar.vertical: ScrollBar { }

            delegate: LibraryRow {
                required property var modelData
                width: lists.width - 10
                title: modelData.name
                subtitle: qsTr("%n média(s)", "", modelData.count) + (modelData.durationMs > 0 ? " · " + modelData.durationText : "")
                          + (modelData.complete ? "" : qsTr(" · fichier introuvable"))
                warning: !modelData.complete
                selected: root.selectedId === modelData.id
                addable: modelData.count > 0
                addHint: qsTr("Ajouter la liste au déroulé, enchaînée")
                onActivated: root.selectedId = modelData.id
                onAddRequested: Studio.addPlaylistToRundown(modelData.id)
            }

            Text {
                anchors.centerIn: parent
                width: parent.width - 30
                visible: lists.count === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                color: Theme.textDim
                font.pixelSize: Theme.fontBase
                text: qsTr("Aucune liste de lecture. Créez-en une, puis ajoutez-y des médias depuis l'onglet Médias.")
            }
        }

        // --- La liste choisie : son contenu, dans l'ordre --------------------------------------------------
        Text {
            visible: root.selected !== null
            Layout.fillWidth: true
            text: root.selected ? qsTr("« %1 » : ordre de passage").arg(root.selected.name) : ""
            color: Theme.textDim
            font.pixelSize: Theme.fontSmall
            elide: Text.ElideRight
        }

        ListView {
            id: entries
            objectName: "playlistEntries"
            visible: root.selected !== null
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 80
            clip: true
            spacing: 4
            model: root.selected ? root.selected.entries : []
            ScrollBar.vertical: ScrollBar { }

            delegate: Rectangle {
                id: entry
                required property var modelData
                required property int index
                width: entries.width - 10
                height: 34
                radius: Theme.radius
                color: Theme.panelAlt
                border.width: 1
                border.color: modelData.missing ? Theme.error : Theme.border

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 4
                    spacing: 4

                    Text {
                        text: (entry.index + 1) + "."
                        color: Theme.textDim
                        font.pixelSize: Theme.fontSmall
                        font.family: Theme.mono
                    }
                    FullText {
                        Layout.fillWidth: true
                        text: entry.modelData.name
                        color: entry.modelData.missing ? Theme.error : Theme.text
                        font.pixelSize: Theme.fontSmall
                    }
                    LButton {
                        text: "▲"
                        implicitWidth: 26
                        implicitHeight: 26
                        hint: qsTr("Passer plus tôt")
                        enabled: entry.index > 0
                        disabledReason: qsTr("Déjà en premier")
                        onClicked: Studio.movePlaylistEntry(root.selectedId, entry.index, -1)
                    }
                    LButton {
                        text: "▼"
                        implicitWidth: 26
                        implicitHeight: 26
                        hint: qsTr("Passer plus tard")
                        enabled: entry.index < entries.count - 1
                        disabledReason: qsTr("Déjà en dernier")
                        onClicked: Studio.movePlaylistEntry(root.selectedId, entry.index, 1)
                    }
                    LButton {
                        text: "✕"
                        implicitWidth: 26
                        implicitHeight: 26
                        hint: qsTr("Retirer de la liste (le média reste dans la bibliothèque)")
                        onClicked: Studio.removeFromPlaylist(root.selectedId, entry.index)
                    }
                }
            }

            Text {
                anchors.centerIn: parent
                width: parent.width - 30
                visible: entries.count === 0 && root.selected !== null
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                color: Theme.textDim
                font.pixelSize: Theme.fontSmall
                text: qsTr("Liste vide : dans l'onglet Médias, choisissez un média puis « Ajouter à la liste ».")
            }
        }

        LButton {
            objectName: "playlistToRundownButton"
            Layout.fillWidth: true
            text: qsTr("Ajouter au déroulé, enchaînée")
            primary: root.selected !== null && root.selected.count > 0
            hint: qsTr("Une section à son nom, puis un élément par média : chacun passe au suivant à sa fin, le dernier finit au noir")
            enabled: root.selected !== null && root.selected.count > 0 && Live.serviceOpen
            disabledReason: root.selected === null ? qsTr("Choisissez une liste")
                          : (root.selected.count === 0 ? qsTr("La liste est vide") : qsTr("Ouvrez ou créez d'abord un service"))
            onClicked: Studio.addPlaylistToRundown(root.selectedId)
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            LButton {
                objectName: "renamePlaylistButton"
                Layout.fillWidth: true
                text: qsTr("Renommer")
                hint: qsTr("Donner à la liste le nom tapé dans le champ du haut")
                enabled: root.selected !== null && nameField.text.trim().length > 0
                disabledReason: root.selected === null ? qsTr("Choisissez une liste") : qsTr("Tapez le nouveau nom dans le champ du haut")
                onClicked: {
                    if (Studio.renamePlaylist(root.selectedId, nameField.text))
                        nameField.text = ""
                }
            }

            LButton {
                objectName: "deletePlaylistButton"
                text: qsTr("Supprimer")
                enabled: root.selected !== null
                disabledReason: qsTr("Choisissez une liste")
                onClicked: root.deletePlaylistRequested(root.selectedId, root.selected.name)
            }
        }
    }
}
