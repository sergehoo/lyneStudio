import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Ports série vus par le système. Phase 0 : détection et test d'ouverture.
Item {
    id: root

    property int selectedRow: -1
    property string lastReport: ""

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.gap

        Text {
            Layout.fillWidth: true
            text: qsTr("Un port listé n'est pas un appareil reconnu : aucun protocole (VISCA, console…) n'est interrogé. Consoles audio, caméras, commutateurs et processeurs LED ne sont pas pris en charge : aucun adaptateur n'existe, et rien n'est annoncé comme compatible sans essai sur le matériel réel.")
            color: Theme.textDim
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                Layout.fillWidth: true
                text: qsTr("%n port(s) série", "", SerialPorts.count)
                color: Theme.text
                font.pixelSize: Theme.fontBase
                font.weight: Font.DemiBold
            }

            LButton {
                text: qsTr("Actualiser")
                onClicked: {
                    root.selectedRow = -1
                    SerialPorts.refresh()
                }
            }
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 6
            model: SerialPorts

            delegate: Rectangle {
                id: row

                required property int index
                required property string portName
                required property string location
                required property string description
                required property string manufacturer
                required property string serialNumber
                required property string usbId

                readonly property bool selected: root.selectedRow === index

                width: list.width
                height: column.implicitHeight + 14
                radius: Theme.radius
                color: selected ? Qt.rgba(Theme.selection.r, Theme.selection.g, Theme.selection.b, 0.18) : Theme.panelAlt
                border.width: 1
                border.color: selected ? Theme.selection : Theme.border

                Column {
                    id: column
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.margins: 8
                    spacing: 2

                    FullText {
                        width: parent.width
                        text: row.portName
                        color: Theme.text
                        font.pixelSize: Theme.fontBase
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }

                    FullText {
                        width: parent.width
                        text: row.location
                        color: Theme.textDim
                        font.pixelSize: Theme.fontSmall
                        elide: Text.ElideMiddle
                    }

                    FullText {
                        width: parent.width
                        visible: text.length > 0
                        text: [row.description, row.manufacturer,
                               row.usbId.length > 0 ? qsTr("USB %1").arg(row.usbId) : "",
                               row.serialNumber.length > 0 ? qsTr("n° %1").arg(row.serialNumber) : ""]
                                  .filter(part => part.length > 0).join(" · ")
                        color: Theme.textDim
                        font.pixelSize: Theme.fontSmall
                        elide: Text.ElideRight
                    }
                }

                TapHandler {
                    onTapped: root.selectedRow = row.index
                }
            }

            Text {
                anchors.centerIn: parent
                visible: SerialPorts.count === 0
                text: qsTr("Aucun port série détecté.")
                color: Theme.textDim
                font.pixelSize: Theme.fontBase
            }
        }

        LButton {
            Layout.fillWidth: true
            text: qsTr("Tester l'ouverture du port sélectionné")
            hint: qsTr("Ouvre puis referme le port à 9600 bauds, sans rien envoyer")
            enabled: root.selectedRow >= 0
            disabledReason: qsTr("Sélectionnez un port dans la liste")
            onClicked: root.lastReport = SerialPorts.testOpen(root.selectedRow)
        }

        Text {
            Layout.fillWidth: true
            visible: root.lastReport.length > 0
            text: root.lastReport
            color: Theme.text
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }
    }
}
