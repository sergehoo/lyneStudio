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

    signal workspaceRequested(string name)

    readonly property int item: Live.selectedItem
    readonly property int slide: Live.selectedSlide
    // Live.revision figure dans les liaisons pour suivre chaque modification.
    readonly property var itemInfo: (Live.revision, item >= 0 ? Studio.itemInfo(item) : ({}))
    readonly property var slideInfo: (Live.revision, item >= 0 && slide >= 0 ? Studio.slideInfo(item, slide) : ({}))
    readonly property var objects: slideInfo.objects || []
    // L'objet choisi est le même ici et dans la scène de la zone Édition.
    property string selectedObjectId: ""
    onSelectedObjectIdChanged: RegieView.selectedObjectId = selectedObjectId
    Connections {
        target: RegieView
        function onSelectedObjectIdChanged() { root.selectedObjectId = RegieView.selectedObjectId }
    }
    readonly property var bg: slideInfo.background || ({})
    // Les couleurs du thème de l'élément, proposées dans chaque palette.
    readonly property var themeColors: (Live.revision, item >= 0 ? Studio.themeColorsFor(item) : [])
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
        if (object.type === "video")
            return qsTr("Vidéo")
        if (object.type === "shape")
            return qsTr("Forme")
        const role = object.role === "title" ? qsTr("Titre") : (object.role === "caption" ? qsTr("Légende") : qsTr("Texte"))
        const excerpt = (object.text || "").replace(/\n/g, " ")
        return role + (excerpt.length > 0 ? " — " + excerpt : "")
    }

    function percent(value) {
        return String(Math.round((value || 0) * 1000) / 10)
    }

    function seconds(milliseconds) {
        return String(Math.round((milliseconds || 0) / 100) / 10)
    }

    function milliseconds(text) {
        const value = parseFloat(String(text).replace(",", "."))
        return isNaN(value) ? 0 : Math.round(Math.max(0, value) * 1000)
    }

    // Le mouvement se retouche champ par champ : le reste de sa description est gardé.
    function setMotion(changes) {
        const now = root.current.motion || {}
        const motion = { "in": now["in"] || "none", out: now.out || "none", durationMs: now.durationMs || 600,
                         delayMs: now.delayMs || 0, holdMs: now.holdMs || 0 }
        root.setObject({ motion: Object.assign(motion, changes) })
    }

    // Ce réglage a-t-il été fait à la main sur cet objet (sinon il vient du thème) ?
    function explicit(key) {
        return ((root.current.explicit) || []).indexOf(key) >= 0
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
                    Layout.fillWidth: true   // le libellé passe à la ligne plutôt que d'élargir l'inspecteur
                    visible: root.itemInfo.kind !== "section"
                    text: qsTr("Masquer : « Suivant » saute cet élément")
                    checked: root.itemInfo.hidden === true
                    onToggled: Studio.setItemHidden(root.item, checked)
                }

                LCheck {
                    Layout.fillWidth: true   // le libellé passe à la ligne plutôt que d'élargir l'inspecteur
                    visible: root.itemInfo.kind === "media" && root.itemInfo.mediaKind !== "image"
                    text: qsTr("Lecture automatique à l'envoi au programme")
                    checked: root.itemInfo.autoplay === true
                    onToggled: Studio.setItemField(root.item, "autoplay", checked)
                }

                LCheck {
                    Layout.fillWidth: true   // le libellé passe à la ligne plutôt que d'élargir l'inspecteur
                    visible: root.itemInfo.kind === "media" && root.itemInfo.mediaKind !== "image"
                    text: qsTr("Lire en boucle")
                    checked: root.itemInfo.loop === true
                    onToggled: Studio.setItemField(root.item, "loop", checked)
                }

                // Un passage biblique : ce qu'il garde (traduction, référence, provenance) et s'il tient dans son thème.
                ColumnLayout {
                    objectName: "inspectorScripture"
                    visible: root.itemInfo.kind === "bible"
                    Layout.fillWidth: true
                    spacing: 4

                    Caption { text: qsTr("Passage") }
                    FullText {
                        Layout.fillWidth: true
                        text: (root.itemInfo.reference || "") + " · " + (root.itemInfo.translationName || root.itemInfo.abbreviation || "")
                        color: Theme.text
                        font.pixelSize: Theme.fontBase
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                    FullText {
                        Layout.fillWidth: true
                        text: qsTr("Source : %1 · conditions : %2")
                                  .arg((root.itemInfo.source || "").length > 0 ? root.itemInfo.source : qsTr("non renseignée"))
                                  .arg((root.itemInfo.license || "").length > 0 ? root.itemInfo.license : qsTr("non renseignées"))
                        color: Theme.textDim
                        font.pixelSize: Theme.fontSmall
                        wrapMode: Text.Wrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                    }
                    Text {
                        objectName: "inspectorScriptureFit"
                        Layout.fillWidth: true
                        text: (root.itemInfo.overflowing || 0) > 0
                              ? qsTr("%n diapositive(s) trop pleine(s) pour ce thème : le texte y serait réduit.", "", root.itemInfo.overflowing)
                              : qsTr("Chaque diapositive tient à la taille du texte du thème.")
                        color: (root.itemInfo.overflowing || 0) > 0 ? Theme.warn : Theme.textDim
                        font.pixelSize: Theme.fontSmall
                        wrapMode: Text.Wrap
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        LButton {
                            objectName: "inspectorBibleEditButton"
                            Layout.fillWidth: true
                            text: qsTr("Reprendre…")
                            hint: qsTr("Rouvre ce passage dans l'espace Bible avec sa traduction, sa référence et sa mise en page")
                            enabled: root.itemInfo.translationInstalled === true
                            disabledReason: qsTr("La traduction de ce passage n'est plus installée sur ce poste")
                            onClicked: {
                                const result = Bible.editItem(root.item)
                                if (result.ok)
                                    root.workspaceRequested("bible")
                            }
                        }
                        LButton {
                            objectName: "inspectorReflowButton"
                            Layout.fillWidth: true
                            text: qsTr("Remettre en page")
                            hint: qsTr("Redécoupe le passage pour la taille de texte de son thème ; une étape à annuler")
                            enabled: root.itemInfo.intact === true && root.itemInfo.translationInstalled === true
                            disabledReason: root.itemInfo.intact !== true
                                            ? qsTr("Diapositives retouchées à la main : reprenez le passage dans l'espace Bible pour le refaire")
                                            : qsTr("La traduction de ce passage n'est plus installée sur ce poste")
                            onClicked: Studio.reflowItem(root.item)
                        }
                    }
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

            // --- Clip d'une séquence de montage --------------------------------------------
            ColumnLayout {
                visible: root.itemInfo.kind === "sequence"
                Layout.fillWidth: true
                spacing: 6

                Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.border; Layout.topMargin: 6 }
                Heading { text: qsTr("Clip") }
                Text {
                    Layout.fillWidth: true
                    visible: RegieView.selectedClipId.length === 0
                    text: qsTr("Choisissez un clip dans la timeline pour régler son opacité, son échelle, sa position, son volume, ses fondus et ses images clés.")
                    color: Theme.textDim
                    font.pixelSize: Theme.fontSmall
                    wrapMode: Text.WordWrap
                }
                ClipInspector {
                    Layout.fillWidth: true
                    visible: RegieView.selectedClipId.length > 0
                    item: root.item
                    clipId: RegieView.selectedClipId
                }
            }

            // --- Diapositive -----------------------------------------------------------
            ColumnLayout {
                visible: root.item >= 0 && root.slide >= 0 && root.itemInfo.kind !== "sequence"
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

                Caption { text: qsTr("Fond de la diapositive") }
                Flow {
                    Layout.fillWidth: true
                    spacing: 6

                    LButton {
                        objectName: "backgroundThemeButton"
                        text: qsTr("Thème")
                        hint: qsTr("Le fond du thème du service (ou de l'élément)")
                        active: root.slideInfo.backgroundType === "theme"
                        onClicked: Studio.setSlideBackground(root.item, root.slide, { type: "theme" })
                    }

                    LButton {
                        objectName: "backgroundColorButton"
                        text: qsTr("Couleur")
                        active: root.slideInfo.backgroundType === "color"
                        onClicked: Studio.setSlideBackground(root.item, root.slide, { type: "color", color: "#000000" })
                    }

                    LButton {
                        objectName: "backgroundGradientButton"
                        text: qsTr("Dégradé")
                        active: root.slideInfo.backgroundType === "gradient"
                        onClicked: Studio.setSlideBackground(root.item, root.slide, { type: "gradient", from: "#16335c", to: "#050a14" })
                    }

                    LButton {
                        objectName: "backgroundMediaButton"
                        text: qsTr("Média")
                        hint: qsTr("Une image ou une vidéo de la bibliothèque : choisissez-la dans l'onglet Médias, puis « Utiliser en fond de diapositive »")
                        active: root.slideInfo.backgroundType === "media"
                        enabled: root.slideInfo.backgroundType === "media"
                        disabledReason: qsTr("Choisissez le média dans l'onglet Médias de la bibliothèque, puis « Utiliser en fond de diapositive »")
                    }
                }

                // Couleur unie.
                ColorPicker {
                    objectName: "backgroundColorPicker"
                    visible: root.slideInfo.backgroundType === "color"
                    Layout.fillWidth: true
                    label: qsTr("Couleur")
                    color: root.bg.color || "#000000"
                    allowTheme: false
                    allowAlpha: false
                    themeColors: root.themeColors
                    onPicked: (color) => Studio.setBackgroundOption(root.item, root.slide, "color", color)
                }

                // Dégradé : deux couleurs, de haut en bas ou de gauche à droite.
                ColorPicker {
                    objectName: "gradientFrom"
                    visible: root.slideInfo.backgroundType === "gradient"
                    Layout.fillWidth: true
                    label: root.bg.horizontal === true ? qsTr("À gauche") : qsTr("En haut")
                    color: root.bg.from || "#000000"
                    allowTheme: false
                    allowAlpha: false
                    themeColors: root.themeColors
                    onPicked: (color) => Studio.setBackgroundOption(root.item, root.slide, "from", color)
                }
                Rectangle {
                    visible: root.slideInfo.backgroundType === "gradient"
                    Layout.fillWidth: true
                    height: 14
                    radius: 4
                    border.width: 1
                    border.color: Theme.border
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0; color: root.bg.from || "#000000" }
                        GradientStop { position: 1; color: root.bg.to || "#000000" }
                    }
                }
                ColorPicker {
                    objectName: "gradientTo"
                    visible: root.slideInfo.backgroundType === "gradient"
                    Layout.fillWidth: true
                    label: root.bg.horizontal === true ? qsTr("À droite") : qsTr("En bas")
                    color: root.bg.to || "#000000"
                    allowTheme: false
                    allowAlpha: false
                    themeColors: root.themeColors
                    onPicked: (color) => Studio.setBackgroundOption(root.item, root.slide, "to", color)
                }
                LCheck {
                    Layout.fillWidth: true   // le libellé passe à la ligne plutôt que d'élargir l'inspecteur
                    visible: root.slideInfo.backgroundType === "gradient"
                    text: qsTr("De gauche à droite")
                    checked: root.bg.horizontal === true
                    onToggled: Studio.setBackgroundOption(root.item, root.slide, "direction", checked ? "horizontal" : "vertical")
                }

                // Image ou vidéo de la bibliothèque : cadrage, opacité, boucle.
                Caption {
                    visible: root.slideInfo.backgroundType === "media"
                    color: root.bg.missing === true ? Theme.error : Theme.textDim
                    text: root.bg.missing === true ? qsTr("Fond média introuvable : %1").arg(root.bg.mediaName || "")
                                                   : qsTr("Fond média : %1").arg(root.bg.mediaName || "")
                }
                MediaFraming {
                    visible: root.slideInfo.backgroundType === "media" && root.bg.kind !== "audio"
                    Layout.fillWidth: true
                    prefix: "background"
                    values: root.bg
                    defaultFit: root.slideInfo.layout === "media" ? "contain" : "cover"
                    onChanged: (key, value) => Studio.setBackgroundOption(root.item, root.slide, key, value)
                }

                // Lecture d'une vidéo ou d'un son : point d'entrée, et ce qui se passe à la fin du clip.
                ValueControl {
                    objectName: "mediaStart"
                    entryName: "mediaStartField"
                    visible: root.slideInfo.backgroundType === "media" && (root.bg.kind === "video" || root.bg.kind === "audio")
                    Layout.fillWidth: true
                    label: qsTr("Début")
                    value: (root.bg.startMs || 0) / 1000
                    from: 0; to: Math.max(1, Math.ceil((root.bg.durationMs || 60000) / 1000)); step: 0.5; decimals: 1; unit: "s"
                    onEdited: (v) => Studio.setBackgroundOption(root.item, root.slide, "startMs", Math.round(v * 1000))
                }
                RowLayout {
                    visible: root.slideInfo.backgroundType === "media" && (root.bg.kind === "video" || root.bg.kind === "audio")
                    Layout.fillWidth: true
                    spacing: 6

                    LComboBox {
                        objectName: "mediaEndBox"
                        Layout.fillWidth: true
                        textRole: "label"
                        valueRole: "key"
                        model: [{ key: "black", label: qsTr("À la fin : noir") },
                                { key: "hold", label: qsTr("À la fin : garder la dernière image") },
                                { key: "next", label: qsTr("À la fin : passer au suivant") }]
                        readonly property string wanted: root.bg.endAction || (root.slideInfo.layout === "media" ? "black" : "hold")
                        onWantedChanged: currentIndex = Math.max(0, indexOfValue(wanted))
                        Component.onCompleted: currentIndex = Math.max(0, indexOfValue(wanted))
                        onActivated: Studio.setBackgroundOption(root.item, root.slide, "endAction", currentValue)
                    }
                }
                ValueControl {
                    objectName: "backgroundOpacity"
                    entryName: "backgroundOpacityField"
                    visible: root.slideInfo.backgroundType === "media"
                    Layout.fillWidth: true
                    label: qsTr("Opacité")
                    value: Math.round((root.bg.opacity === undefined ? 1 : root.bg.opacity) * 100)
                    from: 5; to: 100; step: 5; unit: "%"
                    onEdited: (v) => Studio.setBackgroundOption(root.item, root.slide, "opacity", v / 100)
                }
                LCheck {
                    Layout.fillWidth: true   // le libellé passe à la ligne plutôt que d'élargir l'inspecteur
                    visible: root.slideInfo.backgroundType === "media" && root.bg.kind === "video"
                    text: qsTr("En boucle")
                    checked: root.bg.loop === true
                    onToggled: Studio.setBackgroundOption(root.item, root.slide, "loop", checked)
                }

                // Assombrir : pour tout fond propre à la diapositive.
                RowLayout {
                    visible: root.slideInfo.backgroundType !== undefined && root.slideInfo.backgroundType !== "theme"
                    Layout.fillWidth: true
                    spacing: 6

                    ValueControl {
                        objectName: "backgroundDim"
                        entryName: "backgroundDimField"
                        Layout.fillWidth: true
                        label: qsTr("Assombrir")
                        value: Math.round((root.bg.dim || 0) * 100)
                        from: 0; to: 95; step: 5; unit: "%"
                        onEdited: (v) => Studio.setBackgroundOption(root.item, root.slide, "dim", v / 100)
                    }
                }
                Caption {
                    visible: root.slideInfo.backgroundType !== undefined && root.slideInfo.backgroundType !== "theme"
                    text: qsTr("Assombrir : un voile noir qui garde le texte lisible sur une image claire.")
                }

                // --- Objets -----------------------------------------------------------------
                // Comment cette diapositive remplace la précédente.
                Caption { text: qsTr("Arrivée de la diapositive") }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    LComboBox {
                        objectName: "transitionBox"
                        Layout.fillWidth: true
                        textRole: "label"
                        valueRole: "key"
                        model: [{ key: "cut", label: qsTr("Franche") }, { key: "fade", label: qsTr("Fondu enchaîné") }]
                        readonly property string wanted: (root.slideInfo.transition || {}).type || "cut"
                        onWantedChanged: currentIndex = Math.max(0, indexOfValue(wanted))
                        Component.onCompleted: currentIndex = Math.max(0, indexOfValue(wanted))
                        onActivated: Studio.setSlideField(root.item, root.slide, "transition",
                                                          { type: currentValue, durationMs: (root.slideInfo.transition || {}).durationMs || 400 })
                    }

                    BoundField {
                        Layout.preferredWidth: 70
                        enabled: (root.slideInfo.transition || {}).type === "fade"
                        value: root.seconds((root.slideInfo.transition || {}).durationMs)
                        onCommit: (text) => Studio.setSlideField(root.item, root.slide, "transition",
                                                                 { type: "fade", durationMs: root.milliseconds(text) })
                    }
                }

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

                        FullText {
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
                        objectName: "duplicateObjectButton"
                        text: qsTr("Dupliquer")
                        hint: qsTr("Une copie de l'objet, légèrement décalée, devant lui")
                        enabled: root.selectedObject !== null && root.current.type !== "video"
                        disabledReason: root.selectedObject === null ? qsTr("Sélectionnez un objet")
                                                                     : qsTr("Une vidéo ne se duplique pas : le direct n'a qu'un lecteur par diapositive")
                        onClicked: {
                            const copy = Studio.duplicateObject(root.item, root.slide, root.selectedObjectId)
                            if (copy.length > 0)
                                root.selectedObjectId = copy
                        }
                    }

                    LButton {
                        objectName: "removeObjectButton"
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

                    // Texte : mis en forme comme il s'affichera ; gras, italique, souligné et couleur sur la sélection.
                    Caption { visible: root.current.type === "text"; text: qsTr("Texte") }
                    RichTextEditor {
                        objectName: "objectTextEditor"
                        visible: root.current.type === "text"
                        Layout.fillWidth: true
                        object: Object.assign({}, root.current, { color: root.explicit("color") ? root.current.color : "" })
                        objectId: root.selectedObjectId
                        themeColor: root.current.color || "#ffffff"
                        themeColors: root.themeColors
                        onChanged: (changes) => root.setObject(changes)
                    }

                    // Couleur d'un compte à rebours ou d'une forme.
                    ColorPicker {
                        objectName: "objectColor"
                        visible: root.current.type === "countdown" || root.current.type === "shape"
                        Layout.fillWidth: true
                        label: qsTr("Couleur")
                        color: root.explicit("color") ? (root.current.color || "") : ""
                        themeColor: root.current.color || "#ffffff"
                        allowTheme: root.current.type !== "shape"
                        themeColors: root.themeColors
                        onPicked: (color) => root.setObject({ color: color.length > 0 ? color : null })
                    }
                    ValueControl {
                        objectName: "shapeRadius"
                        visible: root.current.type === "shape"
                        Layout.fillWidth: true
                        label: qsTr("Coins")
                        value: Math.round(root.current.radius || 0)
                        from: 0; to: 300; step: 4; unit: "px"
                        onEdited: (v) => root.setObject({ radius: v })
                    }

                    // Police, taille, graisse, alignement, interligne, espacement : pour tout le bloc.
                    RowLayout {
                        visible: root.currentTextual
                        Layout.fillWidth: true
                        spacing: 4

                        FullText {
                            Layout.preferredWidth: 72
                            text: qsTr("Police")
                            color: Theme.textDim
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideRight
                        }
                        LComboBox {
                            objectName: "fontBox"
                            Layout.fillWidth: true
                            model: [qsTr("Police du thème")].concat(Qt.fontFamilies().filter((family) => !family.startsWith(".")))
                            readonly property string wanted: root.explicit("font") ? (root.current.font || "") : ""
                            onWantedChanged: currentIndex = wanted.length > 0 ? Math.max(0, find(wanted)) : 0
                            Component.onCompleted: currentIndex = wanted.length > 0 ? Math.max(0, find(wanted)) : 0
                            onActivated: (index) => root.setObject({ font: index === 0 ? null : currentText })
                        }
                    }
                    ValueControl {
                        objectName: "textSize"
                        entryName: "textSizeField"
                        visible: root.currentTextual
                        Layout.fillWidth: true
                        label: qsTr("Taille")
                        value: root.current.size || 72
                        from: 8; to: 400; step: 2; unit: "px"
                        onEdited: (v) => root.setObject({ size: Math.round(v) })
                    }
                    RowLayout {
                        visible: root.currentTextual
                        Layout.fillWidth: true
                        spacing: 4

                        FullText {
                            Layout.preferredWidth: 72
                            text: qsTr("Graisse")
                            color: Theme.textDim
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideRight
                        }
                        LComboBox {
                            objectName: "weightBox"
                            Layout.fillWidth: true
                            textRole: "label"
                            valueRole: "weight"
                            model: [
                                { weight: 300, label: qsTr("Léger") },
                                { weight: 400, label: qsTr("Normal") },
                                { weight: 600, label: qsTr("Demi-gras") },
                                { weight: 700, label: qsTr("Gras") },
                                { weight: 800, label: qsTr("Extra-gras") }
                            ]
                            readonly property int wanted: root.current.weight || 600
                            onWantedChanged: currentIndex = Math.max(0, indexOfValue(wanted < 350 ? 300 : (wanted <= 500 ? 400 : (wanted < 700 ? 600 : (wanted < 800 ? 700 : 800)))))
                            onActivated: root.setObject({ weight: currentValue })
                        }
                    }
                    RowLayout {
                        visible: root.currentTextual
                        Layout.fillWidth: true
                        spacing: 4

                        Repeater {
                            model: [
                                { key: "left", label: qsTr("Gauche") },
                                { key: "center", label: qsTr("Centre") },
                                { key: "right", label: qsTr("Droite") },
                                { key: "justify", label: qsTr("Justifié") }
                            ]

                            LButton {
                                required property var modelData
                                objectName: "align-" + modelData.key
                                Layout.fillWidth: true
                                implicitHeight: 26
                                leftPadding: 4
                                rightPadding: 4
                                font.pixelSize: Theme.fontSmall
                                text: modelData.label
                                hint: qsTr("Aligner le texte : %1").arg(modelData.label.toLowerCase())
                                active: (root.current.align || "center") === modelData.key
                                onClicked: root.setObject({ align: modelData.key })
                            }
                        }
                    }
                    ValueControl {
                        objectName: "textLineHeight"
                        visible: root.currentTextual
                        Layout.fillWidth: true
                        label: qsTr("Interligne")
                        value: root.current.lineHeight || 1.2
                        from: 0.8; to: 3; step: 0.05; decimals: 2; unit: "×"
                        onEdited: (v) => root.setObject({ lineHeight: v })
                    }
                    ValueControl {
                        objectName: "textLetterSpacing"
                        visible: root.currentTextual
                        Layout.fillWidth: true
                        label: qsTr("Espacement")
                        value: root.current.letterSpacing || 0
                        from: 0; to: 60; step: 1; unit: "px"
                        onEdited: (v) => root.setObject({ letterSpacing: v > 0 ? v : null })
                    }

                    ValueControl {
                        objectName: "objectOpacity"
                        Layout.fillWidth: true
                        label: qsTr("Opacité")
                        value: Math.round((root.current.opacity === undefined ? 1 : root.current.opacity) * 100)
                        from: 0; to: 100; step: 5; unit: "%"
                        onEdited: (v) => root.setObject({ opacity: v / 100 })
                    }

                    // Image ou vidéo posée : mise à l'échelle et cadrage dans son cadre ; une vidéo peut tourner en boucle.
                    MediaFraming {
                        visible: root.current.type === "image" || root.current.type === "video"
                        Layout.fillWidth: true
                        prefix: "object"
                        values: root.current
                        defaultFit: "contain"
                        onChanged: (key, value) => {
                            const change = {}
                            change[key] = value
                            root.setObject(change)
                        }
                    }
                    LCheck {
                        Layout.fillWidth: true   // le libellé passe à la ligne plutôt que d'élargir l'inspecteur
                        visible: root.current.type === "video"
                        text: qsTr("En boucle")
                        checked: root.current.loop !== false
                        onToggled: root.setObject({ loop: checked })
                    }

                    // Position et taille, en % de l'écran ; régler l'une fige les quatre (fin du placement du thème).
                    Caption { text: qsTr("Position et taille (% de l'écran)") }
                    Repeater {
                        model: [
                            { key: "x", label: qsTr("Gauche") },
                            { key: "y", label: qsTr("Haut") },
                            { key: "w", label: qsTr("Largeur") },
                            { key: "h", label: qsTr("Hauteur") }
                        ]
                        ValueControl {
                            required property var modelData
                            objectName: "geometry-" + modelData.key
                            Layout.fillWidth: true
                            label: modelData.label
                            value: Math.round(((root.selectedObject || {})[modelData.key] || 0) * 1000) / 10
                            from: 0; to: 100; step: 0.5; decimals: 1; unit: "%"
                            onEdited: (v) => root.setGeometry(modelData.key, String(v))
                        }
                    }

                    // --- Mouvement : comment l'objet arrive, combien de temps il reste, comment il repart ---
                    Caption { text: qsTr("Mouvement : entrée, puis sortie") }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        LComboBox {
                            id: motionInBox
                            objectName: "motionInBox"
                            Layout.fillWidth: true
                            textRole: "label"
                            valueRole: "key"
                            model: Studio.motionChoices(false)
                            readonly property string wanted: (root.current.motion || {})["in"] || "none"
                            onWantedChanged: currentIndex = Math.max(0, indexOfValue(wanted))
                            Component.onCompleted: currentIndex = Math.max(0, indexOfValue(wanted))
                            onActivated: root.setMotion({ "in": currentValue })
                        }

                        LComboBox {
                            id: motionOutBox
                            objectName: "motionOutBox"
                            Layout.fillWidth: true
                            textRole: "label"
                            valueRole: "key"
                            model: Studio.motionChoices(true)
                            readonly property string wanted: (root.current.motion || {}).out || "none"
                            onWantedChanged: currentIndex = Math.max(0, indexOfValue(wanted))
                            Component.onCompleted: currentIndex = Math.max(0, indexOfValue(wanted))
                            onActivated: root.setMotion({ out: currentValue })
                        }
                    }
                    ValueControl {
                        objectName: "motionDuration"
                        entryName: "motionDurationField"
                        Layout.fillWidth: true
                        label: qsTr("Durée")
                        value: ((root.current.motion || {}).durationMs || 600) / 1000
                        from: 0.1; to: 4; step: 0.1; decimals: 1; unit: "s"
                        onEdited: (v) => root.setMotion({ durationMs: Math.round(v * 1000) })
                    }
                    ValueControl {
                        objectName: "motionDelay"
                        Layout.fillWidth: true
                        label: qsTr("Délai")
                        value: ((root.current.motion || {}).delayMs || 0) / 1000
                        from: 0; to: 10; step: 0.1; decimals: 1; unit: "s"
                        onEdited: (v) => root.setMotion({ delayMs: Math.round(v * 1000) })
                    }
                    ValueControl {
                        objectName: "motionHold"
                        Layout.fillWidth: true
                        label: qsTr("Tenue")
                        value: ((root.current.motion || {}).holdMs || 0) / 1000
                        from: 0; to: 60; step: 0.5; decimals: 1; unit: "s"
                        onEdited: (v) => root.setMotion({ holdMs: Math.round(v * 1000) })
                    }
                    Caption { text: qsTr("Tenue 0 : l'objet reste jusqu'à la diapositive suivante.") }

                    // --- Lisibilité du texte sur une image ou une vidéo -----------------------------------
                    Caption { visible: root.currentTextual; text: qsTr("Lisibilité") }
                    ValueControl {
                        objectName: "outline"
                        entryName: "outlineField"
                        visible: root.currentTextual
                        Layout.fillWidth: true
                        label: qsTr("Contour")
                        value: root.current.outlineWidth || 0
                        from: 0; to: 12; step: 0.5; decimals: 1; unit: "px"
                        onEdited: (v) => root.setObject({ outline: v > 0 ? { width: v, color: root.current.outlineColor || "#000000" } : null })
                    }
                    ColorPicker {
                        objectName: "outlineColor"
                        visible: root.currentTextual && (root.current.outlineWidth || 0) > 0
                        Layout.fillWidth: true
                        label: qsTr("Couleur du contour")
                        color: root.current.outlineColor || "#000000"
                        allowTheme: false
                        themeColors: root.themeColors
                        onPicked: (color) => root.setObject({ outline: { width: root.current.outlineWidth, color: color } })
                    }
                    ValueControl {
                        objectName: "scrim"
                        entryName: "scrimField"
                        visible: root.currentTextual
                        Layout.fillWidth: true
                        label: qsTr("Fond sombre")
                        value: Math.round((root.current.scrimOpacity || 0) * 100)
                        from: 0; to: 100; step: 5; unit: "%"
                        onEdited: (v) => root.setObject({ scrim: v > 0 ? { opacity: v / 100, padding: root.current.scrimPadding || 28,
                                                                           color: root.current.scrimColor || "#000000" } : null })
                    }
                    ColorPicker {
                        objectName: "scrimColor"
                        visible: root.currentTextual && (root.current.scrimOpacity || 0) > 0
                        Layout.fillWidth: true
                        label: qsTr("Couleur du fond")
                        color: root.current.scrimColor || "#000000"
                        allowTheme: false
                        allowAlpha: false
                        themeColors: root.themeColors
                        onPicked: (color) => root.setObject({ scrim: { opacity: root.current.scrimOpacity, padding: root.current.scrimPadding || 28, color: color } })
                    }

                    LCheck {
                        Layout.fillWidth: true   // le libellé passe à la ligne plutôt que d'élargir l'inspecteur
                        visible: root.current.type === "text"
                        text: qsTr("Capitales")
                        checked: root.current.uppercase === true
                        onToggled: root.setObject({ uppercase: checked ? true : null })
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
                            hint: qsTr("Rend police, taille, graisse, couleur, alignement, interligne et espacement au thème ; retire la mise en forme des parties du texte")
                            visible: root.currentTextual
                            onClicked: root.setObject({ size: null, weight: null, color: null, align: null, font: null, lineHeight: null,
                                                        italic: null, underline: null, letterSpacing: null, runs: null })
                        }
                    }
                }
            }
        }
    }
}
