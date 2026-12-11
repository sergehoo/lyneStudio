pragma Singleton

import QtQuick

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
    function rememberColor(color) {
        if (!color)
            return
        recentColors = [color].concat(recentColors.filter(c => c !== color)).slice(0, 8)
    }
}
