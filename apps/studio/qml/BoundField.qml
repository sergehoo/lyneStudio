import QtQuick

// Champ relié à une valeur du modèle : il affiche `value`, sauf pendant la
// saisie, et émet `commit` quand l'opérateur valide une valeur différente.
LField {
    id: root

    property string value: ""

    signal commit(string text)

    function sync() {
        if (!activeFocus && text !== value) {
            text = value
            cursorPosition = 0
        }
    }

    onValueChanged: sync()
    onActiveFocusChanged: sync()
    Component.onCompleted: sync()

    onEditingFinished: {
        if (text !== value)
            root.commit(text)
    }
}
