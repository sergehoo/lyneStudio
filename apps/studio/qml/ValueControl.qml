import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Un réglage numérique à la souris : − / +, curseur, puis la valeur et son unité. La valeur se tape aussi au
// clavier si on le souhaite (virgule ou point), jamais par obligation. Avec `animatable`, un bouton pose ou
// retire une image clé à l'instant du curseur de lecture.
RowLayout {
    id: control

    property string label: ""
    property real value: 0
    property real from: 0
    property real to: 100
    property real step: 1
    property string unit: "%"
    property int decimals: 0
    property string animatable: ""    // propriété animable : bouton d'image clé
    property bool keyed: false
    property bool canEdit: true
    property string disabledReason: qsTr("Réglage indisponible ici")
    // Nom du champ de saisie (essais) ; par défaut « entry-<nom du réglage> ».
    property string entryName: "entry-" + control.objectName
    property int labelWidth: 72
    // Ce qui ne rétrécit pas : − et +, la valeur, l'unité, l'image clé, les espaces. L'étiquette cède la place
    // quand la ligne manque de largeur (entière au survol) : le curseur garde au moins 50 px, rien ne déborde.
    readonly property real fixedWidth: 22 + 22 + 42 + 18 + (animatable.length > 0 ? 22 + spacing : 0) + spacing * 5
    signal edited(real value)
    signal keyframeToggled()

    function clamp(value) {
        const stepped = Math.round(value / control.step) * control.step
        return Math.max(control.from, Math.min(control.to, Number(stepped.toFixed(Math.max(control.decimals, 2)))))
    }
    function shown(value) {
        return Number(value).toFixed(control.decimals).replace(".", ",")
    }

    spacing: 3
    enabled: canEdit

    FullText {
        Layout.preferredWidth: Math.max(40, Math.min(control.labelWidth, control.width - control.fixedWidth - 50))
        text: control.label
        color: Theme.textDim
        font.pixelSize: Theme.fontSmall
        elide: Text.ElideRight
    }
    LButton {
        objectName: "minus-" + control.objectName
        text: "−"
        implicitWidth: 22
        implicitHeight: 22
        leftPadding: 0
        rightPadding: 0
        hint: qsTr("%1 : moins %2 %3").arg(control.label).arg(control.shown(control.step)).arg(control.unit)
        enabled: control.canEdit && control.value > control.from
        disabledReason: control.canEdit ? qsTr("Déjà au minimum (%1 %2)").arg(control.shown(control.from)).arg(control.unit) : control.disabledReason
        onClicked: control.edited(control.clamp(control.value - control.step))
    }
    Slider {
        id: slider
        objectName: "slider-" + control.objectName
        Layout.fillWidth: true
        Layout.minimumWidth: 40
        implicitHeight: 22
        from: control.from
        to: control.to
        stepSize: control.step
        value: control.value
        onPressedChanged: if (!pressed && Math.abs(value - control.value) > 1e-9) control.edited(control.clamp(value))
    }
    LButton {
        objectName: "plus-" + control.objectName
        text: "+"
        implicitWidth: 22
        implicitHeight: 22
        leftPadding: 0
        rightPadding: 0
        hint: qsTr("%1 : plus %2 %3").arg(control.label).arg(control.shown(control.step)).arg(control.unit)
        enabled: control.canEdit && control.value < control.to
        disabledReason: control.canEdit ? qsTr("Déjà au maximum (%1 %2)").arg(control.shown(control.to)).arg(control.unit) : control.disabledReason
        onClicked: control.edited(control.clamp(control.value + control.step))
    }
    // La valeur, qu'on peut aussi taper (facultatif).
    BoundField {
        objectName: control.entryName
        Layout.preferredWidth: 42
        implicitHeight: 22
        topPadding: 0
        bottomPadding: 0
        leftPadding: 4
        rightPadding: 4
        horizontalAlignment: TextInput.AlignRight
        font.family: Theme.mono
        font.pixelSize: Theme.fontSmall
        value: control.shown(slider.pressed ? slider.value : control.value)
        // Un clic dans la valeur la sélectionne : ce qu'on tape la remplace.
        onActiveFocusChanged: if (activeFocus) Qt.callLater(selectAll)
        onCommit: (text) => {
            const typed = parseFloat(String(text).replace(",", "."))
            if (!isNaN(typed))
                control.edited(control.clamp(typed))
        }
    }
    Text {
        objectName: "value-" + control.objectName
        Layout.preferredWidth: 18
        text: control.unit
        color: Theme.textDim
        font.pixelSize: Theme.fontSmall
    }
    LButton {
        objectName: "keyframe-" + control.objectName
        visible: control.animatable.length > 0
        text: control.keyed ? "◆" : "◇"
        implicitWidth: 22
        implicitHeight: 22
        leftPadding: 0
        rightPadding: 0
        active: control.keyed
        hint: control.keyed ? qsTr("Retirer l'image clé de « %1 » à l'instant du curseur").arg(control.label)
                            : qsTr("Poser une image clé de « %1 » à l'instant du curseur : la valeur s'animera d'une image clé à l'autre").arg(control.label)
        onClicked: control.keyframeToggled()
    }
}
