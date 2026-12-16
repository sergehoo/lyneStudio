import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Services enregistrés dans la bibliothèque locale.
Item {
    id: root

    signal newServiceRequested()
    signal deleteServiceRequested(string serviceId, string name)

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        LButton {
            Layout.fillWidth: true
            text: qsTr("Nouveau service…")
            primary: true
            onClicked: root.newServiceRequested()
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 5
            model: Studio.services
            ScrollBar.vertical: ScrollBar { }

            delegate: LibraryRow {
                required property string serviceId
                required property string name
                required property string date
                required property string status
                required property string statusLabel
                required property int itemCount
                required property bool current

                width: list.width - 10
                title: name
                subtitle: (date.length > 0 ? date + " · " : "") + qsTr("%n élément(s)", "", itemCount)
                // Les mots et la couleur de la puce « Service » de la barre du haut : l'avancement du service, pas
                // l'antenne (le rouge est réservé à l'antenne). « Ouvert » se voit à la ligne surlignée.
                badge: statusLabel
                badgeColor: status === "live" ? Theme.selection : Theme.textDim
                selected: current
                addable: false
                trailingSpace: 32
                onActivated: Studio.openService(serviceId)

                LButton {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.rightMargin: 7
                    text: "✕"
                    implicitWidth: 28
                    implicitHeight: 26
                    leftPadding: 0
                    rightPadding: 0
                    hint: qsTr("Supprimer ce service de la bibliothèque")
                    onClicked: root.deleteServiceRequested(parent.serviceId, parent.name)
                }
            }

            Text {
                anchors.centerIn: parent
                width: parent.width - 30
                visible: list.count === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                color: Theme.textDim
                font.pixelSize: Theme.fontBase
                text: qsTr("Aucun service pour l'instant.")
            }
        }

        Text {
            Layout.fillWidth: true
            text: qsTr("Chaque modification est enregistrée aussitôt sur ce poste.")
            color: Theme.textDim
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }
    }
}
