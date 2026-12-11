import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Choix d'une couleur à la souris : une pastille montre la couleur (transparence comprise, sur damier) ; un
// clic ouvre les palettes (couleurs de base, du thème, récentes), les réglages rouge, vert, bleu et
// transparence, et le code HEX qu'on peut taper si on le souhaite. Chaque choix est émis par `picked` et
// s'applique aussitôt ; « Couleur du thème » rend la couleur au thème (chaîne vide).
RowLayout {
    id: picker

    property string label: qsTr("Couleur")
    property string color: ""              // « #rrggbb » ou « #aarrggbb » ; vide : celle du thème
    property string themeColor: "#ffffff"  // ce que donne le thème, montré quand `color` est vide
    property bool allowTheme: true
    property bool allowAlpha: true
    property bool mixed: false             // sélection de plusieurs couleurs
    property var themeColors: []           // couleurs du thème, proposées en tête
    property bool canEdit: true
    property string disabledReason: qsTr("Réglage indisponible ici")
    signal picked(string color)

    readonly property string shownColor: color.length > 0 ? color : themeColor
    readonly property var parts: parse(shownColor)

    spacing: 4

    // « #rgb », « #rrggbb » ou « #aarrggbb » → { r, g, b, a } en 0–255.
    function parse(text) {
        let hex = String(text || "").replace("#", "")
        if (hex.length === 3)
            hex = hex.split("").map(c => c + c).join("")
        if (hex.length === 6)
            hex = "ff" + hex
        if (!/^[0-9a-fA-F]{8}$/.test(hex))
            return { r: 255, g: 255, b: 255, a: 255 }
        return { a: parseInt(hex.substr(0, 2), 16), r: parseInt(hex.substr(2, 2), 16),
                 g: parseInt(hex.substr(4, 2), 16), b: parseInt(hex.substr(6, 2), 16) }
    }
    function hex(r, g, b, a) {
        const two = v => ("0" + Math.max(0, Math.min(255, Math.round(v))).toString(16)).slice(-2)
        return a >= 255 ? "#" + two(r) + two(g) + two(b) : "#" + two(a) + two(r) + two(g) + two(b)
    }
    function choose(color) {
        RegieView.rememberColor(color)
        picker.picked(color)
    }
    function change(key, value) {
        const p = Object.assign({}, picker.parts)
        p[key] = value
        picker.choose(picker.hex(p.r, p.g, p.b, picker.allowAlpha ? p.a : 255))
    }

    // Une pastille : la couleur sur un damier, pour voir sa transparence.
    component Swatch: Item {
        id: swatch
        property string swatchColor: "#ffffff"
        implicitWidth: 22
        implicitHeight: 22

        Grid {
            anchors.fill: parent
            columns: 4
            clip: true
            Repeater {
                model: 16
                Rectangle {
                    required property int index
                    width: swatch.width / 4
                    height: swatch.height / 4
                    color: (Math.floor(index / 4) + index) % 2 ? "#c8c8c8" : "#7a7a7a"
                }
            }
        }
        Rectangle {
            anchors.fill: parent
            color: swatch.swatchColor
            border.width: 1
            border.color: Theme.border
            radius: 3
        }
    }

    FullText {
        Layout.preferredWidth: 72
        text: picker.label
        color: Theme.textDim
        font.pixelSize: Theme.fontSmall
        elide: Text.ElideRight
    }
    LButton {
        id: opener
        objectName: picker.objectName + "Button"
        Layout.fillWidth: true
        implicitHeight: 26
        enabled: picker.canEdit
        disabledReason: picker.disabledReason
        hint: qsTr("Choisir la couleur : palettes, rouge, vert, bleu, transparence")
        text: picker.mixed ? qsTr("Plusieurs couleurs") : (picker.color.length > 0 ? picker.color.toUpperCase() : qsTr("Thème (%1)").arg(picker.themeColor.toUpperCase()))
        leftPadding: 32
        font.family: Theme.mono
        font.pixelSize: Theme.fontSmall
        onClicked: popup.opened ? popup.close() : popup.open()

        Swatch {
            x: 6
            anchors.verticalCenter: parent.verticalCenter
            swatchColor: picker.shownColor
        }

        Popup {
            id: popup
            objectName: picker.objectName + "Popup"
            // Aligné sur le bord droit du bouton quand la place manque, et toujours dans la fenêtre.
            x: Math.min(0, parent.width - width)
            y: parent.height + 2
            width: 300
            margins: 6
            padding: 8
            closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
            background: Rectangle { color: Theme.panelAlt; radius: Theme.radius; border.width: 1; border.color: Theme.border }

            ColumnLayout {
                width: parent.width
                spacing: 6

                // Palettes : base, thème, récentes.
                Repeater {
                    model: [
                        { title: qsTr("Couleurs de base"), colors: ["#ffffff", "#d9dde3", "#9aa2b1", "#4a505c", "#1b1e24", "#000000",
                                                                  "#e5484d", "#f2a31b", "#f5d90a", "#35c27a", "#22b8cf", "#3d8bfd",
                                                                  "#6e56cf", "#d6409f", "#8d5524", "#0b132b"] },
                        { title: qsTr("Couleurs du thème"), colors: picker.themeColors },
                        { title: qsTr("Récentes"), colors: RegieView.recentColors }
                    ]

                    ColumnLayout {
                        id: paletteBlock
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        visible: (modelData.colors || []).length > 0
                        spacing: 3

                        Text {
                            text: paletteBlock.modelData.title
                            color: Theme.textDim
                            font.pixelSize: 10
                        }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 4
                            Repeater {
                                model: paletteBlock.modelData.colors || []
                                Swatch {
                                    required property var modelData
                                    required property int index
                                    objectName: picker.objectName + "Palette-" + paletteBlock.index + "-" + index
                                    swatchColor: modelData
                                    TapHandler { onTapped: picker.choose(parent.modelData) }
                                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                                }
                            }
                        }
                    }
                }

                ValueControl {
                    objectName: picker.objectName + "Red"
                    Layout.fillWidth: true
                    label: qsTr("Rouge")
                    value: picker.parts.r
                    labelWidth: 84
                    from: 0; to: 255; step: 5; unit: ""
                    onEdited: (v) => picker.change("r", v)
                }
                ValueControl {
                    objectName: picker.objectName + "Green"
                    Layout.fillWidth: true
                    label: qsTr("Vert")
                    value: picker.parts.g
                    labelWidth: 84
                    from: 0; to: 255; step: 5; unit: ""
                    onEdited: (v) => picker.change("g", v)
                }
                ValueControl {
                    objectName: picker.objectName + "Blue"
                    Layout.fillWidth: true
                    label: qsTr("Bleu")
                    value: picker.parts.b
                    labelWidth: 84
                    from: 0; to: 255; step: 5; unit: ""
                    onEdited: (v) => picker.change("b", v)
                }
                ValueControl {
                    objectName: picker.objectName + "Alpha"
                    Layout.fillWidth: true
                    visible: picker.allowAlpha
                    label: qsTr("Transparence")
                    value: Math.round((255 - picker.parts.a) / 2.55)
                    labelWidth: 84
                    from: 0; to: 100; step: 5; unit: "%"
                    onEdited: (v) => picker.change("a", 255 - v * 2.55)
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    Swatch {
                        implicitWidth: 40
                        implicitHeight: 26
                        swatchColor: picker.shownColor
                    }
                    BoundField {
                        objectName: picker.objectName + "Hex"
                        Layout.fillWidth: true
                        implicitHeight: 26
                        font.family: Theme.mono
                        placeholderText: "#RRGGBB"
                        value: picker.shownColor.toUpperCase()
                        validator: RegularExpressionValidator { regularExpression: /^#?([0-9a-fA-F]{6}|[0-9a-fA-F]{8})$/ }
                        onCommit: (text) => picker.choose((text.startsWith("#") ? text : "#" + text).toLowerCase())
                    }
                }
                LButton {
                    objectName: picker.objectName + "Theme"
                    Layout.fillWidth: true
                    visible: picker.allowTheme
                    implicitHeight: 26
                    text: qsTr("Couleur du thème")
                    hint: qsTr("Rendre cette couleur au thème")
                    enabled: picker.color.length > 0
                    disabledReason: qsTr("La couleur suit déjà le thème")
                    onClicked: { picker.picked(""); popup.close() }
                }
            }
        }
    }
}
