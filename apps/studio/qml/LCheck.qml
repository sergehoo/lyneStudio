import QtQuick
import QtQuick.Controls.Basic

// Case à cocher aux couleurs de la régie. Grisée, elle dit pourquoi via
// `disabledReason` (infobulle, barre d'état au survol, message au clic).
CheckBox {
    id: control

    property string disabledReason: ""
    property string hint: ""

    HoverHandler {
        id: hover
        enabled: tipText.length > 0
        readonly property string tipText: !control.enabled ? control.disabledReason : control.hint
    }

    ToolTip.visible: hover.hovered && hover.tipText.length > 0
    ToolTip.delay: 400
    ToolTip.text: hover.tipText

    font.pixelSize: Theme.fontBase
    spacing: 8
    padding: 2

    indicator: Rectangle {
        implicitWidth: 18
        implicitHeight: 18
        x: control.leftPadding
        y: control.topPadding + (control.availableHeight - height) / 2
        radius: 4
        color: control.checked ? Theme.selection : Theme.field
        border.width: 1
        border.color: control.checked ? Theme.selection : Theme.border
        opacity: control.enabled ? 1 : 0.5

        Text {
            anchors.centerIn: parent
            visible: control.checked
            text: "✓"
            color: "white"
            font.pixelSize: 13
            font.weight: Font.Bold
        }
    }

    contentItem: Text {
        leftPadding: control.indicator.width + control.spacing
        text: control.text
        font: control.font
        color: control.enabled ? Theme.text : Theme.textDim
        verticalAlignment: Text.AlignVCenter
        wrapMode: Text.WordWrap
    }
}
