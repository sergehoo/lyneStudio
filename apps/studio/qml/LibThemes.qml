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
    onSelectedIdChanged: selectedShape = ""
    // Cadre choisi dans la liste des cadres du thème.
    property string selectedShape: ""
    readonly property var shapes: details.shapes || []
    readonly property var shape: {
        for (const entry of shapes) {
            if (entry.id === selectedShape)
                return entry
        }
        return null
    }
    // Le détail se relit à chaque changement d'un thème (pas seulement quand leur nombre change) : un réglage
    // fait ici se voit aussitôt dans les champs et les boutons.
    property int revision: 0
    Connections {
        target: Studio.themes
        function onDataChanged() { root.revision++ }
        function onModelReset() { root.revision++ }
        function onRowsInserted() { root.revision++ }
        function onRowsRemoved() { root.revision++ }
    }
    readonly property var details: (revision, Studio.themes.count, selectedId.length > 0 ? Studio.themeDetails(selectedId) : ({}))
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
            // Pendant le réglage d'un thème personnel, la grille se réduit à une rangée : la place va aux réglages.
            Layout.fillHeight: !root.editable
            Layout.preferredHeight: root.editable ? cellHeight + 4 : -1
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

                objectName: "themeTile-" + themeId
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

        // Aperçu du thème en cours de réglage, redessiné à chaque changement (le même rendu que les sorties).
        Rectangle {
            objectName: "themeEditorPreview"
            visible: root.editable
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: Math.min(parent.width, 150 * 16 / 9)
            Layout.preferredHeight: Layout.preferredWidth * 9 / 16
            color: "black"
            border.width: 2
            border.color: Theme.selection

            SlideView {
                anchors.fill: parent
                anchors.margins: 2
                slide: (root.revision, root.selectedId.length > 0 ? Studio.themePreview(root.selectedId) : ({}))
            }
        }

        ScrollView {
            id: editorScroll
            objectName: "themeEditor"
            visible: root.editable
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 120
            clip: true
            contentWidth: availableWidth

            ColumnLayout {
                id: editorColumn
                width: editorScroll.availableWidth - 12
                spacing: 6

                // Réglages rapides : nom, dégradé, titre, texte.
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    Caption { text: qsTr("Nom"); Layout.fillWidth: false; Layout.preferredWidth: 72 }
                    BoundField {
                        objectName: "themeNameField"
                        Layout.fillWidth: true
                        value: root.details.name || ""
                        onCommit: (text) => Studio.setThemeValue(root.selectedId, "name", text)
                    }
                }
                ColorPicker {
                    objectName: "themeFromColor"
                    Layout.fillWidth: true
                    label: qsTr("Fond haut")
                    allowTheme: false
                    allowAlpha: false
                    color: root.styleValue("background.from", root.styleValue("background.color", "#000000"))
                    onPicked: (value) => {
                        Studio.setThemeValue(root.selectedId, "background.type", "gradient")
                        Studio.setThemeValue(root.selectedId, "background.from", value)
                    }
                }
                ColorPicker {
                    objectName: "themeToColor"
                    Layout.fillWidth: true
                    label: qsTr("Fond bas")
                    allowTheme: false
                    allowAlpha: false
                    color: root.styleValue("background.to", root.styleValue("background.color", "#000000"))
                    onPicked: (value) => {
                        Studio.setThemeValue(root.selectedId, "background.type", "gradient")
                        Studio.setThemeValue(root.selectedId, "background.to", value)
                    }
                }
                ColorPicker {
                    objectName: "themeTitleColor"
                    Layout.fillWidth: true
                    label: qsTr("Titre")
                    allowTheme: false
                    allowAlpha: false
                    color: root.styleValue("text.title.color", "#ffffff")
                    onPicked: (value) => Studio.setThemeValue(root.selectedId, "text.title.color", value)
                }
                ValueControl {
                    objectName: "themeTitleSize"
                    entryName: "themeTitleSizeField"
                    Layout.fillWidth: true
                    label: qsTr("Taille titre")
                    value: root.styleValue("text.title.size", 112)
                    from: 8; to: 400; step: 4; unit: "px"
                    onEdited: (v) => Studio.setThemeValue(root.selectedId, "text.title.size", Math.round(v))
                }
                ColorPicker {
                    objectName: "themeBodyColor"
                    Layout.fillWidth: true
                    label: qsTr("Texte")
                    allowTheme: false
                    allowAlpha: false
                    color: root.styleValue("text.body.color", "#ffffff")
                    onPicked: (value) => Studio.setThemeValue(root.selectedId, "text.body.color", value)
                }
                ValueControl {
                    objectName: "themeBodySize"
                    entryName: "themeBodySizeField"
                    Layout.fillWidth: true
                    label: qsTr("Taille texte")
                    value: root.styleValue("text.body.size", 78)
                    from: 8; to: 400; step: 2; unit: "px"
                    onEdited: (v) => Studio.setThemeValue(root.selectedId, "text.body.size", Math.round(v))
                }

                // Image de fond : posée sur le dégradé, qui reste visible autour (Ajuster) ou au travers (opacité).
                Text {
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    text: qsTr("Image de fond")
                    color: Theme.text
                    font.pixelSize: Theme.fontBase
                    font.weight: Font.DemiBold
                }
                LComboBox {
                    id: imageBox
                    objectName: "themeImageBox"
                    Layout.fillWidth: true
                    readonly property var image: root.details.backgroundImage || ({})
                    readonly property var choices: (Studio.media.count, Studio.imageChoices())
                    textRole: "name"
                    valueRole: "mediaId"
                    model: [{ mediaId: "", name: qsTr("Aucune image") }].concat(choices)
                    readonly property string wanted: image.mediaId || ""
                    onWantedChanged: currentIndex = Math.max(0, indexOfValue(wanted))
                    onModelChanged: currentIndex = Math.max(0, indexOfValue(wanted))
                    Component.onCompleted: currentIndex = Math.max(0, indexOfValue(wanted))
                    onActivated: Studio.setThemeBackgroundImage(root.selectedId, currentValue)
                }
                Caption {
                    visible: imageBox.choices.length === 0
                    text: qsTr("Aucune image dans la bibliothèque : importez-en une, ou choisissez un fond dans Médias › « Fonds Lyne… ».")
                }
                Caption {
                    objectName: "themeImageMissing"
                    visible: imageBox.image.missing === true
                    color: Theme.error
                    text: qsTr("Image introuvable : le public voit le dégradé seul. Reliez le fichier dans l'onglet Médias.")
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Repeater {
                        model: [{ key: "cover", label: qsTr("Remplir") }, { key: "contain", label: qsTr("Ajuster") },
                                { key: "stretch", label: qsTr("Étirer") }]
                        LButton {
                            required property var modelData
                            objectName: "themeFit-" + modelData.key
                            Layout.fillWidth: true
                            text: modelData.label
                            active: (imageBox.image.fit || "cover") === modelData.key && (imageBox.image.mediaId || "").length > 0
                            enabled: (imageBox.image.mediaId || "").length > 0
                            disabledReason: qsTr("Choisissez d'abord une image")
                            hint: modelData.key === "cover" ? qsTr("L'image couvre tout l'écran, quitte à être rognée")
                                : (modelData.key === "contain" ? qsTr("L'image entière, le dégradé du thème autour")
                                                               : qsTr("L'image étirée aux proportions de l'écran"))
                            onClicked: Studio.setThemeBackgroundImageOption(root.selectedId, "fit", modelData.key)
                        }
                    }
                }
                ValueControl {
                    objectName: "themeImageOpacity"
                    entryName: "themeImageOpacityField"
                    Layout.fillWidth: true
                    label: qsTr("Opacité")
                    value: Math.round((imageBox.image.opacity === undefined ? 1 : imageBox.image.opacity) * 100)
                    from: 5; to: 100; step: 5; unit: "%"
                    canEdit: (imageBox.image.mediaId || "").length > 0
                    disabledReason: qsTr("Choisissez d'abord une image")
                    onEdited: (v) => Studio.setThemeBackgroundImageOption(root.selectedId, "opacity", v / 100)
                }

                // Cadres : bandeaux, encadrés, bandes, dans l'ordre d'empilement (le premier est le plus bas).
                Text {
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    text: qsTr("Cadres")
                    color: Theme.text
                    font.pixelSize: Theme.fontBase
                    font.weight: Font.DemiBold
                }
                Caption {
                    visible: root.shapes.length === 0
                    text: qsTr("Aucun cadre. « + Cadre » pose un bandeau en bas de l'écran, à régler ensuite ici.")
                }
                Repeater {
                    model: root.shapes
                    RowLayout {
                        id: shapeRow
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        spacing: 4

                        Rectangle {
                            Layout.preferredWidth: 18
                            Layout.preferredHeight: 18
                            radius: 3
                            color: shapeRow.modelData.color
                            opacity: Math.max(0.25, shapeRow.modelData.opacity)
                            border.width: 1
                            border.color: Theme.border
                        }
                        LButton {
                            objectName: "themeShape-" + shapeRow.modelData.number
                            Layout.fillWidth: true
                            text: qsTr("Cadre %1").arg(shapeRow.modelData.number)
                                  + (shapeRow.modelData.overText ? qsTr(" · sur le texte") : "")
                            active: root.selectedShape === shapeRow.modelData.id
                            hint: qsTr("Régler ce cadre")
                            onClicked: root.selectedShape = shapeRow.modelData.id
                        }
                        LButton {
                            objectName: "themeShapeDown-" + shapeRow.modelData.number
                            text: "▼"
                            enabled: shapeRow.index > 0
                            disabledReason: qsTr("Déjà le plus bas (juste au-dessus de l'image de fond)")
                            hint: qsTr("Descendre : sous le cadre précédent")
                            onClicked: Studio.moveThemeShape(root.selectedId, shapeRow.modelData.id, -1)
                        }
                        LButton {
                            objectName: "themeShapeUp-" + shapeRow.modelData.number
                            text: "▲"
                            enabled: shapeRow.index < root.shapes.length - 1
                            disabledReason: qsTr("Déjà le plus haut")
                            hint: qsTr("Monter : au-dessus du cadre suivant")
                            onClicked: Studio.moveThemeShape(root.selectedId, shapeRow.modelData.id, +1)
                        }
                        LButton {
                            objectName: "themeShapeRemove-" + shapeRow.modelData.number
                            text: "✕"
                            hint: qsTr("Retirer ce cadre du thème")
                            onClicked: {
                                if (root.selectedShape === shapeRow.modelData.id)
                                    root.selectedShape = ""
                                Studio.removeThemeShape(root.selectedId, shapeRow.modelData.id)
                            }
                        }
                    }
                }
                LButton {
                    objectName: "themeAddShape"
                    Layout.fillWidth: true
                    text: qsTr("+ Cadre")
                    hint: qsTr("Ajouter un cadre (un bandeau en bas de l'écran), à régler ensuite")
                    enabled: root.shapes.length < 12
                    disabledReason: qsTr("Douze cadres au plus par thème")
                    onClicked: {
                        const id = Studio.addThemeShape(root.selectedId)
                        if (id.length > 0)
                            root.selectedShape = id
                    }
                }

                // Réglages du cadre choisi.
                ColumnLayout {
                    objectName: "themeShapeSettings"
                    visible: root.shape !== null
                    Layout.fillWidth: true
                    spacing: 4

                    Repeater {
                        model: [{ key: "x", label: qsTr("Gauche") }, { key: "y", label: qsTr("Haut") },
                                { key: "w", label: qsTr("Largeur") }, { key: "h", label: qsTr("Hauteur") }]
                        ValueControl {
                            required property var modelData
                            objectName: "themeShape-" + modelData.key
                            Layout.fillWidth: true
                            label: modelData.label
                            value: root.shape ? Math.round((root.shape[modelData.key] || 0) * 1000) / 10 : 0
                            from: modelData.key === "w" || modelData.key === "h" ? 1 : 0
                            to: modelData.key === "w" || modelData.key === "h" ? 100 : 99
                            step: 1; decimals: 1; unit: "%"
                            onEdited: (v) => Studio.setThemeShapeValue(root.selectedId, root.selectedShape, modelData.key, v / 100)
                        }
                    }
                    ColorPicker {
                        objectName: "themeShapeColor"
                        Layout.fillWidth: true
                        label: qsTr("Couleur")
                        allowTheme: false
                        allowAlpha: false
                        color: root.shape ? root.shape.color : "#000000"
                        onPicked: (value) => Studio.setThemeShapeValue(root.selectedId, root.selectedShape, "color", value)
                    }
                    ValueControl {
                        objectName: "themeShapeOpacity"
                        Layout.fillWidth: true
                        label: qsTr("Opacité")
                        value: root.shape ? Math.round(root.shape.opacity * 100) : 100
                        from: 0; to: 100; step: 5; unit: "%"
                        onEdited: (v) => Studio.setThemeShapeValue(root.selectedId, root.selectedShape, "opacity", v / 100)
                    }
                    ValueControl {
                        objectName: "themeShapeRadius"
                        Layout.fillWidth: true
                        label: qsTr("Coins")
                        value: root.shape ? root.shape.radius : 0
                        from: 0; to: 200; step: 4; unit: "px"
                        onEdited: (v) => Studio.setThemeShapeValue(root.selectedId, root.selectedShape, "radius", v)
                    }
                    ColorPicker {
                        objectName: "themeShapeBorderColor"
                        Layout.fillWidth: true
                        label: qsTr("Bordure")
                        allowTheme: false
                        allowAlpha: false
                        color: root.shape ? root.shape.borderColor : "#ffffff"
                        onPicked: (value) => Studio.setThemeShapeValue(root.selectedId, root.selectedShape, "borderColor", value)
                    }
                    ValueControl {
                        objectName: "themeShapeBorderWidth"
                        Layout.fillWidth: true
                        label: qsTr("Épaisseur")
                        value: root.shape ? root.shape.borderWidth : 0
                        from: 0; to: 40; step: 1; unit: "px"
                        onEdited: (v) => Studio.setThemeShapeValue(root.selectedId, root.selectedShape, "borderWidth", v)
                    }
                    LCheck {
                        objectName: "themeShapeOverText"
                        Layout.fillWidth: true
                        text: qsTr("Au-dessus du texte (logo, encadré posé sur le texte)")
                        checked: root.shape ? root.shape.overText === true : false
                        onToggled: Studio.setThemeShapeValue(root.selectedId, root.selectedShape, "overText", checked)
                    }
                    LComboBox {
                        objectName: "themeShapeLayout"
                        Layout.fillWidth: true
                        textRole: "label"
                        valueRole: "key"
                        model: [{ key: "", label: qsTr("Sur toutes les diapositives") }, { key: "lyrics", label: qsTr("Seulement sur les chants") },
                                { key: "scripture", label: qsTr("Seulement sur les versets") }, { key: "announcement", label: qsTr("Seulement sur les annonces") },
                                { key: "countdown", label: qsTr("Seulement sur les comptes à rebours") }, { key: "title", label: qsTr("Seulement sur les titres") },
                                { key: "media", label: qsTr("Seulement sur les médias") }]
                        readonly property string wanted: root.shape ? (root.shape.layout || "") : ""
                        onWantedChanged: currentIndex = Math.max(0, indexOfValue(wanted))
                        Component.onCompleted: currentIndex = Math.max(0, indexOfValue(wanted))
                        onActivated: Studio.setThemeShapeValue(root.selectedId, root.selectedShape, "layout", currentValue)
                    }
                }
            }
        }
    }
}
