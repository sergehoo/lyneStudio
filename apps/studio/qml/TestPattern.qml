import QtQuick

// Mire de test originale (1920 × 1080 logiques) : barres de couleur, dégradé
// de gris, repères de cadrage et curseur animé pour juger la fluidité.
Item {
    id: root

    property string caption: ""
    property bool animated: visible

    width: 1920
    height: 1080

    Rectangle { anchors.fill: parent; color: "#101010" }

    Row {
        id: bars
        x: 0
        y: 0
        width: parent.width
        height: parent.height * 0.62

        Repeater {
            model: ["#c0c0c0", "#c0c000", "#00c0c0", "#00c000", "#c000c0", "#c00000", "#0000c0", "#101010"]

            Rectangle {
                required property string modelData
                width: bars.width / 8
                height: bars.height
                color: modelData
            }
        }
    }

    // Dégradé de gris en 16 paliers.
    Row {
        id: ramp
        y: bars.height
        width: parent.width
        height: parent.height * 0.12

        Repeater {
            model: 16

            Rectangle {
                required property int index
                width: ramp.width / 16
                height: ramp.height
                color: Qt.rgba(index / 15, index / 15, index / 15, 1)
            }
        }
    }

    // Curseur animé : un mouvement saccadé trahit des pertes d'images.
    Item {
        id: track
        y: ramp.y + ramp.height
        width: parent.width
        height: parent.height * 0.06

        Rectangle { anchors.fill: parent; color: "#181818" }

        Rectangle {
            id: cursor
            width: 60
            height: parent.height
            color: "white"

            NumberAnimation on x {
                from: 0
                to: track.width - cursor.width
                duration: 4000
                loops: Animation.Infinite
                running: root.animated
            }
        }
    }

    // Cadre et croix de centrage.
    Rectangle {
        anchors.fill: parent
        anchors.margins: 4
        color: "transparent"
        border.width: 4
        border.color: "white"
    }

    Rectangle { anchors.centerIn: parent; width: 2; height: parent.height; color: "#80ffffff" }
    Rectangle { anchors.centerIn: parent; width: parent.width; height: 2; color: "#80ffffff" }

    Rectangle {
        anchors.centerIn: parent
        width: 420
        height: 420
        radius: 210
        color: "transparent"
        border.width: 4
        border.color: "white"
    }

    // Zone de sécurité à 90 %.
    Rectangle {
        anchors.centerIn: parent
        width: parent.width * 0.9
        height: parent.height * 0.9
        color: "transparent"
        border.width: 2
        border.color: "#80ffffff"
    }

    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 70
        spacing: 12

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("MIRE LYNE PRESENTER")
            color: "white"
            font.pixelSize: 64
            font.weight: Font.Bold
            font.letterSpacing: 6
        }

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: root.caption.length > 0
            text: root.caption
            color: "#d0d0d0"
            font.pixelSize: 36
        }
    }
}
