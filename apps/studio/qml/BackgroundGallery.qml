import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Galerie des fonds fournis par Lyne : dessinés par l'application, libres d'usage pour l'organisation. Un clic sur
// une vignette ajoute le fond (1920 x 1080) à la bibliothèque de médias, par l'import habituel ; il se pose ensuite
// comme n'importe quel média (fond de diapositive, déroulé, liste de lecture).
Popup {
    id: gallery
    objectName: "backgroundGallery"

    property string message: ""
    property bool messageIsError: false
    property int revision: 0
    readonly property var templates: (Studio.media.count, revision, Studio.backgroundTemplateList())

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent ? parent.width - 80 : 900, 900)
    height: Math.min(parent ? parent.height - 80 : 640, 640)
    modal: true
    padding: 16
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    onOpened: { revision++; message = "" }
    background: Rectangle { color: Theme.panel; radius: Theme.radius; border.width: 1; border.color: Theme.border }

    Connections {
        target: Studio.importer
        function onFinished(ok, message, mediaId) {
            if (!gallery.opened)
                return
            gallery.message = message
            gallery.messageIsError = !ok
            gallery.revision++
        }
    }

    ColumnLayout {
        objectName: "backgroundGalleryContent"
        anchors.fill: parent
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            Text {
                text: qsTr("Fonds Lyne")
                color: Theme.text
                font.pixelSize: Theme.fontTitle
                font.weight: Font.DemiBold
            }
            FullText {
                Layout.fillWidth: true
                text: qsTr("Dessinés par Lyne, libres d'usage pour votre organisation. Un clic ajoute le fond à la bibliothèque (1920 × 1080).")
                color: Theme.textDim
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.WordWrap
                maximumLineCount: 2
            }
            LButton {
                objectName: "backgroundGalleryClose"
                text: qsTr("Fermer")
                onClicked: gallery.close()
            }
        }

        FullText {
            objectName: "backgroundGalleryMessage"
            Layout.fillWidth: true
            visible: text.length > 0
            text: Studio.importer.busy ? Studio.importer.stateText : gallery.message
            color: gallery.messageIsError && !Studio.importer.busy ? Theme.error : Theme.ok
            font.pixelSize: Theme.fontSmall
            elide: Text.ElideRight
        }

        GridView {
            id: grid
            objectName: "backgroundGrid"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            cellWidth: Math.floor(width / Math.max(2, Math.floor(width / 210)))
            cellHeight: Math.round((cellWidth - 20) * 9 / 16) + 58
            model: gallery.templates
            ScrollBar.vertical: ScrollBar { }

            delegate: Item {
                id: cell
                required property var modelData
                objectName: "backgroundTile-" + modelData.id
                width: grid.cellWidth
                height: grid.cellHeight

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 6
                    radius: Theme.radius
                    color: Theme.panelAlt
                    border.width: hover.hovered ? 2 : 1
                    border.color: hover.hovered ? Theme.selection : Theme.border

                    Image {
                        id: thumb
                        x: 4
                        y: 4
                        width: parent.width - 8
                        height: Math.round(width * 9 / 16)
                        source: "image://lynebg/" + cell.modelData.id
                        sourceSize.width: 384
                        sourceSize.height: 216
                        asynchronous: true
                        fillMode: Image.PreserveAspectCrop
                    }

                    Rectangle {
                        visible: cell.modelData.installed
                        anchors.right: thumb.right
                        anchors.top: thumb.top
                        anchors.margins: 6
                        width: installedText.implicitWidth + 12
                        height: 18
                        radius: 9
                        color: "#e6121418"
                        border.width: 1
                        border.color: Theme.ok

                        Text {
                            id: installedText
                            anchors.centerIn: parent
                            text: qsTr("✓ Dans la bibliothèque")
                            color: Theme.ok
                            font.pixelSize: 9
                            font.weight: Font.Bold
                        }
                    }

                    FullText {
                        x: 8
                        y: thumb.y + thumb.height + 6
                        width: parent.width - 16
                        text: cell.modelData.name
                        color: Theme.text
                        font.pixelSize: Theme.fontBase
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }
                    FullText {
                        x: 8
                        y: thumb.y + thumb.height + 24
                        width: parent.width - 16
                        text: cell.modelData.category + (cell.modelData.light ? qsTr(" · fond clair : texte sombre conseillé") : "")
                        color: Theme.textDim
                        font.pixelSize: Theme.fontSmall
                        elide: Text.ElideRight
                    }
                }

                HoverHandler {
                    id: hover
                    cursorShape: Qt.PointingHandCursor
                }
                TapHandler {
                    onTapped: {
                        const result = Studio.installBackground(cell.modelData.id)
                        gallery.message = result.message
                        gallery.messageIsError = !result.ok
                    }
                }
            }
        }
    }
}
