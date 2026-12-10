import QtQuick
import QtQuick.Controls.Basic

// Zone de texte multiligne défilante aux couleurs de la régie.
// `editingFinished` est émis quand la zone perd le focus.
ScrollView {
    id: root

    property alias text: area.text
    property alias placeholderText: area.placeholderText
    property alias readOnly: area.readOnly
    readonly property alias editing: area.activeFocus

    signal editingFinished()

    clip: true
    implicitHeight: 90
    // La police se règle sur ce composant ; la zone de saisie en hérite.
    font.pixelSize: Theme.fontBase

    background: Rectangle {
        radius: Theme.radius
        color: Theme.field
        border.width: 1
        border.color: area.activeFocus ? Theme.selection : Theme.border
    }

    TextArea {
        id: area
        color: Theme.text
        placeholderTextColor: Theme.textDim
        selectionColor: Theme.selection
        selectedTextColor: "white"
        font: root.font
        wrapMode: TextEdit.Wrap
        selectByMouse: true
        padding: 8
        background: null
        onActiveFocusChanged: {
            if (!activeFocus)
                root.editingFinished()
        }
    }
}
