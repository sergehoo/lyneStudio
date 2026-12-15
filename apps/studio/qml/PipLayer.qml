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
    readonly property bool isVideo: current.kind === "video"
    readonly property url videoUrl: shown && isVideo ? (pip.source || "") : ""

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

        Image {
            anchors.fill: parent
            visible: !root.isVideo
            source: !root.isVideo ? (root.current.source || "") : ""
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            cache: true
            sourceSize.width: Math.min(1920, Math.ceil(width))
        }
        VideoOutput {
            id: video
            anchors.fill: parent
            visible: root.isVideo
            fillMode: VideoOutput.PreserveAspectCrop
            property url attached: ""
        }
    }

    function rebind() {
        if (video.attached.toString().length > 0)
            Sources.detach(video.attached, video.videoSink)
        video.attached = root.videoUrl
        if (root.videoUrl.toString().length > 0)
            Sources.attach(root.videoUrl, video.videoSink)
    }
    onVideoUrlChanged: rebind()
    Component.onCompleted: rebind()
    Component.onDestruction: {
        if (video.attached.toString().length > 0)
            Sources.detach(video.attached, video.videoSink)
    }
}
