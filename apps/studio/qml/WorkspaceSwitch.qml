import QtQuick

// Choix de l'espace de travail du centre de la régie : l'édition des diapositives de
// l'élément choisi, ou la Bible. Le déroulé, les moniteurs et la barre de commande
// restent en place : changer d'espace n'interrompt rien.
Row {
    id: root

    property string current: "edition"

    signal chosen(string name)

    spacing: 0

    Repeater {
        model: [
            { name: "edition", label: qsTr("Édition"), hint: qsTr("Les diapositives de l'élément choisi dans le déroulé") },
            { name: "bible", label: qsTr("Bible"), hint: qsTr("Chercher, parcourir et envoyer un passage (%1)").arg(Qt.platform.os === "osx" ? "⌘B" : "Ctrl+B") },
            { name: "regie", label: qsTr("Régie"), hint: qsTr("Deux pistes : la base et les superpositions, préparées dans PREVIEW ou envoyées en direct") }
        ]

        LButton {
            required property var modelData
            objectName: "workspace-" + modelData.name
            text: modelData.label
            hint: modelData.hint
            implicitHeight: 24
            leftPadding: 10
            rightPadding: 10
            font.pixelSize: Theme.fontSmall
            active: root.current === modelData.name
            onClicked: root.chosen(modelData.name)
        }
    }
}
