import QtQuick

// Champ relié à une valeur du modèle : il affiche `value`, sauf pendant la
// saisie, et émet `commit` quand l'opérateur valide une valeur différente.
// Seul ce que l'opérateur a tapé est enregistré : si la valeur change ailleurs
// pendant que le champ a le curseur (ou si le champ disparaît), rien d'ancien
// n'est renvoyé.
LField {
    id: root

    property string value: ""
    property bool edited: false

    signal commit(string text)

    onTextEdited: edited = true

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
        const typed = root.edited
        root.edited = false
        if (typed && text !== value)
            root.commit(text)
    }
}
