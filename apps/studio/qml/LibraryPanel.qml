import QtQuick
import QtQuick.Layouts
import Lyne.Backend

// Bibliothèque : services, chants, Bible, médias, annonces, thèmes et
// périphériques. Chaque onglet ajoute au déroulé après l'élément sélectionné.
Panel {
    id: root

    title: qsTr("Bibliothèque")

    property alias currentTab: tabs.current

    signal newServiceRequested()
    signal deleteServiceRequested(string serviceId, string name)
    signal editSongRequested(string songId)
    signal deleteSongRequested(string songId, string title)
    signal devicesRequested()
    signal bibleRequested(string query)
    signal removeKeptRequested(string id, string title)
    signal deletePlaylistRequested(string playlistId, string name)
    signal deleteTranslationRequested(string translationId, string name)

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        Flow {
            id: tabs
            objectName: "libraryTabs"
            Layout.fillWidth: true
            spacing: 4

            property int current: 0
            readonly property var labels: [qsTr("Services"), qsTr("Contenus"), qsTr("Chants"), qsTr("Bible"), qsTr("Médias"),
                                           qsTr("Listes"), qsTr("Annonces"), qsTr("Titres"), qsTr("Thèmes"), qsTr("Périphériques")]

            Repeater {
                model: tabs.labels

                LButton {
                    required property int index
                    required property string modelData
                    text: modelData
                    implicitHeight: 26
                    leftPadding: 9
                    rightPadding: 9
                    font.pixelSize: Theme.fontSmall
                    active: tabs.current === index
                    onClicked: tabs.current = index
                }
            }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: tabs.current

            LibServices {
                onNewServiceRequested: root.newServiceRequested()
                onDeleteServiceRequested: (serviceId, name) => root.deleteServiceRequested(serviceId, name)
            }

            LibContent {
                onTemplateRequested: (templateId) => {
                    titles.choose(templateId)
                    tabs.current = 7
                }
                onRemoveKeptRequested: (id, title) => root.removeKeptRequested(id, title)
            }

            LibSongs {
                onEditSongRequested: (songId) => root.editSongRequested(songId)
                onDeleteSongRequested: (songId, title) => root.deleteSongRequested(songId, title)
            }

            LibBible {
                onBibleRequested: (query) => root.bibleRequested(query)
                onDeleteTranslationRequested: (translationId, name) => root.deleteTranslationRequested(translationId, name)
            }
            LibMedia { }
            LibPlaylists { onDeletePlaylistRequested: (playlistId, name) => root.deletePlaylistRequested(playlistId, name) }
            LibQuick { }
            LibTitles { id: titles }
            LibThemes { }
            LibDevices { onDevicesRequested: root.devicesRequested() }
        }
    }
}
