import QtQuick

// Cadre 16:9 qui affiche une diapositive résolue, avec les calques de
// sécurité. La même vue sert aux sorties et aux aperçus : ce que voit
// l'opérateur est ce que voit l'assemblée.
Item {
    id: root

    property var slide: ({})
    property bool black: false
    property bool safety: false
    property var safetySlide: ({})
    property bool textCleared: false
    property bool mediaCleared: false
    property bool showVideo: false
    property real liveSince: 0
    property bool operatorView: false

    clip: true

    Rectangle { anchors.fill: parent; color: "black" }

    Item {
        id: stage
        width: 1920
        height: 1080
        anchors.centerIn: parent
        scale: Math.min(root.width / width, root.height / height)

        SlideLayer {
            slide: root.slide
            hideText: root.textCleared
            hideMedia: root.mediaCleared
            showVideo: root.showVideo
            liveSince: root.liveSince
            operatorView: root.operatorView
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
    }
}
