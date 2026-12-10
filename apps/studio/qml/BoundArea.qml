import QtQuick

// Zone de texte reliée à une valeur du modèle (voir BoundField).
LTextArea {
    id: root

    property string value: ""

    signal commit(string text)

    function sync() {
        if (!editing && text !== value)
            text = value
    }

    onValueChanged: sync()
    Component.onCompleted: sync()

    onEditingFinished: {
        if (text !== value)
            root.commit(text)
        else
            sync()
    }
}
