import QtQuick
import QtQuick.Controls.Basic

// Case à cocher aux couleurs de la régie.
CheckBox {
    id: control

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
