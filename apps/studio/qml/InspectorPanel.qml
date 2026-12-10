import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Inspecteur : propriétés de l'élément et de la diapositive sélectionnés,
// puis de l'objet choisi sur la diapositive (texte, taille, position…).
// Chaque modification est enregistrée aussitôt et peut être annulée.
Panel {
    id: root

    title: qsTr("Inspecteur")

    readonly property int item: Live.selectedItem
    readonly property int slide: Live.selectedSlide
    // Live.revision figure dans les liaisons pour suivre chaque modification.
    readonly property var itemInfo: (Live.revision, item >= 0 ? Studio.itemInfo(item) : ({}))
    readonly property var slideInfo: (Live.revision, item >= 0 && slide >= 0 ? Studio.slideInfo(item, slide) : ({}))
    readonly property var objects: slideInfo.objects || []
    property string selectedObjectId: ""
    readonly property var selectedObject: objects.find(object => object.id === selectedObjectId) || null
    readonly property var current: selectedObject || ({})
    readonly property bool currentTextual: current.type === "text" || current.type === "countdown"

    // Change de diapositive : on repart du premier objet.
    onSlideInfoChanged: {
        const list = (slideInfo && slideInfo.objects) || []
        if (!list.some(object => object.id === selectedObjectId))
            selectedObjectId = list.length > 0 ? list[0].id : ""
    }

    function objectLabel(object) {
        if (object.type === "countdown")
            return qsTr("Compte à rebours")
        if (object.type === "image")
            return qsTr("Image")
        if (object.type === "shape")
            return qsTr("Forme")
        const role = object.role === "title" ? qsTr("Titre") : (object.role === "caption" ? qsTr("Légende") : qsTr("Texte"))
        const excerpt = (object.text || "").replace(/\n/g, " ")
        return role + (excerpt.length > 0 ? " — " + excerpt : "")
    }

    function percent(value) {
        return String(Math.round((value || 0) * 1000) / 10)
    }

    function setObject(changes) {
        if (root.selectedObject)
            Studio.updateObject(root.item, root.slide, root.selectedObjectId, changes)
    }

    function setGeometry(key, text) {
        const number = parseFloat(String(text).replace(",", "."))
        if (isNaN(number))
            return
        // Fixer une coordonnée fige les quatre : l'objet quitte le placement automatique.
        const object = root.selectedObject
        const geometry = { x: object.x, y: object.y, w: object.w, h: object.h }
        geometry[key] = Math.max(0, Math.min(100, number)) / 100
        root.setObject(geometry)
    }

    component Caption: Text {
        color: Theme.textDim
        font.pixelSize: Theme.fontSmall
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
    }

    component Heading: Text {
        color: Theme.text
        font.pixelSize: Theme.fontBase
        font.weight: Font.DemiBold
        Layout.fillWidth: true
        Layout.topMargin: 4
    }

    ScrollView {
        id: scroll
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        // Le bas de l'inspecteur ne doit pas sembler coupé : la barre reste visible quand il y a une suite.
        ScrollBar.vertical.policy: contentHeight > height + 1 ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded

        ColumnLayout {
            width: scroll.availableWidth - (scroll.contentHeight > scroll.height + 1 ? 12 : 0)
            spacing: 6

            Caption {
                visible: root.item < 0
                text: qsTr("Sélectionnez un élément du déroulé pour voir et modifier ses propriétés.")
            }

            // --- Élément -------------------------------------------------------------
            ColumnLayout {
                visible: root.item >= 0
                Layout.fillWidth: true
                spacing: 6

                Heading { text: qsTr("Élément — %1").arg(root.itemInfo.kindLabel || "") }

                Caption { text: qsTr("Titre") }
                BoundField {
                    Layout.fillWidth: true
                    value: root.itemInfo.title || ""
                    onCommit: (text) => Studio.setItemField(root.item, "title", text)
                }

                Caption {
                    visible: (root.itemInfo.rightsLabel || "").length > 0
                    text: qsTr("Droits : %1").arg(root.itemInfo.rightsLabel || "")
                }

                Caption { visible: root.itemInfo.kind !== "section"; text: qsTr("Thème") }
                LComboBox {
                    id: themeBox
                    visible: root.itemInfo.kind !== "section"
                    Layout.fillWidth: true
                    textRole: "name"
                    valueRole: "themeId"
                    model: {
                        const rows = [{ themeId: "", name: qsTr("Thème du service") }]
                        for (let i = 0; i < Studio.themes.count; ++i) {
                            const theme = Studio.themes.get(i)
                            rows.push({ themeId: theme.themeId, name: theme.name })
                        }
                        return rows
                    }
                    // La liste se cale sur le thème de l'élément sélectionné.
                    readonly property string wanted: root.itemInfo.themeId || ""
                    onWantedChanged: currentIndex = Math.max(0, indexOfValue(wanted))
                    onModelChanged: currentIndex = Math.max(0, indexOfValue(wanted))
                    onActivated: Studio.setItemField(root.item, "themeId", currentValue)
                }

                LCheck {
                    visible: root.itemInfo.kind !== "section"
                    text: qsTr("Masquer : « Suivant » saute cet élément")
                    checked: root.itemInfo.hidden === true
                    onToggled: Studio.setItemHidden(root.item, checked)
                }

                LCheck {
                    visible: root.itemInfo.kind === "media" && root.itemInfo.mediaKind !== "image"
                    text: qsTr("Lecture automatique à la mise à l'antenne")
                    checked: root.itemInfo.autoplay === true
                    onToggled: Studio.setItemField(root.item, "autoplay", checked)
                }

                LCheck {
                    visible: root.itemInfo.kind === "media" && root.itemInfo.mediaKind !== "image"
                    text: qsTr("Lire en boucle")
                    checked: root.itemInfo.loop === true
                    onToggled: Studio.setItemField(root.item, "loop", checked)
                }

                Caption { visible: root.itemInfo.kind === "countdown"; text: qsTr("Durée du compte à rebours (secondes)") }
                BoundField {
                    visible: root.itemInfo.kind === "countdown"
                    Layout.fillWidth: true
                    value: String(root.itemInfo.seconds || 0)
                    validator: IntValidator { bottom: 1; top: 86400 }
                    onCommit: (text) => Studio.setItemField(root.item, "seconds", parseInt(text))
                }

                Caption { text: qsTr("Notes de régie") }
                BoundArea {
                    Layout.fillWidth: true
                    implicitHeight: 62
                    value: root.itemInfo.notes || ""
                    placeholderText: qsTr("Visibles de la régie et, à défaut de notes de diapositive, du retour scène")
                    onCommit: (text) => Studio.setItemField(root.item, "notes", text)
                }
            }

            // --- Diapositive -----------------------------------------------------------
            ColumnLayout {
                visible: root.item >= 0 && root.slide >= 0
                Layout.fillWidth: true
                spacing: 6

                Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.border; Layout.topMargin: 6 }
                Heading { text: qsTr("Diapositive %1").arg(root.slide + 1) }

                Caption {
                    visible: (root.slideInfo.missingMedia || []).length > 0
                    color: Theme.error
                    text: qsTr("Média manquant : %1").arg((root.slideInfo.missingMedia || []).join(", "))
                }

                Caption { text: qsTr("Repère") }
                BoundField {
                    Layout.fillWidth: true
                    value: root.slideInfo.label || ""
                    onCommit: (text) => Studio.setSlideField(root.item, root.slide, "label", text)
                }

                Caption { text: qsTr("Notes de scène") }
                BoundArea {
                    Layout.fillWidth: true
                    implicitHeight: 62
                    value: root.slideInfo.notes || ""
                    placeholderText: qsTr("Affichées au présentateur sur le retour scène")
                    onCommit: (text) => Studio.setSlideField(root.item, root.slide, "notes", text)
                }

                Caption { text: qsTr("Fond") }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    LButton {
                        Layout.fillWidth: true
                        text: qsTr("Thème")
                        active: root.slideInfo.backgroundType === "theme"
                        onClicked: Studio.setSlideBackground(root.item, root.slide, { type: "theme" })
                    }

                    LButton {
                        Layout.fillWidth: true
                        text: qsTr("Couleur")
                        active: root.slideInfo.backgroundType === "color"
                        onClicked: Studio.setSlideBackground(root.item, root.slide, { type: "color", color: "#000000" })
                    }

                    BoundField {
                        Layout.preferredWidth: 84
                        visible: root.slideInfo.backgroundType === "color"
                        value: (root.slideInfo.background || {}).color || "#000000"
                        validator: RegularExpressionValidator { regularExpression: /^#[0-9a-fA-F]{6}$/ }
                        onCommit: (text) => Studio.setSlideBackground(root.item, root.slide, { type: "color", color: text })
                    }
                }

                Caption {
                    visible: root.slideInfo.backgroundType === "media"
                    text: qsTr("Fond média : %1").arg((root.slideInfo.background || {}).mediaName || "")
                }

                // --- Objets -----------------------------------------------------------------
                Heading { text: qsTr("Objets") }

                Repeater {
                    model: root.objects

                    Rectangle {
                        id: objectRow

                        required property var modelData

                        Layout.fillWidth: true
                        implicitHeight: 26
                        radius: Theme.radius
                        color: root.selectedObjectId === modelData.id
                               ? Qt.rgba(Theme.selection.r, Theme.selection.g, Theme.selection.b, 0.22) : Theme.panelAlt
                        border.width: 1
                        border.color: root.selectedObjectId === modelData.id ? Theme.selection : Theme.border

                        Text {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            verticalAlignment: Text.AlignVCenter
                            text: root.objectLabel(objectRow.modelData)
                            color: Theme.text
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideRight
                        }

                        TapHandler { onTapped: root.selectedObjectId = objectRow.modelData.id }
                    }
                }

                Caption {
                    visible: root.objects.length === 0
                    text: qsTr("Aucun objet sur cette diapositive.")
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 6

                    LButton {
                        text: qsTr("+ Texte")
                        onClicked: root.selectedObjectId = Studio.addObject(root.item, root.slide, "text", "")
                    }

                    LButton {
                        text: qsTr("+ Forme")
                        onClicked: root.selectedObjectId = Studio.addObject(root.item, root.slide, "shape", "")
                    }

                    LButton {
                        text: "▲"
                        implicitWidth: 28
                        hint: qsTr("Passer l'objet devant")
                        enabled: root.selectedObject !== null
                        disabledReason: qsTr("Sélectionnez un objet")
                        onClicked: Studio.reorderObject(root.item, root.slide, root.selectedObjectId, 1)
                    }

                    LButton {
                        text: "▼"
                        implicitWidth: 28
                        hint: qsTr("Passer l'objet derrière")
                        enabled: root.selectedObject !== null
                        disabledReason: qsTr("Sélectionnez un objet")
                        onClicked: Studio.reorderObject(root.item, root.slide, root.selectedObjectId, -1)
                    }

                    LButton {
                        text: qsTr("Supprimer")
                        enabled: root.selectedObject !== null
                        disabledReason: qsTr("Sélectionnez un objet")
                        onClicked: Studio.removeObject(root.item, root.slide, root.selectedObjectId)
                    }
                }

                // --- Propriétés de l'objet sélectionné -----------------------------------------
                ColumnLayout {
                    visible: root.selectedObject !== null
                    Layout.fillWidth: true
                    spacing: 6

                    Caption { visible: root.current.type === "text"; text: qsTr("Texte") }
                    BoundArea {
                        visible: root.current.type === "text"
                        Layout.fillWidth: true
                        implicitHeight: 96
                        value: root.current.text || ""
                        onCommit: (text) => root.setObject({ text: text })
                    }

                    RowLayout {
                        visible: root.currentTextual
                        Layout.fillWidth: true
                        spacing: 6

                        ColumnLayout {
                            spacing: 2
                            Caption { text: qsTr("Taille") }
                            BoundField {
                                Layout.preferredWidth: 64
                                value: String(root.current.size || "")
                                validator: IntValidator { bottom: 8; top: 600 }
                                onCommit: (text) => root.setObject({ size: parseInt(text) })
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Caption { text: qsTr("Graisse") }
                            LComboBox {
                                Layout.fillWidth: true
                                textRole: "label"
                                valueRole: "weight"
                                model: [
                                    { weight: 400, label: qsTr("Normal") },
                                    { weight: 600, label: qsTr("Demi-gras") },
                                    { weight: 700, label: qsTr("Gras") },
                                    { weight: 800, label: qsTr("Extra-gras") }
                                ]
                                readonly property int wanted: root.current.weight || 600
                                onWantedChanged: currentIndex = Math.max(0, indexOfValue(wanted <= 500 ? 400 : (wanted < 700 ? 600 : (wanted < 800 ? 700 : 800))))
                                onActivated: root.setObject({ weight: currentValue })
                            }
                        }
                    }

                    RowLayout {
                        visible: root.currentTextual
                        Layout.fillWidth: true
                        spacing: 6

                        Repeater {
                            model: [
                                { key: "left", label: qsTr("Gauche") },
                                { key: "center", label: qsTr("Centre") },
                                { key: "right", label: qsTr("Droite") }
                            ]

                            LButton {
                                required property var modelData
                                Layout.fillWidth: true
                                text: modelData.label
                                active: (root.selectedObject || {}).align === modelData.key
                                onClicked: root.setObject({ align: modelData.key })
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        ColumnLayout {
                            visible: root.current.type !== "image"
                            spacing: 2
                            Caption { text: qsTr("Couleur") }
                            BoundField {
                                Layout.preferredWidth: 92
                                value: root.current.color || ""
                                validator: RegularExpressionValidator { regularExpression: /^#[0-9a-fA-F]{6}$/ }
                                onCommit: (text) => root.setObject({ color: text })
                            }
                        }

                        ColumnLayout {
                            spacing: 2
                            Caption { text: qsTr("Opacité (%)") }
                            BoundField {
                                Layout.preferredWidth: 72
                                value: root.percent(root.current.opacity === undefined ? 1 : root.current.opacity)
                                validator: DoubleValidator { bottom: 0; top: 100; decimals: 1 }
                                onCommit: (text) => root.setObject({ opacity: Math.max(0, Math.min(100, parseFloat(text.replace(",", ".")))) / 100 })
                            }
                        }

                        Item { Layout.fillWidth: true }
                    }

                    Caption { text: qsTr("Position et taille (% de l'écran) : X, Y, largeur, hauteur") }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Repeater {
                            model: ["x", "y", "w", "h"]

                            BoundField {
                                required property string modelData
                                Layout.fillWidth: true
                                value: root.percent((root.selectedObject || {})[modelData])
                                validator: DoubleValidator { bottom: 0; top: 100; decimals: 1 }
                                onCommit: (text) => root.setGeometry(modelData, text)
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        LButton {
                            Layout.fillWidth: true
                            text: qsTr("Placement du thème")
                            hint: qsTr("Rend la position et la taille de cet objet au thème")
                            enabled: (root.selectedObject || {}).autoPlaced === false
                            disabledReason: qsTr("Cet objet suit déjà le placement du thème")
                            onClicked: root.setObject({ x: null, y: null, w: null, h: null })
                        }

                        LButton {
                            Layout.fillWidth: true
                            text: qsTr("Style du thème")
                            hint: qsTr("Rend taille, graisse, couleur et alignement au thème")
                            visible: root.currentTextual
                            onClicked: root.setObject({ size: null, weight: null, color: null,
                                                        align: null, font: null, lineHeight: null })
                        }
                    }
                }
            }
        }
    }
}
