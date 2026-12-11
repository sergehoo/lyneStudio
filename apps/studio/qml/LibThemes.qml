import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Thèmes : aperçu, application au service ou à l'élément sélectionné,
// duplication et réglage des thèmes personnels. Les thèmes fournis ne se
// modifient pas ; on les duplique pour les adapter.
Item {
    id: root

    property string selectedId: ""
    readonly property var details: (Studio.themes.count, selectedId.length > 0 ? Studio.themeDetails(selectedId) : ({}))
    readonly property var style: details.style || ({})
    readonly property bool editable: details.themeId !== undefined && details.builtin === false

    function styleValue(path, fallback) {
        let node = root.style
        for (const key of path.split(".")) {
            if (node === undefined || node === null)
                return fallback
            node = node[key]
        }
        return node === undefined || node === null ? fallback : node
    }

    component Caption: Text {
        color: Theme.textDim
        font.pixelSize: Theme.fontSmall
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        GridView {
            id: grid
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 120
            clip: true
            cellWidth: Math.floor(width / 2)
            cellHeight: Math.floor((cellWidth - 10) * 9 / 16) + 26
            model: Studio.themes
            ScrollBar.vertical: ScrollBar { }

            delegate: Item {
                id: cell

                required property string themeId
                required property string name
                required property bool builtin
                required property var preview

                width: grid.cellWidth
                height: grid.cellHeight

                Column {
                    anchors.fill: parent
                    anchors.margins: 5
                    spacing: 3

                    Rectangle {
                        width: parent.width
                        height: width * 9 / 16
                        color: "black"
                        border.width: root.selectedId === cell.themeId ? 3 : 1
                        border.color: root.selectedId === cell.themeId ? Theme.selection
                                      : (Studio.serviceThemeId === cell.themeId ? Theme.ok : Theme.border)

                        SlideView {
                            anchors.fill: parent
                            anchors.margins: 3
                            slide: cell.preview
                        }
                    }

                    FullText {
                        width: parent.width
                        text: cell.name + (Studio.serviceThemeId === cell.themeId ? qsTr("  ·  service") : "")
                        color: Theme.text
                        font.pixelSize: Theme.fontSmall
                        elide: Text.ElideRight
                    }
                }

                TapHandler { onTapped: root.selectedId = cell.themeId }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            LButton {
                Layout.fillWidth: true
                text: qsTr("Au service")
                hint: qsTr("Utiliser ce thème pour tout le service")
                enabled: root.selectedId.length > 0 && Live.serviceOpen
                disabledReason: Live.serviceOpen ? qsTr("Sélectionnez un thème") : qsTr("Ouvrez d'abord un service")
                onClicked: Studio.setServiceTheme(root.selectedId)
            }

            LButton {
                Layout.fillWidth: true
                text: qsTr("À l'élément")
                hint: qsTr("Utiliser ce thème pour l'élément sélectionné seulement")
                enabled: root.selectedId.length > 0 && Live.selectedItem >= 0 && Live.selectedItemKind !== "section"
                disabledReason: qsTr("Sélectionnez un thème et un élément du déroulé")
                onClicked: Studio.setItemField(Live.selectedItem, "themeId", root.selectedId)
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            LButton {
                Layout.fillWidth: true
                text: qsTr("Dupliquer")
                hint: qsTr("Créer un thème personnel à partir de celui-ci")
                enabled: root.selectedId.length > 0
                disabledReason: qsTr("Sélectionnez un thème")
                onClicked: {
                    const copy = Studio.duplicateTheme(root.selectedId, "")
                    if (copy.length > 0)
                        root.selectedId = copy
                }
            }

            LButton {
                text: qsTr("Supprimer")
                enabled: root.editable
                disabledReason: root.selectedId.length > 0 ? qsTr("Un thème fourni ne se supprime pas") : qsTr("Sélectionnez un thème")
                onClicked: {
                    if (Studio.deleteTheme(root.selectedId))
                        root.selectedId = ""
                }
            }
        }

        // --- Réglage d'un thème personnel ---------------------------------------------
        Caption {
            visible: root.selectedId.length > 0 && !root.editable
            text: qsTr("Thème fourni avec Lyne : dupliquez-le pour le personnaliser.")
        }

        GridLayout {
            visible: root.editable
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 8
            rowSpacing: 5

            Caption { text: qsTr("Nom"); Layout.fillWidth: false }
            BoundField {
                Layout.fillWidth: true
                value: root.details.name || ""
                onCommit: (text) => Studio.setThemeValue(root.selectedId, "name", text)
            }

            Caption { text: qsTr("Fond haut / bas"); Layout.fillWidth: false }
            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                BoundField {
                    Layout.fillWidth: true
                    value: root.styleValue("background.from", root.styleValue("background.color", "#000000"))
                    validator: RegularExpressionValidator { regularExpression: /^#[0-9a-fA-F]{6}$/ }
                    onCommit: (text) => {
                        Studio.setThemeValue(root.selectedId, "background.type", "gradient")
                        Studio.setThemeValue(root.selectedId, "background.from", text)
                    }
                }

                BoundField {
                    Layout.fillWidth: true
                    value: root.styleValue("background.to", root.styleValue("background.color", "#000000"))
                    validator: RegularExpressionValidator { regularExpression: /^#[0-9a-fA-F]{6}$/ }
                    onCommit: (text) => {
                        Studio.setThemeValue(root.selectedId, "background.type", "gradient")
                        Studio.setThemeValue(root.selectedId, "background.to", text)
                    }
                }
            }

            Caption { text: qsTr("Titre : couleur, taille"); Layout.fillWidth: false }
            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                BoundField {
                    Layout.fillWidth: true
                    value: root.styleValue("text.title.color", "#ffffff")
                    validator: RegularExpressionValidator { regularExpression: /^#[0-9a-fA-F]{6}$/ }
                    onCommit: (text) => Studio.setThemeValue(root.selectedId, "text.title.color", text)
                }

                BoundField {
                    Layout.preferredWidth: 60
                    value: String(root.styleValue("text.title.size", 112))
                    validator: IntValidator { bottom: 8; top: 600 }
                    onCommit: (text) => Studio.setThemeValue(root.selectedId, "text.title.size", parseInt(text))
                }
            }

            Caption { text: qsTr("Texte : couleur, taille"); Layout.fillWidth: false }
            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                BoundField {
                    Layout.fillWidth: true
                    value: root.styleValue("text.body.color", "#ffffff")
                    validator: RegularExpressionValidator { regularExpression: /^#[0-9a-fA-F]{6}$/ }
                    onCommit: (text) => Studio.setThemeValue(root.selectedId, "text.body.color", text)
                }

                BoundField {
                    Layout.preferredWidth: 60
                    value: String(root.styleValue("text.body.size", 78))
                    validator: IntValidator { bottom: 8; top: 600 }
                    onCommit: (text) => Studio.setThemeValue(root.selectedId, "text.body.size", parseInt(text))
                }
            }
        }
    }
}
