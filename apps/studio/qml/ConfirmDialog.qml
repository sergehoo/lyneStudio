import QtQuick
import QtQuick.Layouts

// Confirmation d'une action qui ne se rattrape pas, ou pas facilement.
// `confirmed()` n'est émis que si l'opérateur valide explicitement.
LDialog {
    id: root

    property string message: ""
    property string confirmText: qsTr("Confirmer")
    property color confirmColor: Theme.error
    property var pendingAction: null

    signal confirmed()

    width: 480

    // Ouvre le dialogue ; `action` est appelée seulement après confirmation.
    function ask(titleText, messageText, buttonText, action) {
        title = titleText
        message = messageText
        confirmText = buttonText
        pendingAction = action
        open()
    }

    Text {
        anchors.fill: parent
        text: root.message
        color: Theme.text
        font.pixelSize: Theme.fontBase
        wrapMode: Text.WordWrap
        lineHeight: 1.25
    }

    actions: [
        LButton {
            text: qsTr("Annuler")
            onClicked: {
                root.pendingAction = null
                root.close()
            }
        },
        LButton {
            text: root.confirmText
            primary: true
            accent: root.confirmColor
            onClicked: {
                const action = root.pendingAction
                root.pendingAction = null
                root.close()
                if (action)
                    action()
                root.confirmed()
            }
        }
    ]
}
