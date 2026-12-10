import QtQuick
import QtMultimedia
import Lyne.Backend

// Dessine une diapositive déjà « résolue » par le moteur (fond, bandeau,
// objets placés et stylés) sur la scène de référence 1920 × 1080. Ne prend
// aucune décision : tout ce qui est affiché vient de la description reçue.
Item {
    id: root

    property var slide: ({})
    property bool hideText: false
    property bool hideMedia: false
    property bool showVideo: false      // branche la vidéo du direct sur cette surface
    property real liveSince: 0          // instant de mise à l'antenne (ms) ; 0 : compte à rebours figé
    property bool operatorView: false   // avertissements visibles par la régie, jamais par le public

    readonly property var background: slide.background || ({})
    readonly property var band: slide.band || ({})
    readonly property var objects: slide.objects || []
    readonly property string kind: background.kind || "color"
    readonly property bool missing: background.missing === true
    readonly property bool mediaVisible: !hideMedia && !missing

    width: 1920
    height: 1080

    function alignment(name) {
        if (name === "left")
            return Text.AlignLeft
        if (name === "right")
            return Text.AlignRight
        return Text.AlignHCenter
    }

    function verticalAlignment(name) {
        if (name === "top")
            return Text.AlignTop
        if (name === "bottom")
            return Text.AlignBottom
        return Text.AlignVCenter
    }

    function countdownText(seconds) {
        let remaining = seconds
        if (root.liveSince > 0)
            remaining = Math.max(0, seconds - Math.floor((clock.now - root.liveSince) / 1000))
        const minutes = Math.floor(remaining / 60)
        const rest = remaining % 60
        return minutes + ":" + (rest < 10 ? "0" : "") + rest
    }

    // Horloge du compte à rebours : ne tourne que s'il y en a un à l'antenne.
    Timer {
        id: clock
        property real now: Date.now()
        interval: 200
        repeat: true
        running: root.liveSince > 0 && root.visible
                 && root.objects.some(object => object.type === "countdown")
        onTriggered: now = Date.now()
        onRunningChanged: now = Date.now()
    }

    // --- Fond ------------------------------------------------------------------
    Rectangle {
        anchors.fill: parent
        color: root.kind === "color" ? (root.background.color || "#000000") : "#000000"
    }

    Rectangle {
        anchors.fill: parent
        visible: root.kind === "gradient"
        gradient: Gradient {
            GradientStop { position: 0.0; color: root.background.from || "#000000" }
            GradientStop { position: 1.0; color: root.background.to || "#000000" }
        }
    }

    Image {
        anchors.fill: parent
        visible: root.kind === "image" && root.mediaVisible
        source: visible ? (root.background.source || "") : ""
        // Un média présenté pour lui-même est montré en entier ; un fond habille tout l'écran.
        fillMode: root.slide.layout === "media" ? Image.PreserveAspectFit : Image.PreserveAspectCrop
        asynchronous: true
        cache: true
    }

    VideoOutput {
        id: video
        anchors.fill: parent
        visible: root.kind === "video" && root.showVideo && root.mediaVisible
        fillMode: VideoOutput.PreserveAspectFit
    }

    // --- Média hors antenne, dans les aperçus de la régie -------------------------------
    // Une vidéo y est montrée par une vraie image du fichier : la vignette ressemble à ce
    // que montrera l'antenne. Rien de tout cela n'apparaît sur une sortie publique.
    readonly property bool offAirMedia: root.operatorView && root.mediaVisible
                                        && ((root.kind === "video" && !root.showVideo) || root.kind === "audio")

    Image {
        id: poster
        anchors.fill: parent
        readonly property bool wanted: root.offAirMedia && root.kind === "video" && (root.background.source || "").length > 0
        visible: wanted && status === Image.Ready
        source: wanted ? "image://poster/" + encodeURIComponent(root.background.source) : ""
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        cache: true
    }

    // Audio, ou vidéo dont le système n'a su tirer aucune image : le nom du média, sans image inventée.
    Text {
        anchors.centerIn: parent
        width: parent.width * 0.84
        visible: root.offAirMedia && !poster.visible
        text: root.background.mediaName || ""
        color: "#d0d6e0"
        font.pixelSize: 84
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        maximumLineCount: 2
        elide: Text.ElideRight
    }

    // Repère : la nature du média et sa durée. Une étiquette, pas un bouton de lecture.
    Rectangle {
        visible: root.offAirMedia
        x: 40
        y: parent.height - height - 40
        width: mediaTag.implicitWidth + 80
        height: 148
        radius: 22
        color: "#d90e1013"
        border.width: 4
        border.color: "#55ffffff"

        Text {
            id: mediaTag
            anchors.centerIn: parent
            readonly property int seconds: Math.round((root.background.durationMs || 0) / 1000)
            text: (root.kind === "audio" ? qsTr("♪ Audio") : qsTr("Vidéo"))
                  + (seconds > 0 ? " · " + Math.floor(seconds / 60) + ":" + (seconds % 60 < 10 ? "0" : "") + (seconds % 60) : "")
            color: "#eceef2"
            font.pixelSize: 84
            font.weight: Font.DemiBold
        }
    }

    // Média introuvable : dit clairement à la régie, fond noir pour le public.
    Rectangle {
        anchors.centerIn: parent
        visible: root.operatorView && root.missing
        width: missingText.implicitWidth + 120
        height: missingText.implicitHeight + 80
        radius: 24
        color: "#33ff5d5d"
        border.width: 6
        border.color: Theme.error

        Text {
            id: missingText
            anchors.centerIn: parent
            text: qsTr("Média manquant\n%1").arg(root.background.mediaName || "")
            color: Theme.error
            font.pixelSize: 72
            font.weight: Font.Bold
            horizontalAlignment: Text.AlignHCenter
        }
    }

    // --- Bandeau ------------------------------------------------------------------
    Rectangle {
        visible: root.band.present === true
        x: 0
        y: (root.band.y || 0) * root.height
        width: root.width
        height: (root.band.height || 0) * root.height
        color: root.band.color || "#000000"
        opacity: root.band.opacity === undefined ? 1 : root.band.opacity
    }

    // --- Objets ---------------------------------------------------------------------
    Repeater {
        model: root.objects

        Item {
            id: holder

            required property var modelData

            readonly property bool textual: modelData.type === "text" || modelData.type === "countdown"

            x: modelData.x * root.width
            y: modelData.y * root.height
            width: modelData.w * root.width
            height: modelData.h * root.height
            opacity: modelData.opacity === undefined ? 1 : modelData.opacity
            visible: !(textual && root.hideText)

            Rectangle {
                anchors.fill: parent
                visible: holder.modelData.type === "shape"
                color: holder.modelData.color || "#000000"
                radius: holder.modelData.radius || 0
            }

            Image {
                anchors.fill: parent
                visible: holder.modelData.type === "image" && !root.hideMedia
                source: visible ? (holder.modelData.source || "") : ""
                fillMode: holder.modelData.fit === "cover" ? Image.PreserveAspectCrop : Image.PreserveAspectFit
                asynchronous: true
            }

            Text {
                anchors.fill: parent
                visible: holder.textual
                text: holder.modelData.type === "countdown" ? root.countdownText(holder.modelData.seconds || 0)
                                                            : (holder.modelData.text || "")
                color: holder.modelData.color || "#ffffff"
                font.family: holder.modelData.font && holder.modelData.font.length > 0 ? holder.modelData.font
                                                                                      : Qt.application.font.family
                font.pixelSize: Math.max(8, holder.modelData.size || 72)
                font.weight: holder.modelData.weight || 600
                horizontalAlignment: root.alignment(holder.modelData.align)
                verticalAlignment: root.verticalAlignment(holder.modelData.valign)
                wrapMode: Text.WordWrap
                lineHeight: holder.modelData.lineHeight || 1.2
                // Un texte trop long rétrécit pour tenir dans sa zone au lieu de déborder.
                fontSizeMode: Text.Fit
                minimumPixelSize: 18
                style: holder.modelData.shadow ? Text.Raised : Text.Normal
                styleColor: "#99000000"
            }
        }
    }

    Component.onCompleted: {
        if (root.showVideo)
            MediaEngine.attachSink(video.videoSink)
    }

    Component.onDestruction: {
        if (root.showVideo)
            MediaEngine.detachSink(video.videoSink)
    }
}
