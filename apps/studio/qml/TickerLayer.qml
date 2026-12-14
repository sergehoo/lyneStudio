import QtQuick
import Lyne.Backend

// La bande défilante : au-dessus du contenu, hors des diapositives (un changement de diapositive ou de verset ne la
// recrée pas). Les positions viennent de Live.tickerLayout, calculées sur l'horloge commune à chaque image : toutes
// les sorties dessinent les mêmes. Le texte est mis en page une fois ; chaque image ne fait que le déplacer.
Item {
    id: root

    property var ticker: ({})
    readonly property bool shown: ticker.shown === true
    readonly property int size: ticker.size || 44
    readonly property real bandHeight: Math.round(size * 1.75)
    property var pieces: []

    width: 1920
    height: 1080
    visible: shown

    function slot(index) {
        for (const piece of root.pieces) {
            if (piece.seq % 8 === index)
                return piece
        }
        return null
    }

    Rectangle {
        objectName: "tickerBand"
        width: parent.width
        height: root.bandHeight
        y: root.ticker.position === "top" ? 0 : parent.height - height
        color: root.ticker.background || "#000000"
        opacity: root.ticker.backgroundOpacity === undefined ? 0.65 : root.ticker.backgroundOpacity
    }

    Item {
        id: lane
        objectName: "tickerLane"
        width: parent.width
        height: root.bandHeight
        y: root.ticker.position === "top" ? 0 : parent.height - height
        clip: true

        Repeater {
            model: 8
            Text {
                required property int index
                readonly property var piece: root.slot(index)
                objectName: "tickerText-" + index
                visible: piece !== null
                x: piece ? piece.x : 0
                anchors.verticalCenter: parent.verticalCenter
                text: piece ? piece.text : ""
                textFormat: Text.PlainText
                color: root.ticker.color || "#ffffff"
                font.family: Qt.application.font.family
                font.pixelSize: root.size
                font.weight: Font.DemiBold
            }
        }
    }

    FrameAnimation {
        running: root.shown && root.visible
        onTriggered: root.pieces = Live.tickerLayout(SceneClock.now())
        onRunningChanged: if (!running) root.pieces = []
    }
}
