import QtQuick

// Pastille affichée quelques secondes sur chaque écran par « Identifier ».
Item {
    id: root

    property int number: 0
    property string screenName: ""
    property string resolution: ""
    property bool primary: false

    Rectangle {
        anchors.fill: parent
        anchors.margins: 6
        radius: 18
        color: "#e6101318"
        border.width: 3
        border.color: Theme.selection

        Row {
            anchors.centerIn: parent
            spacing: 26

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: root.number
                color: "white"
                font.pixelSize: 150
                font.weight: Font.Bold
            }

            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6

                Text {
                    text: root.screenName
                    color: "white"
                    font.pixelSize: 22
                    font.weight: Font.DemiBold
                    width: 230
                    wrapMode: Text.WordWrap
                }

                Text {
                    text: root.resolution
                    color: "#c4ccd9"
                    font.pixelSize: 15
                    width: 230
                    wrapMode: Text.WordWrap
                }

                Text {
                    visible: root.primary
                    text: qsTr("Écran principal")
                    color: Theme.preview
                    font.pixelSize: 15
                }
            }
        }
    }
}
