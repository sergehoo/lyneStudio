pragma Singleton

import QtQuick

// Jetons visuels de Lyne Studio. Le code couleur est celui du cahier des
// charges : rouge = direct, ambre = aperçu/suivant, bleu = sélection,
// violet = suggestion de l'IA. S'y ajoutent : turquoise = diffusion en ligne
// (jamais confondue avec la projection en salle), vert = en état de marche,
// ambre clair = à surveiller, rouge clair = panne.
QtObject {
    readonly property color bg: "#121418"
    readonly property color panel: "#1b1e24"
    readonly property color panelAlt: "#23272f"
    readonly property color field: "#0e1013"
    readonly property color border: "#333946"
    readonly property color text: "#eceef2"
    readonly property color textDim: "#9aa2b1"

    readonly property color live: "#e8254f"
    readonly property color preview: "#f2a31b"
    readonly property color selection: "#3d8bfd"
    readonly property color ai: "#9b6dff"
    readonly property color stream: "#22b8cf"
    // Texte posé sur un aplat ambre ou turquoise : sombre, pour rester lisible.
    readonly property color onBright: "#1a1200"

    // « Au programme » sans être projeté (sortie fermée, écran perdu) : un gris clair, jamais le rouge du direct.
    readonly property color program: "#c6cedb"

    readonly property color ok: "#35c27a"
    readonly property color warn: "#f2a31b"
    readonly property color error: "#ff5d5d"

    readonly property int radius: 6
    readonly property int gap: 10
    readonly property int fontSmall: 11
    readonly property int fontBase: 13
    readonly property int fontTitle: 15
    readonly property int fontZone: 12      // nom d'une zone de la régie, en capitales
    readonly property string mono: "Menlo"  // durées, compteurs, mesures

    // Les tons que nomme l'état d'antenne (Air) : une seule table, pour que le rouge plein ne serve qu'au direct.
    function tone(key) {
        switch (key) {
        case "live": return live
        case "preview": return preview
        case "hold": return program
        case "stream": return stream
        case "ok": return ok
        case "warn": return warn
        case "error": return error
        }
        return textDim
    }
}
