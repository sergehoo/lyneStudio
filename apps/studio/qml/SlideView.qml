import QtQuick
import Lyne.Backend

// Cadre 16:9 qui affiche une diapositive résolue, avec les calques de
// sécurité. La même vue sert aux sorties et aux aperçus : ce que voit
// l'opérateur est ce que voit l'assemblée. Quand `animated` est vrai, les
// mouvements des objets se jouent et une diapositive qui le demande arrive
// en fondu sur la précédente ; sinon tout est en place, immobile.
Item {
    id: root

    property var slide: ({})
    property bool black: false
    property bool safety: false
    property var safetySlide: ({})
    property bool textCleared: false
    property bool mediaCleared: false
    // Lecteur d'une séquence de montage (SequencePlayer) : la sortie et le moniteur du programme donnent celui du
    // programme, l'aperçu le sien ; sans lecteur, une séquence se montre immobile (vignettes).
    property var sequencePlayer: null
    readonly property bool isSequence: (slide.layout || "") === "sequence"
    // Calque des annonces, par-dessus le programme (sous Sécurité et Noir) ; vide : pas d'annonces.
    property var announcementSlide: ({})
    readonly property bool announcing: (announcementSlide.objects || []).length > 0 || announcementSlide.background !== undefined
    property bool showVideo: false
    property real liveSince: 0
    property bool operatorView: false
    property bool animated: false
    property int playToken: 0
    property bool reportsFrames: false
    // Repères de la régie : zones de sécurité (jamais sur une sortie publique).
    property bool guides: false
    // Fond épinglé du programme (composition en direct) : dessiné dessous, il ne change pas avec les diapositives ;
    // celles-ci n'apportent que leur texte et leurs cadres, en fondu entre elles.
    property var pinnedBackground: ({})
    // Bande défilante du programme (composition en direct) : au-dessus du contenu, sous les annonces.
    property var ticker: ({})
    // Bandeau : une diapositive résolue en bandeau (fond transparent), par-dessus la base, sous la bande défilante.
    property var band: ({})
    readonly property bool banded: (band.id || "").length > 0
    property var lastBand: ({})
    // Incrustation (PiP) : entre le fond de la base et son texte.
    property var pip: ({})
    // Caméra en base : elle remplace la diapositive (dont le texte est masqué) ; ce qui passe par-dessus reste.
    property var baseSource: ({})
    readonly property bool sourceBased: (baseSource.id || "").length > 0
    onBandChanged: if (root.banded) root.lastBand = root.band
    readonly property bool pinned: (pinnedBackground.kind || "").length > 0
    onPinnedChanged: show()

    function contentOf(description) {
        if (!root.pinned || !description || description.id === undefined)
            return description || ({})
        const content = Object.assign({}, description)
        content.background = { kind: "transparent" }
        content.themeLayers = (description.themeLayers || []).filter(layer => layer.type !== "image")
        return content
    }

    readonly property string slideId: slide.id || ""
    property string shownId: ""

    clip: true

    function usesVideo(description) {
        return ((description || {}).background || {}).kind === "video"
    }

    // Une diapositive qui change (pas une retouche de la même) peut arriver en fondu.
    function show() {
        const incoming = root.slide || ({})
        const transition = incoming.transition || ({})
        const changed = root.slideId !== root.shownId
        fade.stop()
        if (changed && root.animated && Motion.active && transition.type === "fade" && root.shownId.length > 0
                && !usesVideo(incoming) && !usesVideo(front.slide)) {
            back.slide = front.slide
            back.opacity = 1
            front.opacity = 0
            fade.duration = transition.durationMs || 400
            front.slide = contentOf(incoming)
            fade.restart()
        } else {
            back.opacity = 0
            front.opacity = 1
            front.slide = contentOf(incoming)
        }
        root.shownId = root.slideId
    }

    onSlideChanged: show()
    Component.onCompleted: show()

    Rectangle { anchors.fill: parent; color: "black" }

    Item {
        id: stage
        width: 1920
        height: 1080
        anchors.centerIn: parent
        scale: Math.min(root.width / width, root.height / height)

        // Le fond épinglé : une seule surface, jamais recréée quand la diapositive change (la vidéo continue).
        SlideLayer {
            id: pinnedLayer
            objectName: "pinnedBackgroundLayer"
            visible: root.pinned
            slide: root.pinned ? ({ id: "fond-epingle", layout: "blank", background: root.pinnedBackground, objects: [],
                                    band: { present: false } }) : ({})
            hideMedia: root.mediaCleared
            showVideo: root.showVideo
            operatorView: root.operatorView
        }

        // La diapositive qui s'efface pendant un fondu : immobile, sans vidéo.
        SlideLayer {
            id: back
            textParent: backText
            visible: opacity > 0
            opacity: 0
            hideText: root.textCleared || root.sourceBased
            hideMedia: root.mediaCleared
        }

        SlideLayer {
            id: front
            textParent: frontText
            hideText: root.textCleared || root.sourceBased
            hideMedia: root.mediaCleared
            showVideo: root.showVideo
            liveSince: root.liveSince
            operatorView: root.operatorView
            animated: root.animated
            playToken: root.playToken
            reportsFrames: root.reportsFrames
        }

        // Séquence de montage : ses pistes, au-dessus du fond noir de sa diapositive.
        SequenceLayer {
            visible: root.isSequence
            player: root.isSequence && root.sequencePlayer && root.sequencePlayer.loaded
                    && root.sequencePlayer.slideId === (root.slide.id || "") ? root.sequencePlayer : null
            poster: root.isSequence ? (root.slide.posterLayers || []) : []
            hideText: root.textCleared
            hideMedia: root.mediaCleared
            operatorView: root.operatorView
        }

        NumberAnimation {
            id: fade
            target: front
            property: "opacity"
            from: 0
            to: 1
            easing.type: Easing.InOutQuad
            onStopped: {
                front.opacity = 1
                back.opacity = 0
                back.slide = ({})
            }
        }

        // Incrustation, puis le texte de la base par-dessus (dessiné ici par ses diapositives, voir SlideLayer.textParent) :
        // aucun média ne passe au-dessus d'un texte.
        PipLayer {
            objectName: "baseSourceLayer"
            pip: root.baseSource
        }
        PipLayer {
            objectName: "pipLayer"
            pip: root.pip
        }
        Item {
            id: backText
            width: 1920
            height: 1080
            opacity: back.opacity
            visible: back.visible
        }
        Item {
            id: frontText
            width: 1920
            height: 1080
            opacity: front.opacity
        }

        SlideLayer {
            id: bandLayer
            objectName: "bandLayer"
            visible: opacity > 0
            opacity: root.banded ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 200; easing.type: Easing.InOutQuad } }
            // Garde le dernier bandeau pendant qu'il s'efface.
            slide: root.banded ? root.band : root.lastBand
            operatorView: root.operatorView
        }

        TickerLayer {
            objectName: "tickerLayer"
            ticker: root.ticker
        }

        // Annonces : recouvrent le programme sans le modifier ; leur fond vidéo reste immobile.
        SlideLayer {
            objectName: "announcementLayer"
            visible: root.announcing
            slide: root.announcing ? root.announcementSlide : ({})
            operatorView: root.operatorView
            animated: root.animated
        }

        // Diapositive de sécurité : recouvre le contenu sans le modifier.
        SlideLayer {
            visible: root.safety
            slide: root.safetySlide
        }

        // Noir : au-dessus de tout, le contenu reste intact dessous.
        Rectangle {
            anchors.fill: parent
            visible: root.black
            color: "black"
        }

        // Zones de sécurité : hors de la plus grande, un écran ou un vidéoprojecteur peut rogner
        // l'image ; dans la plus petite, un titre reste lisible partout. Repères de régie seulement.
        Item {
            anchors.fill: parent
            visible: root.guides && RegieView.safeZones

            Rectangle {
                anchors.centerIn: parent
                width: parent.width * 0.93
                height: parent.height * 0.93
                color: "transparent"
                border.width: 4
                border.color: "#8822b8cf"
            }
            Rectangle {
                anchors.centerIn: parent
                width: parent.width * 0.90
                height: parent.height * 0.90
                color: "transparent"
                border.width: 4
                border.color: "#aaf2a31b"
            }
        }
    }
}
