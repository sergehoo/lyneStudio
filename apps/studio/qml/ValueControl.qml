import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Un réglage numérique à la souris : − / +, curseur, valeur et son unité ; la saisie au clavier n'est jamais
// nécessaire. Avec `animatable`, un bouton pose ou retire une image clé à l'instant du curseur de lecture.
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
    signal edited(real value)
    signal keyframeToggled()

    spacing: 3
    enabled: canEdit

    FullText {
        Layout.preferredWidth: 62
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
        hint: qsTr("%1 : moins %2 %3").arg(control.label).arg(control.step).arg(control.unit)
        enabled: control.canEdit && control.value > control.from
        disabledReason: control.canEdit ? qsTr("Déjà au minimum") : qsTr("Piste verrouillée")
        onClicked: control.edited(Math.max(control.from, control.value - control.step))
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
        onPressedChanged: if (!pressed && Math.abs(value - control.value) > 1e-9) control.edited(value)
    }
    LButton {
        objectName: "plus-" + control.objectName
        text: "+"
        implicitWidth: 22
        implicitHeight: 22
        leftPadding: 0
        rightPadding: 0
        hint: qsTr("%1 : plus %2 %3").arg(control.label).arg(control.step).arg(control.unit)
        enabled: control.canEdit && control.value < control.to
        disabledReason: control.canEdit ? qsTr("Déjà au maximum") : qsTr("Piste verrouillée")
        onClicked: control.edited(Math.min(control.to, control.value + control.step))
    }
    Text {
        objectName: "value-" + control.objectName
        Layout.preferredWidth: 46
        horizontalAlignment: Text.AlignRight
        text: (slider.pressed ? slider.value : control.value).toFixed(control.decimals) + " " + control.unit
        color: Theme.text
        font.pixelSize: Theme.fontSmall
        font.family: Theme.mono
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
