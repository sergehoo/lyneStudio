import QtQuick
import QtMultimedia
import Lyne.Backend

// Incrustation (PiP) : une image ou une vidéo dans un cadre, au-dessus du fond de la base et sous tout texte (la vue
// dessine le texte de la base par-dessus). La vidéo vient du pool des sources : un seul lecteur, muet, en boucle,
// partagé par toutes les vues qui l'affichent.
Item {
    id: root

    property var pip: ({})
    readonly property bool shown: (pip.id || "").length > 0
    // Garde la dernière incrustation pendant qu'elle s'efface.
    property var lastPip: ({})
    onPipChanged: if (shown) lastPip = pip
    readonly property var current: shown ? pip : lastPip
    // Une vidéo ou une caméra : des images du pool des sources ; sinon une image fixe.
    readonly property bool isVideo: current.kind === "video" || current.kind === "camera"
    readonly property url videoUrl: shown && isVideo ? (pip.source || "") : ""
    // Une source réseau perdue (téléphone coupé plus de 3 s) n'est plus montrée ; une coupure brève garde l'image figée.
    readonly property bool sourceShown: {
        Sources.revision
        return !root.isVideo || Sources.stateOf(root.videoUrl).visible !== false
    }

    width: 1920
    height: 1080
    visible: opacity > 0
    opacity: shown ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 200; easing.type: Easing.InOutQuad } }

    Rectangle {
        objectName: "pipFrame"
        x: (root.current.x || 0) * root.width
        y: (root.current.y || 0) * root.height
        width: (root.current.w || 0) * root.width
        height: (root.current.h || 0) * root.height
        color: "black"
        clip: true

        // Rien n'est créé tant qu'il n'y a rien à montrer : chaque vue (vignettes comprises) porte cette couche.
        Loader {
            anchors.fill: parent
            active: !root.isVideo && root.visible
            sourceComponent: Image {
                source: root.current.source || ""
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                cache: true
                sourceSize.width: Math.min(1920, Math.ceil(width))
            }
        }
        Loader {
            anchors.fill: parent
            active: root.isVideo && root.visible
            opacity: root.sourceShown ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 300 } }
            sourceComponent: VideoOutput {
                id: video
                fillMode: VideoOutput.PreserveAspectCrop
                property url attached: ""
                readonly property url wanted: root.videoUrl
                // Abonnée au pool tant que l'incrustation est montrée ; pendant qu'elle s'efface, la dernière image reste.
                function rebind() {
                    if (video.attached.toString().length > 0)
                        Sources.detach(video.attached, video.videoSink)
                    video.attached = video.wanted
                    if (video.wanted.toString().length > 0)
                        Sources.attach(video.wanted, video.videoSink)
                }
                onWantedChanged: rebind()
                Component.onCompleted: rebind()
                Component.onDestruction: {
                    if (video.attached.toString().length > 0)
                        Sources.detach(video.attached, video.videoSink)
                }
            }
        }
    }
}
