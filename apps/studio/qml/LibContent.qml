import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Contenus : toute la bibliothèque au même endroit — chants, médias, éléments
// gardés (annonces, titres, sous-titres, bandeaux, versets…) et modèles de
// titres. On cherche par texte, type, mot-clé, langue ou catégorie ; on marque
// des favoris ; on ajoute au déroulé d'un clic. Chaque contenu affiche les
// droits déclarés à son entrée dans la bibliothèque.
Item {
    id: root

    property string selectedKind: ""
    property string selectedId: ""
    property string report: ""
    property bool reportFailed: false
    readonly property var selected: {
        const refreshed = Catalog.results
        return root.selectedId.length > 0 ? Catalog.entry(root.selectedKind, root.selectedId) : ({})
    }
    readonly property bool hasSelection: root.selected.id !== undefined

    signal templateRequested(string templateId)
    signal removeKeptRequested(string id, string title)

    function kindColor(kind) {
        switch (kind) {
        case "song": return "#5aa9ff"
        case "media": return "#5fd3a2"
        case "item": return "#ffb86b"
        case "template": return "#ff8fa3"
        default: return Theme.textDim
        }
    }

    function tell(result) {
        root.report = result.message || ""
        root.reportFailed = result.ok !== true
        reportTimer.restart()
    }

    Timer {
        id: reportTimer
        interval: 6000
        onTriggered: root.report = ""
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 6

        LField {
            objectName: "contentSearch"
            Layout.fillWidth: true
            placeholderText: qsTr("Titre, paroles, mot-clé, langue…")
            text: Catalog.query
            onTextEdited: Catalog.query = text
        }

        // Par type, et les favoris.
        Flow {
            Layout.fillWidth: true
            spacing: 4

            Repeater {
                model: Catalog.kinds

                LButton {
                    required property var modelData
                    objectName: "contentKind-" + modelData.kind
                    text: modelData.label + " " + modelData.count
                    implicitHeight: 24
                    leftPadding: 8
                    rightPadding: 8
                    font.pixelSize: Theme.fontSmall
                    active: Catalog.kind === modelData.kind
                    onClicked: Catalog.kind = modelData.kind
                }
            }

            LButton {
                objectName: "contentFavoritesButton"
                text: qsTr("★ Favoris")
                implicitHeight: 24
                leftPadding: 8
                rightPadding: 8
                font.pixelSize: Theme.fontSmall
                hint: qsTr("Ne montrer que les contenus marqués d'une étoile")
                active: Catalog.favoritesOnly
                accent: Theme.preview
                onClicked: Catalog.favoritesOnly = !Catalog.favoritesOnly
            }
        }

        // Mots-clés posés dans la bibliothèque : un clic filtre, un second retire le filtre.
        Flow {
            Layout.fillWidth: true
            spacing: 4
            visible: Catalog.tags.length > 0

            Repeater {
                model: Catalog.tags.slice(0, 14)

                LButton {
                    required property var modelData
                    text: "#" + modelData.tag + " " + modelData.count
                    implicitHeight: 22
                    leftPadding: 7
                    rightPadding: 7
                    font.pixelSize: 10
                    active: Catalog.tag === modelData.tag
                    accent: Theme.ai
                    onClicked: Catalog.tag = (Catalog.tag === modelData.tag ? "" : modelData.tag)
                }
            }
        }

        ListView {
            id: list
            objectName: "contentList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 4
            model: Catalog.results
            ScrollBar.vertical: ScrollBar { }

            delegate: Rectangle {
                id: row
                required property var modelData
                readonly property bool current: root.selectedKind === modelData.kind && root.selectedId === modelData.id

                width: list.width - 10
                height: rowText.implicitHeight + 12
                radius: Theme.radius
                color: current ? Qt.rgba(Theme.selection.r, Theme.selection.g, Theme.selection.b, 0.18)
                               : (rowHover.hovered ? Qt.lighter(Theme.panelAlt, 1.15) : Theme.panelAlt)
                border.width: 1
                border.color: current ? Theme.selection : Theme.border

                HoverHandler { id: rowHover }

                // Zone de clic placée sous les boutons : un clic sur « ★ » ou « + » n'est pas un clic sur la ligne.
                Item {
                    anchors.fill: parent
                    TapHandler {
                        onTapped: {
                            root.selectedKind = row.modelData.kind
                            root.selectedId = row.modelData.id
                        }
                        onDoubleTapped: {
                            if (row.modelData.addable)
                                root.tell(Catalog.addToRundown(row.modelData.kind, row.modelData.id))
                        }
                    }
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 6
                    anchors.rightMargin: 6
                    spacing: 6

                    Rectangle {
                        Layout.preferredWidth: 4
                        Layout.preferredHeight: 30
                        radius: 2
                        color: root.kindColor(row.modelData.kind)
                    }

                    ColumnLayout {
                        id: rowText
                        Layout.fillWidth: true
                        spacing: 0

                        FullText {
                            Layout.fillWidth: true
                            text: row.modelData.title
                            color: Theme.text
                            font.pixelSize: Theme.fontBase
                            font.weight: Font.DemiBold
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                        }
                        FullText {
                            Layout.fillWidth: true
                            text: row.modelData.kindLabel + " · " + row.modelData.subtitle
                            color: Theme.textDim
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                        }
                        FullText {
                            Layout.fillWidth: true
                            text: qsTr("Droits : %1").arg(row.modelData.rightsLabel)
                                  + (row.modelData.language ? " · " + row.modelData.language : "")
                                  + (row.modelData.category ? " · " + row.modelData.category : "")
                                  + (row.modelData.tagText ? " · #" + row.modelData.tags.join(" #") : "")
                            color: row.modelData.rights === "unknown" ? Theme.warn : Theme.textDim
                            font.pixelSize: 10
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                        }
                    }

                    LButton {
                        text: row.modelData.favorite ? "★" : "☆"
                        implicitWidth: 28
                        implicitHeight: 28
                        font.pixelSize: 15
                        hint: row.modelData.favorite ? qsTr("Retirer des favoris") : qsTr("Marquer en favori")
                        active: row.modelData.favorite
                        accent: Theme.preview
                        onClicked: Catalog.toggleFavorite(row.modelData.kind, row.modelData.id)
                    }

                    LButton {
                        text: "+"
                        implicitWidth: 28
                        implicitHeight: 28
                        font.pixelSize: 17
                        hint: qsTr("Ajouter au déroulé, après l'élément sélectionné")
                        enabled: row.modelData.addable && Live.serviceOpen
                        disabledReason: row.modelData.addable ? qsTr("Ouvrez ou créez d'abord un service")
                                                              : qsTr("Un modèle se remplit dans l'onglet Titres avant d'être ajouté : sélectionnez-le, puis « Ouvrir dans Titres »")
                        onClicked: root.tell(Catalog.addToRundown(row.modelData.kind, row.modelData.id))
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
                text: Catalog.query.length > 0 || Catalog.favoritesOnly || Catalog.tag.length > 0
                      ? qsTr("Aucun contenu ne correspond à ces critères.")
                      : qsTr("La bibliothèque est vide. Importez un chant ou un média, ou gardez un élément du déroulé avec « Garder ».")
            }
        }

        // Fiche du contenu choisi : ses repères, pour le retrouver plus tard.
        ColumnLayout {
            Layout.fillWidth: true
            visible: root.hasSelection
            spacing: 4

            Text {
                Layout.fillWidth: true
                text: qsTr("Mots-clés, séparés par des virgules")
                color: Theme.textDim
                font.pixelSize: Theme.fontSmall
            }
            BoundField {
                objectName: "contentTagsField"
                Layout.fillWidth: true
                placeholderText: qsTr("Noël, enfants, accueil")
                value: root.selected.tagText || ""
                onCommit: (text) => Catalog.setTags(root.selectedKind, root.selectedId, text)
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                BoundField {
                    objectName: "contentLanguageField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Langue")
                    value: root.selected.language || ""
                    onCommit: (text) => Catalog.setLanguage(root.selectedKind, root.selectedId, text)
                }
                BoundField {
                    objectName: "contentCategoryField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Catégorie")
                    value: root.selected.category || ""
                    onCommit: (text) => Catalog.setCategory(root.selectedKind, root.selectedId, text)
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                LButton {
                    objectName: "contentAddButton"
                    Layout.fillWidth: true
                    visible: root.selected.addable === true
                    text: qsTr("Ajouter au déroulé")
                    primary: enabled
                    accent: Theme.preview
                    enabled: Live.serviceOpen
                    disabledReason: qsTr("Ouvrez ou créez d'abord un service")
                    onClicked: root.tell(Catalog.addToRundown(root.selectedKind, root.selectedId))
                }
                LButton {
                    Layout.fillWidth: true
                    visible: root.selected.kind === "template"
                    text: qsTr("Ouvrir dans Titres")
                    hint: qsTr("Remplir les textes de ce modèle et voir son animation")
                    onClicked: root.templateRequested(root.selectedId)
                }
                LButton {
                    visible: root.selected.kept === true
                    text: qsTr("Retirer")
                    hint: qsTr("Retirer cet élément gardé de la bibliothèque ; les services qui l'utilisent déjà ne changent pas")
                    onClicked: root.removeKeptRequested(root.selectedId, root.selected.title || "")
                }
            }
        }

        Text {
            objectName: "contentReport"
            Layout.fillWidth: true
            visible: root.report.length > 0
            text: root.report
            color: root.reportFailed ? Theme.warn : Theme.ok
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }
    }
}
