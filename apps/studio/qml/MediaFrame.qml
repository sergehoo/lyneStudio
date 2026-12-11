import QtQuick
import QtQuick.Effects
import QtMultimedia
import Lyne.Backend

// Un média (image ou vidéo) placé dans son cadre selon un mode de mise à l'échelle :
//   contain — Ajuster : entier, avec des bandes si les proportions diffèrent ;
//   cover   — Remplir : remplit le cadre, quitte à rogner ;
//   stretch — Étirer : déformé pour remplir exactement le cadre ;
//   blur    — Remplir avec flou : entier, posé sur un fond fait de lui-même, agrandi et flouté.
// Cadrage : focusX / focusY choisissent la partie gardée quand le média dépasse du cadre
// (0 : gauche ou haut, 0,5 : centre, 1 : droite ou bas) ; zoom l'agrandit (1 : taille du mode).
// La même pièce sert à la sortie, aux moniteurs, aux vignettes et à l'éditeur : ce qui est réglé
// est ce qui est projeté.
Item {
    id: frame

    property string kind: "image"          // image | video
    property string source: ""             // URL du fichier
    property string fit: "contain"
    property real focusX: 0.5
    property real focusY: 0.5
    property real zoom: 1
    property bool live: false              // vidéo : l'image du lecteur du direct
    property bool poster: false            // vidéo hors direct : son image fixe
    property size intrinsicSize: Qt.size(0, 0)   // taille connue par la bibliothèque, en attendant l'image
    property var engine: MediaEngine       // le lecteur qui alimente la vidéo : celui du direct, ou celui de l'aperçu

    clip: true

    // Le poster d'une vidéo est-il affiché ? (sinon la régie montre le nom du média)
    readonly property bool posterShown: frontPoster.visible

    readonly property size naturalSize: {
        if (kind === "image" && still.status === Image.Ready && still.implicitWidth > 0)
            return Qt.size(still.implicitWidth, still.implicitHeight)
        if (kind === "video" && live && video.sourceRect.width > 0)
            return Qt.size(video.sourceRect.width, video.sourceRect.height)
        if (kind === "video" && frontPoster.status === Image.Ready && frontPoster.implicitWidth > 0)
            return Qt.size(frontPoster.implicitWidth, frontPoster.implicitHeight)
        if (intrinsicSize.width > 0 && intrinsicSize.height > 0)
            return intrinsicSize
        return Qt.size(16, 9)
    }

    function place(mode, z, fx, fy) {
        const W = frame.width, H = frame.height
        const w = frame.naturalSize.width, h = frame.naturalSize.height
        let pw, ph
        if (mode === "stretch") {
            pw = W * z
            ph = H * z
        } else {
            const s = (mode === "cover" ? Math.max(W / w, H / h) : Math.min(W / w, H / h)) * z
            pw = w * s
            ph = h * s
        }
        return Qt.rect((W - pw) * fx, (H - ph) * fy, pw, ph)
    }

    readonly property string frontMode: fit === "blur" ? "contain" : (fit === "cover" || fit === "stretch" ? fit : "contain")
    readonly property rect frontRect: place(frontMode, Math.max(1, zoom), focusX, focusY)
    readonly property rect backRect: place("cover", 1, 0.5, 0.5)
    readonly property string posterUrl: source.length > 0 ? "image://poster/" + encodeURIComponent(source) : ""

    // --- Fond flouté (Remplir avec flou) -------------------------------------------------------------
    Item {
        id: backdrop
        visible: frame.fit === "blur"
        x: frame.backRect.x
        y: frame.backRect.y
        width: frame.backRect.width
        height: frame.backRect.height

        Image {
            id: backStill
            anchors.fill: parent
            visible: false
            source: backdrop.visible && frame.kind === "image" ? frame.source : (backdrop.visible && frame.kind === "video" && !frame.live ? frame.posterUrl : "")
            fillMode: Image.Stretch
            asynchronous: true
            cache: true
        }

        VideoOutput {
            id: backVideo
            anchors.fill: parent
            visible: false
            fillMode: VideoOutput.Stretch
        }

        MultiEffect {
            anchors.fill: parent
            source: frame.kind === "video" && frame.live ? backVideo : backStill
            blurEnabled: true
            blurMax: 64
            blur: 1.0
            brightness: -0.12
        }
    }

    // --- Le média lui-même ---------------------------------------------------------------------------
    Item {
        x: frame.frontRect.x
        y: frame.frontRect.y
        width: frame.frontRect.width
        height: frame.frontRect.height

        Image {
            id: still
            anchors.fill: parent
            visible: frame.kind === "image"
            source: visible ? frame.source : ""
            fillMode: Image.Stretch
            asynchronous: true
            cache: true
        }

        VideoOutput {
            id: video
            anchors.fill: parent
            visible: frame.kind === "video" && frame.live
            fillMode: VideoOutput.Stretch
        }

        Image {
            id: frontPoster
            anchors.fill: parent
            readonly property bool wanted: frame.kind === "video" && !frame.live && frame.poster && frame.source.length > 0
            visible: wanted && status === Image.Ready
            source: wanted ? frame.posterUrl : ""
            fillMode: Image.Stretch
            asynchronous: true
            cache: true
        }
    }

    // Le lecteur alimente cette surface tant qu'elle montre la vidéo en direct. Il peut changer (une séquence
    // donne un lecteur à chaque clip) ou disparaître : la surface se désabonne de l'ancien, s'abonne au nouveau.
    property var attachedEngine: null
    readonly property bool attached: attachedEngine !== null
    function updateSinks() {
        const want = frame.kind === "video" && frame.live && frame.engine ? frame.engine : null
        if (want === frame.attachedEngine)
            return
        if (frame.attachedEngine) {
            frame.attachedEngine.detachSink(video.videoSink)
            frame.attachedEngine.detachSink(backVideo.videoSink)
        }
        frame.attachedEngine = want
        if (want) {
            want.attachSink(video.videoSink)
            want.attachSink(backVideo.videoSink)
        }
    }
    onLiveChanged: updateSinks()
    onKindChanged: updateSinks()
    onEngineChanged: updateSinks()
    Component.onCompleted: updateSinks()
    Component.onDestruction: {
        if (frame.attachedEngine) {
            frame.attachedEngine.detachSink(video.videoSink)
            frame.attachedEngine.detachSink(backVideo.videoSink)
        }
    }
}
