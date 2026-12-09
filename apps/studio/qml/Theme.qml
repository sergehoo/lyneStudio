pragma Singleton

import QtQuick

// Jetons visuels de Lyne Studio. Le code couleur est celui du cahier des
// charges : rouge = direct, ambre = aperçu/suivant, bleu = sélection,
// violet = suggestion de l'IA.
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

    readonly property color ok: "#35c27a"
    readonly property color warn: "#f2a31b"
    readonly property color error: "#ff5d5d"

    readonly property int radius: 6
    readonly property int gap: 10
    readonly property int fontSmall: 11
    readonly property int fontBase: 13
    readonly property int fontTitle: 15
}
