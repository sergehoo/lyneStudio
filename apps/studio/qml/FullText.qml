import QtQuick
import QtQuick.Controls.Basic

// Un texte sur une place comptée : il est coupé proprement (« … ») quand il ne
// tient pas, et dans ce cas seulement, le survol en montre la version entière.
// À utiliser partout où un titre, un nom de média ou une référence peut être
// plus long que sa case — l'autotest d'interface le vérifie.
Text {
    id: root

    // Ce que montre le survol ; par défaut le texte lui-même (utile quand le texte affiché est abrégé).
    property string fullText: text
    readonly property bool offersFullText: true

    elide: Text.ElideRight

    HoverHandler { id: hover }
    ToolTip.visible: hover.hovered && root.truncated && root.fullText.length > 0
    ToolTip.delay: 300
    ToolTip.text: root.fullText
}
