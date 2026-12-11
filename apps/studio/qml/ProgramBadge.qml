import QtQuick
import Lyne.Backend

// L'étiquette de ce qui est au programme, telle que la décide l'état d'antenne
// (Air) et lui seul : rouge plein « EN DIRECT » uniquement quand la sortie de
// l'Assemblée affiche réellement ; « AU PROGRAMME » en contour gris quand la
// sortie est fermée, en cours d'ouverture ou que son écran est perdu ;
// « RÉPÉTITION » en ambre. La même pièce sert au déroulé, aux vignettes et au
// moniteur : ils ne peuvent pas se contredire.
Rectangle {
    id: root

    property bool zone: false        // grand format, en tête de moniteur
    property bool withNote: false    // ajoute la raison : « · sortie fermée »
    property bool onPicture: false   // posée sur une image : fond sombre, pour rester lisible

    readonly property bool filled: Air.program === "live" || Air.program === "rehearsal"
    readonly property color tint: Theme.tone(Air.programTone)
    readonly property string fullText: Air.programBadge + (withNote && Air.programNote.length > 0 ? " · " + Air.programNote : "")

    implicitWidth: label.implicitWidth + (zone ? 14 : 10)
    implicitHeight: zone ? 22 : 16
    width: implicitWidth
    height: implicitHeight
    radius: zone ? 4 : 3
    color: filled ? tint : (onPicture ? "#e6121418" : "transparent")
    border.width: filled ? 0 : 1
    border.color: tint

    Text {
        id: label
        anchors.centerIn: parent
        text: root.fullText
        color: Air.program === "live" ? "white"
             : (Air.program === "rehearsal" ? Theme.onBright
             : (Air.program === "program" ? Theme.text : Theme.textDim))
        font.pixelSize: root.zone ? Theme.fontZone : 9
        font.weight: Font.Bold
        font.letterSpacing: root.zone ? 0.8 : 0
    }
}
