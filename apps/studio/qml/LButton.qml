import QtQuick
import QtQuick.Controls.Basic

// Bouton de régie. `accent` colore le bouton quand il est actif (`active`)
// ou mis en avant (`primary`). Un bouton désactivé explique pourquoi via
// `disabledReason`, affiché en infobulle.
Button {
    id: control

    property color accent: Theme.selection
    property bool active: false
    property bool primary: false
    property string disabledReason: ""
    property string hint: ""

    implicitHeight: 32
    // Un glyphe seul (▲, ✕, +) tient dans un bouton étroit : des marges de mot le couperaient.
    leftPadding: text.length <= 2 ? 3 : 12
    rightPadding: text.length <= 2 ? 3 : 12
    font.pixelSize: Theme.fontBase
    hoverEnabled: true

    readonly property bool filled: control.active || control.primary

    contentItem: Text {
        id: label
        // Coupé, le libellé entier passe dans l'infobulle du bouton (voir plus bas).
        readonly property bool offersFullText: true
        text: control.text
        font: control.font
        color: !control.enabled ? Theme.textDim : (control.filled ? "white" : Theme.text)
        opacity: control.enabled ? 1.0 : 0.6
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Rectangle {
        radius: Theme.radius
        color: control.filled ? control.accent
                              : (control.down ? Qt.lighter(Theme.panelAlt, 1.5)
                                              : (control.hovered ? Qt.lighter(Theme.panelAlt, 1.25) : Theme.panelAlt))
        border.width: 1
        border.color: control.filled ? Qt.lighter(control.accent, 1.2)
                                     : (control.visualFocus ? Theme.selection : Theme.border)
        opacity: control.enabled ? 1.0 : 0.5
    }

    // L'infobulle vit sur une zone de survol : un bouton désactivé ne reçoit
    // pas le survol, or c'est justement là qu'il faut dire pourquoi.
    HoverHandler {
        id: hover
        enabled: tipText.length > 0
        readonly property string reason: !control.enabled ? control.disabledReason : control.hint
        // Un libellé coupé se lit en entier ici, suivi de ce que fait le bouton (ou de la raison de son blocage).
        readonly property string tipText: label.truncated ? control.text + (reason.length > 0 ? " — " + reason : "") : reason
    }

    ToolTip.visible: hover.hovered && hover.tipText.length > 0
    ToolTip.delay: 400
    ToolTip.text: hover.tipText
}
