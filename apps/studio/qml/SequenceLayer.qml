import QtQuick
import Lyne.Backend

// Les couches d'une séquence de montage sur la scène de 1920 × 1080, de la piste du bas à celle du haut.
// Avec un lecteur (`player`, SequencePlayer) : l'instant courant, vidéos jouées par les lecteurs de chaque clip.
// Sans lecteur : les couches immobiles de la vignette (`poster`), vidéos par leur image fixe.
Item {
    id: root

    width: 1920
    height: 1080

    property var player: null
    property var poster: []
    property bool hideText: false
    property bool hideMedia: false
    property bool operatorView: false

    readonly property bool live: player !== null && player !== undefined && player.loaded

    component LayerView: Item {
        id: view

        property var info: ({})
        readonly property string kind: view.info.kind || ""
        readonly property bool textual: kind === "text" || kind === "title"
        readonly property bool media: kind === "video" || kind === "image"
        readonly property var style: view.info.style || ({})

        visible: view.info.visible === true && !(root.hideText && textual) && !(root.hideMedia && media)
        x: (view.info.x || 0) * 1920
        y: (view.info.y || 0) * 1080
        width: (view.info.w === undefined ? 1 : view.info.w) * 1920
        height: (view.info.h === undefined ? 1 : view.info.h) * 1080
        opacity: view.info.opacity === undefined ? 1 : view.info.opacity
        z: view.info.layer || 0

        MediaFrame {
            anchors.fill: parent
            visible: view.media && view.info.missing !== true
            kind: view.kind === "video" ? "video" : "image"
            source: view.media ? (view.info.source || "") : ""
            fit: view.info.fit || "contain"
            zoom: view.info.zoom || 1
            focusX: view.info.focusX === undefined ? 0.5 : view.info.focusX
            focusY: view.info.focusY === undefined ? 0.5 : view.info.focusY
            live: root.live && view.kind === "video"
            poster: !root.live && view.kind === "video"
            // Chaque clip vidéo a son lecteur ; il peut arriver un instant après la couche (préparation).
            engine: root.live && view.kind === "video" ? (root.player.voiceRevision, root.player.voice(view.info.clipId)) : null
        }

        // Un média introuvable ne laisse pas un trou muet : la régie voit pourquoi ; la salle, rien.
        Rectangle {
            anchors.fill: parent
            visible: view.media && view.info.missing === true && root.operatorView
            color: "#661b1b1b"
            border.width: 4
            border.color: "#e5484d"

            Text {
                anchors.centerIn: parent
                text: qsTr("Média introuvable")
                color: "#ffffff"
                font.pixelSize: 48
            }
        }

        // Titre : un bandeau derrière le texte.
        Rectangle {
            anchors.fill: parent
            visible: view.kind === "title"
            color: view.style.bandColor || "#cc0b132b"
            radius: 8
        }

        Text {
            anchors.fill: parent
            anchors.margins: view.kind === "title" ? 28 : 0
            visible: view.textual
            text: view.info.text || ""
            textFormat: Text.PlainText
            color: view.style.color || "#ffffff"
            font.family: view.style.font && view.style.font.length > 0 ? view.style.font : Qt.application.font.family
            font.pixelSize: Math.max(8, view.style.size || 64)
            font.weight: view.style.weight || 600
            font.italic: view.style.italic === true
            horizontalAlignment: view.style.align === "left" ? Text.AlignLeft : (view.style.align === "right" ? Text.AlignRight : Text.AlignHCenter)
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.WordWrap
            lineHeight: view.style.lineHeight || 1.15
            fontSizeMode: Text.Fit
            minimumPixelSize: 18
            style: Text.Raised
            styleColor: "#99000000"
        }
    }

    Repeater {
        model: root.live ? root.player.layers : null
        delegate: LayerView {
            required property var model
            info: model
        }
    }

    Repeater {
        model: root.live ? [] : (root.poster || [])
        delegate: LayerView {
            required property var modelData
            info: modelData
        }
    }
}
