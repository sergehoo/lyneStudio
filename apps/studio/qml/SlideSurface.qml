import QtQuick
import QtMultimedia
import Lyne.Backend

// Rendu d'un contenu 16:9 : diapositive, mire ou vidéo, avec les calques de
// sécurité (diapositive de sécurité, noir). La même surface sert à la sortie
// publique et aux aperçus de régie : ce que voit l'opérateur est ce que voit
// l'assemblée.
Item {
    id: root

    property string title: ""
    property string body: ""
    property string mode: "slide"      // "slide", "pattern" ou "video"
    property bool black: false
    property bool safety: false
    property bool textCleared: false
    property string safetyTitle: ""
    property string safetyBody: ""
    property string patternCaption: ""
    property bool showVideo: false     // inscrit la surface auprès du moteur média

    clip: true

    Rectangle { anchors.fill: parent; color: "black" }

    // Scène de référence 1920 × 1080, mise à l'échelle en conservant le ratio.
    Item {
        id: stage
        width: 1920
        height: 1080
        anchors.centerIn: parent
        scale: Math.min(root.width / width, root.height / height)

        Rectangle {
            anchors.fill: parent
            visible: root.mode === "slide"
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#0f2742" }
                GradientStop { position: 1.0; color: "#07101c" }
            }
        }

        TestPattern {
            anchors.fill: parent
            visible: root.mode === "pattern"
            caption: root.patternCaption
        }

        Rectangle {
            anchors.fill: parent
            visible: root.mode === "video"
            color: "black"
        }

        VideoOutput {
            id: video
            anchors.fill: parent
            visible: root.mode === "video" && root.showVideo
            fillMode: VideoOutput.PreserveAspectFit
        }

        Column {
            visible: root.mode === "slide" && !root.textCleared
            anchors.centerIn: parent
            width: parent.width * 0.84
            spacing: 48

            Text {
                width: parent.width
                text: root.title
                color: "white"
                font.pixelSize: 124
                font.weight: Font.Bold
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
            }

            Text {
                width: parent.width
                text: root.body
                color: "#dfe8f5"
                font.pixelSize: 66
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                lineHeight: 1.15
            }
        }

        // Diapositive de sécurité : recouvre le contenu sans le modifier.
        Rectangle {
            anchors.fill: parent
            visible: root.safety
            color: "#101a26"

            Column {
                anchors.centerIn: parent
                width: parent.width * 0.8
                spacing: 40

                Text {
                    width: parent.width
                    text: root.safetyTitle
                    color: "white"
                    font.pixelSize: 104
                    font.weight: Font.DemiBold
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                }

                Text {
                    width: parent.width
                    text: root.safetyBody
                    color: "#c8d3e2"
                    font.pixelSize: 56
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                }
            }
        }

        // Noir : au-dessus de tout, le contenu reste intact dessous.
        Rectangle {
            anchors.fill: parent
            visible: root.black
            color: "black"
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
