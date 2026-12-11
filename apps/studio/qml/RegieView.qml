pragma Singleton

import QtQuick

// Réglages d'affichage de la régie partagés entre ses zones. Ils ne touchent
// jamais une sortie publique.
QtObject {
    // Zones de sécurité dessinées sur les aperçus : action (93 %) et titres (90 %).
    property bool safeZones: false
}
