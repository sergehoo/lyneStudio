pragma Singleton

import QtQuick
import Lyne.Backend

// Réglages d'affichage de la régie partagés entre ses zones. Ils ne touchent
// jamais une sortie publique.
QtObject {
    // Zones de sécurité dessinées sur les aperçus : action (93 %) et titres (90 %).
    property bool safeZones: false
    // La sortie que montre le cadre de sortie : audience (Assemblée), stage (Retour scène) ou test.
    property string frameOutput: "audience"
    // Objet de la diapositive en cours de retouche : le même dans l'inspecteur et dans la scène.
    property string selectedObjectId: ""
    // Clip choisi dans la timeline d'une séquence : le même dans l'éditeur et dans l'inspecteur.
    property string selectedClipId: ""
    // Couleurs choisies pendant la séance, les plus récentes d'abord (palette « Récentes »).
    property var recentColors: []
    // Espace Bible : un clic sur un verset l'envoie à l'antenne (sinon il l'ouvre seul, pour préparer).
    property bool bibleClickLive: true
    // Espace Régie : un clic sur une carte ou une vignette l'envoie à l'antenne (sinon il la prépare dans PREVIEW).
    property bool regieClickLive: false
    // Ce qui joue au programme — un média (vidéo, son, fond vidéo) ou une séquence : un seul état, lu par la barre
    // de commande, le déroulé et le retour scène.
    readonly property bool sequenceOnAir: ProgramSequence.loaded
    readonly property bool playbackActive: sequenceOnAir || MediaEngine.loaded
    readonly property real playbackPosition: sequenceOnAir ? ProgramSequence.position : MediaEngine.position
    readonly property real playbackDuration: sequenceOnAir ? ProgramSequence.duration : MediaEngine.duration
    readonly property bool playbackLooping: sequenceOnAir ? ProgramSequence.looping : MediaEngine.looping
    // "playing", "paused", "ended", "stopped" ; vide sans lecture au programme.
    readonly property string playbackState: !playbackActive ? ""
        : ((sequenceOnAir ? ProgramSequence.ended : MediaEngine.ended) ? "ended"
        : ((sequenceOnAir ? ProgramSequence.playing : MediaEngine.state === "playing") ? "playing"
        : (playbackPosition > 0 ? "paused" : "stopped")))
    readonly property string playbackStateLabel: playbackState === "playing" ? qsTr("En lecture")
        : (playbackState === "paused" ? qsTr("En pause")
        : (playbackState === "ended" ? qsTr("Terminé") : qsTr("À l'arrêt")))
    readonly property string playbackRemaining: formatTime(Math.max(0, playbackDuration - playbackPosition))
    // Le temps qui reste d'abord, pour qu'il reste lisible dans une ligne étroite : « ▶ −0:12 · En lecture »,
    // « ❚❚ −0:12 · En pause », « ▶ En boucle », « ■ Terminé ».
    readonly property string playbackLine: !playbackActive ? ""
        : (playbackState === "playing" ? "▶ " : (playbackState === "paused" ? "❚❚ " : "■ "))
          + (playbackState === "ended" ? playbackStateLabel
             : (playbackLooping ? qsTr("En boucle") : "−" + playbackRemaining + " · " + playbackStateLabel))
    function formatTime(ms) {
        const total = Math.floor(Math.max(0, ms) / 1000)
        const hours = Math.floor(total / 3600)
        const minutes = Math.floor((total % 3600) / 60)
        const seconds = total % 60
        return (hours > 0 ? hours + ":" + String(minutes).padStart(2, "0") : String(minutes)) + ":" + String(seconds).padStart(2, "0")
    }

    function rememberColor(color) {
        if (!color)
            return
        recentColors = [color].concat(recentColors.filter(c => c !== color)).slice(0, 8)
    }
}
