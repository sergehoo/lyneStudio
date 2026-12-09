import QtQuick
import QtQuick.Controls.Basic

// Champ de saisie aux couleurs de la régie.
TextField {
    id: control

    implicitHeight: 32
    leftPadding: 10
    rightPadding: 10
    color: Theme.text
    placeholderTextColor: Theme.textDim
    selectionColor: Theme.selection
    selectedTextColor: "white"
    font.pixelSize: Theme.fontBase
    selectByMouse: true

    background: Rectangle {
        radius: Theme.radius
        color: Theme.field
        border.width: 1
        border.color: control.activeFocus ? Theme.selection : Theme.border
        opacity: control.enabled ? 1.0 : 0.5
    }
}
