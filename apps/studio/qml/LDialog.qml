import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Boîte de dialogue aux couleurs de la régie. Échap la ferme sans rien
// valider. Les boutons du bas sont fournis par `actions` (une rangée de LButton).
Dialog {
    id: root

    property alias actions: footerRow.data
    // Message affiché en bas à gauche : résultat ou erreur de la dernière action.
    property string note: ""
    property bool noteIsError: false

    anchors.centerIn: Overlay.overlay
    modal: true
    padding: 16
    closePolicy: Popup.CloseOnEscape

    Overlay.modal: Rectangle { color: "#99000000" }

    background: Rectangle {
        color: Theme.panel
        radius: 10
        border.width: 1
        border.color: Theme.border
    }

    header: Item {
        implicitHeight: 46

        FullText {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.margins: 16
            text: root.title
            color: Theme.text
            font.pixelSize: 16
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }

        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.border
        }
    }

    footer: Item {
        implicitHeight: 56

        Rectangle {
            width: parent.width
            height: 1
            color: Theme.border
        }

        FullText {
            anchors.left: parent.left
            anchors.right: footerRow.left
            anchors.verticalCenter: parent.verticalCenter
            anchors.leftMargin: 16
            anchors.rightMargin: 12
            text: root.note
            color: root.noteIsError ? Theme.error : Theme.textDim
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
            maximumLineCount: 3
            elide: Text.ElideRight
        }

        RowLayout {
            id: footerRow
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.rightMargin: 16
            spacing: 8
        }
    }
}
