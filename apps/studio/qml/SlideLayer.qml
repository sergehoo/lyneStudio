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
    property bool animated: false       // joue les mouvements des objets ; sinon tout est en place, immobile
    property int playToken: 0           // change : les mouvements rejouent depuis le début
    property bool reportsFrames: false  // sortie de l'Assemblée : ses animations sont jugées par le garde-fou

    // --- Mouvements ---------------------------------------------------------------------
    // Une seule horloge par diapositive : chaque objet en déduit où il en est (pas encore là,
    // en train d'entrer, en place, en train de sortir). Rien n'est gardé dans les objets
    // eux-mêmes : une retouche en cours de direct ne relance ni ne casse une animation.
    readonly property string slideId: slide.id || ""
    readonly property int motionMs: slide.motionMs || 0
    readonly property bool plays: animated && Motion.active && motionMs > 0
    // Millisecondes écoulées depuis la mise en place ; −1 : rien ne se joue, tout est en place.
    property real motionClock: -1

    NumberAnimation {
        id: player
        target: root
        property: "motionClock"
        from: 0
        to: root.motionMs
        duration: root.motionMs
        onStarted: if (root.reportsFrames) Motion.animationStarted()
        onStopped: if (root.reportsFrames) Motion.animationFinished()
    }

    function play() {
        player.stop()
        if (root.plays) {
            root.motionClock = 0
            player.restart()
        } else {
            root.motionClock = -1
        }
    }

    onSlideIdChanged: play()
    onPlayTokenChanged: play()
    onPlaysChanged: {
        // Animations coupées ou suspendues en cours de route : tout se met en place d'un coup.
        if (!plays) {
            player.stop()
            root.motionClock = -1
        }
    }

    function ease(progress) {
        const x = Math.max(0, Math.min(1, progress))
        return 1 - Math.pow(1 - x, 3)
    }

    function escapeHtml(text) {
        return text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
    }

    // Texte révélé mot à mot ou ligne à ligne : tout le texte est mis en page d'emblée, les mots à
    // venir sont transparents. Rien ne se déplace quand un mot apparaît.
    function revealedText(text, effect, reveal) {
        const hide = (part) => part.length > 0 ? '<font color="#00000000">' + root.escapeHtml(part) + '</font>' : ""
        if (effect === "lines") {
            const lines = text.split("\n")
            const shown = Math.ceil(reveal * lines.length - 0.0001)
            return lines.map((line, index) => index < shown ? root.escapeHtml(line) : hide(line)).join("<br>")
        }
        const tokens = text.split(/(\s+)/)
        const total = tokens.filter(token => token.trim().length > 0).length
        const shown = Math.ceil(reveal * total - 0.0001)
        let seen = 0
        let html = ""
        for (const token of tokens) {
            if (token.trim().length === 0) {
                html += token.indexOf("\n") >= 0 ? "<br>" : " "
                continue
            }
            html += seen < shown ? root.escapeHtml(token) : hide(token)
            ++seen
        }
        return html
    }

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
            orientation: root.background.horizontal === true ? Gradient.Horizontal : Gradient.Vertical
            GradientStop { position: 0.0; color: root.background.from || "#000000" }
            GradientStop { position: 1.0; color: root.background.to || "#000000" }
        }
    }

    // Cadrage du média de fond : « cover » remplit l'écran (quitte à rogner), « contain » le montre en entier.
    readonly property bool coverFit: (root.background.fit || (root.slide.layout === "media" ? "contain" : "cover")) === "cover"
    readonly property real mediaOpacity: root.background.opacity === undefined ? 1 : root.background.opacity

    Image {
        anchors.fill: parent
        visible: root.kind === "image" && root.mediaVisible
        source: visible ? (root.background.source || "") : ""
        fillMode: root.coverFit ? Image.PreserveAspectCrop : Image.PreserveAspectFit
        opacity: root.mediaOpacity
        asynchronous: true
        cache: true
    }

    VideoOutput {
        id: video
        anchors.fill: parent
        visible: root.kind === "video" && root.showVideo && root.mediaVisible
        fillMode: root.coverFit ? VideoOutput.PreserveAspectCrop : VideoOutput.PreserveAspectFit
        opacity: root.mediaOpacity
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
        fillMode: root.coverFit ? Image.PreserveAspectCrop : Image.PreserveAspectFit
        opacity: root.mediaOpacity
        asynchronous: true
        cache: true
    }

    // Assombrissement du fond : un voile noir sous le texte, pour le garder lisible sur une image claire.
    Rectangle {
        anchors.fill: parent
        visible: (root.background.dim || 0) > 0 && !root.missing
        color: "black"
        opacity: root.background.dim || 0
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
            readonly property var motion: modelData.motion || ({})
            readonly property bool moves: motion.moves === true && root.motionClock >= 0
            // L'objet repart-il ? (tenue écoulée, et une sortie est prévue)
            readonly property bool leaving: moves && motion.holdMs > 0 && motion.out !== "none"
                                            && root.motionClock >= motion.delayMs + motion.durationMs + motion.holdMs
            readonly property string effect: !moves ? "none" : (leaving ? motion.out : motion["in"])
            // 0 : pas encore là, ou reparti ; 1 : en place.
            readonly property real reveal: {
                if (!moves)
                    return 1
                if (leaving)
                    return 1 - root.ease((root.motionClock - motion.delayMs - motion.durationMs - motion.holdMs) / motion.durationMs)
                if (motion["in"] === "none")
                    return 1
                return root.ease((root.motionClock - motion.delayMs) / motion.durationMs)
            }
            readonly property bool stepped: effect === "mask" || effect === "words" || effect === "lines" || effect === "none"
            readonly property real baseOpacity: modelData.opacity === undefined ? 1 : modelData.opacity

            x: modelData.x * root.width
            y: modelData.y * root.height
            width: modelData.w * root.width
            height: modelData.h * root.height
            opacity: baseOpacity * (stepped ? (reveal > 0 ? 1 : 0) : reveal)
            visible: !(textual && root.hideText)

            transform: [
                Translate {
                    x: holder.effect === "slide-left" ? (1 - holder.reveal) * 180
                       : (holder.effect === "slide-right" ? -(1 - holder.reveal) * 180 : 0)
                    y: holder.effect === "rise" || holder.effect === "sink" ? (1 - holder.reveal) * 80 : 0
                },
                Scale {
                    origin.x: holder.width / 2
                    origin.y: holder.height / 2
                    xScale: holder.effect === "zoom" ? 0.86 + 0.14 * holder.reveal : 1
                    yScale: xScale
                }
            ]

            // Apparition masquée : le contenu se dévoile de gauche à droite, sans se déplacer.
            Item {
                width: holder.effect === "mask" ? holder.width * holder.reveal : holder.width
                height: holder.height
                clip: holder.effect === "mask"

                Item {
                    id: inner
                    width: holder.width
                    height: holder.height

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

                    // Objet vidéo : à l'antenne (et sur le moniteur du programme), l'image du lecteur du direct ;
                    // ailleurs, son image fixe et sa durée — jamais une lecture qui n'a pas lieu.
                    Loader {
                        anchors.fill: parent
                        active: holder.modelData.type === "video" && !root.hideMedia
                        sourceComponent: Item {
                            readonly property var media: holder.modelData
                            readonly property bool playsHere: root.showVideo && !media.missing

                            VideoOutput {
                                id: objectVideo
                                anchors.fill: parent
                                visible: parent.playsHere
                                fillMode: parent.media.fit === "cover" ? VideoOutput.PreserveAspectCrop : VideoOutput.PreserveAspectFit
                                Component.onCompleted: if (parent.playsHere) MediaEngine.attachSink(objectVideo.videoSink)
                                Component.onDestruction: MediaEngine.detachSink(objectVideo.videoSink)
                            }

                            Image {
                                id: objectPoster
                                anchors.fill: parent
                                readonly property bool wanted: !parent.playsHere && root.operatorView && (parent.media.source || "").length > 0
                                visible: wanted && status === Image.Ready
                                source: wanted ? "image://poster/" + encodeURIComponent(parent.media.source) : ""
                                fillMode: parent.media.fit === "cover" ? Image.PreserveAspectCrop : Image.PreserveAspectFit
                                asynchronous: true
                                cache: true
                            }

                            Rectangle {
                                anchors.fill: parent
                                visible: !parent.playsHere && root.operatorView && !objectPoster.visible
                                color: "#1d222b"
                                border.width: 3
                                border.color: parent.media.missing ? "#ff5d5d" : "#55ffffff"
                            }

                            Rectangle {
                                visible: !parent.playsHere && root.operatorView
                                x: 24
                                y: parent.height - height - 24
                                width: objectTag.implicitWidth + 44
                                height: objectTag.implicitHeight + 24
                                radius: 14
                                color: "#d90e1013"

                                Text {
                                    id: objectTag
                                    anchors.centerIn: parent
                                    readonly property int seconds: Math.round((holder.modelData.durationMs || 0) / 1000)
                                    text: holder.modelData.missing ? qsTr("Vidéo introuvable : %1").arg(holder.modelData.mediaName || "")
                                                                   : qsTr("Vidéo") + (seconds > 0 ? " · " + Math.floor(seconds / 60) + ":"
                                                                                       + (seconds % 60 < 10 ? "0" : "") + (seconds % 60) : "")
                                    color: holder.modelData.missing ? "#ff8a8a" : "#eceef2"
                                    font.pixelSize: 48
                                    font.weight: Font.DemiBold
                                }
                            }
                        }
                    }

                    // Fond de lisibilité : un aplat sombre juste derrière le texte, à ses dimensions.
                    Rectangle {
                        readonly property real pad: holder.modelData.scrimPadding || 0
                        visible: holder.textual && (holder.modelData.scrimOpacity || 0) > 0 && label.contentWidth > 0
                        x: (label.horizontalAlignment === Text.AlignLeft ? 0
                            : (label.horizontalAlignment === Text.AlignRight ? inner.width - label.contentWidth
                                                                             : (inner.width - label.contentWidth) / 2)) - pad
                        y: (label.verticalAlignment === Text.AlignTop ? 0
                            : (label.verticalAlignment === Text.AlignBottom ? inner.height - label.contentHeight
                                                                            : (inner.height - label.contentHeight) / 2)) - pad * 0.5
                        width: label.contentWidth + 2 * pad
                        height: label.contentHeight + pad
                        radius: 14
                        color: holder.modelData.scrimColor || "#000000"
                        opacity: holder.modelData.scrimOpacity || 0
                    }

                    // Contour : le même texte, décalé tout autour, sous le texte lui-même.
                    Repeater {
                        model: holder.textual && (holder.modelData.outlineWidth || 0) > 0 ? 8 : 0

                        Text {
                            required property int index
                            readonly property real spread: holder.modelData.outlineWidth || 0
                            x: Math.cos(index * Math.PI / 4) * spread
                            y: Math.sin(index * Math.PI / 4) * spread
                            width: inner.width
                            height: inner.height
                            text: label.text
                            textFormat: label.textFormat
                            color: holder.modelData.outlineColor || "#000000"
                            font: label.font
                            horizontalAlignment: label.horizontalAlignment
                            verticalAlignment: label.verticalAlignment
                            wrapMode: label.wrapMode
                            lineHeight: label.lineHeight
                            fontSizeMode: Text.FixedSize
                        }
                    }

                    Text {
                        id: label
                        anchors.fill: parent
                        visible: holder.textual
                        readonly property string plain: holder.modelData.type === "countdown" ? root.countdownText(holder.modelData.seconds || 0)
                                                                                           : (holder.modelData.text || "")
                        readonly property bool revealing: holder.effect === "words" || holder.effect === "lines"
                        textFormat: revealing ? Text.StyledText : Text.PlainText
                        text: revealing ? root.revealedText(plain, holder.effect, holder.reveal) : plain
                        color: holder.modelData.color || "#ffffff"
                        font.family: holder.modelData.font && holder.modelData.font.length > 0 ? holder.modelData.font
                                                                                              : Qt.application.font.family
                        font.pixelSize: Math.max(8, holder.modelData.size || 72)
                        font.weight: holder.modelData.weight || 600
                        font.capitalization: holder.modelData.uppercase === true ? Font.AllUppercase : Font.MixedCase
                        font.letterSpacing: holder.modelData.letterSpacing || 0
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
        }
    }

    Component.onCompleted: {
        if (root.showVideo)
            MediaEngine.attachSink(video.videoSink)
        play()
    }

    Component.onDestruction: {
        if (root.showVideo)
            MediaEngine.detachSink(video.videoSink)
        if (player.running && root.reportsFrames)
            Motion.animationFinished()
    }
}
