import QtQuick
import QtQuick.Layouts

// Cadre titré utilisé par tous les panneaux de la régie.
Rectangle {
    id: root

    property string title: ""
    property string badge: ""
    property color badgeColor: Theme.textDim
    default property alias content: body.data

    color: Theme.panel
    radius: Theme.radius
    border.width: 1
    border.color: Theme.border

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.gap
        spacing: Theme.gap

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            visible: root.title.length > 0

            Text {
                text: root.title
                color: Theme.text
                font.pixelSize: Theme.fontTitle
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                Layout.fillWidth: true
            }

            Rectangle {
                visible: root.badge.length > 0
                radius: 9
                color: "transparent"
                border.width: 1
                border.color: root.badgeColor
                implicitHeight: 18
                implicitWidth: badgeText.implicitWidth + 14

                Text {
                    id: badgeText
                    anchors.centerIn: parent
                    text: root.badge
                    color: root.badgeColor
                    font.pixelSize: Theme.fontSmall
                }
            }
        }

        Item {
            id: body
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
    }
}
