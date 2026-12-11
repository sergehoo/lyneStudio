import QtQuick
import QtQuick.Controls.Basic

// Liste déroulante aux couleurs de la régie.
ComboBox {
    id: control

    // Grisée, la liste dit pourquoi (infobulle, barre d'état au survol, message au clic).
    property string disabledReason: ""

    // Coupé, le choix affiché se lit en entier au survol.
    HoverHandler {
        id: reasonHover
        enabled: (!control.enabled && control.disabledReason.length > 0) || shown.truncated
    }

    ToolTip.visible: reasonHover.hovered
    ToolTip.delay: 400
    ToolTip.text: !control.enabled && control.disabledReason.length > 0
                  ? (shown.truncated ? control.displayText + " — " + control.disabledReason : control.disabledReason)
                  : control.displayText

    implicitHeight: 32
    font.pixelSize: Theme.fontBase

    contentItem: Text {
        id: shown
        readonly property bool offersFullText: true
        leftPadding: 10
        rightPadding: control.indicator.width + 6
        text: control.displayText
        font: control.font
        color: Theme.text
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    indicator: Text {
        x: control.width - width - 10
        anchors.verticalCenter: parent.verticalCenter
        text: "▾"
        color: Theme.textDim
        font.pixelSize: 14
    }

    background: Rectangle {
        radius: Theme.radius
        color: control.hovered ? Qt.lighter(Theme.panelAlt, 1.25) : Theme.panelAlt
        border.width: 1
        border.color: control.visualFocus || control.popup.visible ? Theme.selection : Theme.border
    }

    delegate: ItemDelegate {
        id: option

        required property var model
        required property int index

        width: control.width
        height: 30
        highlighted: control.highlightedIndex === index
        // Le choix porte son libellé : lecteurs d'écran et parcours d'essai le trouvent par son nom.
        text: option.model[control.textRole]

        contentItem: FullText {
            text: option.text
            font: control.font
            color: Theme.text
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }

        background: Rectangle {
            color: option.highlighted ? Qt.rgba(Theme.selection.r, Theme.selection.g, Theme.selection.b, 0.35)
                                      : "transparent"
        }
    }

    popup: Popup {
        y: control.height + 2
        width: control.width
        implicitHeight: contentItem.implicitHeight + 2
        padding: 1

        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.popup.visible ? control.delegateModel : null
            currentIndex: control.highlightedIndex
        }

        background: Rectangle {
            radius: Theme.radius
            color: Theme.panel
            border.width: 1
            border.color: Theme.border
        }
    }
}
