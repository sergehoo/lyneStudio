import QtQuick
import QtQuick.Controls.Basic
import Lyne.Backend

// La scène : la diapositive choisie, en grand, où chaque objet se saisit à la
// souris. Glisser un objet le déplace ; glisser sa poignée (en bas à droite)
// le redimensionne. La retouche est enregistrée au relâchement, et annulable.
// Suppr (ou ⌫) retire l'objet choisi, ⌘D le duplique — les flèches restent à
// « Suivant » et « Précédent ».
// Le direct n'est pas touché : une retouche de la diapositive au programme reste
// hors antenne jusqu'à « Appliquer au direct ».
Item {
    id: root

    Keys.onPressed: (event) => {
        const chosen = RegieView.selectedObjectId
        if (chosen.length === 0 || root.item < 0 || root.slide < 0)
            return
        if (event.key === Qt.Key_Delete || event.key === Qt.Key_Backspace) {
            if (Studio.removeObject(root.item, root.slide, chosen))
                RegieView.selectedObjectId = ""
            event.accepted = true
        } else if (event.key === Qt.Key_D && (event.modifiers & Qt.ControlModifier)) {
            const copy = Studio.duplicateObject(root.item, root.slide, chosen)
            if (copy.length > 0)
                RegieView.selectedObjectId = copy
            event.accepted = true
        }
    }

    property int item: -1
    property int slide: -1

    // Les objets tels que l'inspecteur les connaît, et la diapositive telle qu'elle est dessinée.
    readonly property var info: (Live.revision, item >= 0 && slide >= 0 ? Studio.slideInfo(item, slide) : ({}))
    readonly property var resolved: (Live.revision, item >= 0 && slide >= 0 && slide < Live.slides.count ? Live.slides.get(slide).slide : ({}))
    readonly property var objects: info.objects || []

    function clamp(value, low, high) {
        return Math.max(low, Math.min(high, value))
    }

    Rectangle {
        id: canvas
        objectName: "sceneCanvas"
        anchors.centerIn: parent
        width: Math.min(parent.width, parent.height * 16 / 9)
        height: width * 9 / 16
        color: "black"
        border.width: 1
        border.color: Theme.border

        SlideView {
            anchors.fill: parent
            slide: root.resolved
            operatorView: true
            guides: true
        }

        // Un clic dans le vide ne choisit rien.
        TapHandler {
            onTapped: {
                RegieView.selectedObjectId = ""
                root.forceActiveFocus()
            }
        }

        Repeater {
            model: root.objects

            Rectangle {
                id: frame

                required property var modelData
                required property int index

                readonly property bool chosen: RegieView.selectedObjectId === modelData.id
                // Géométrie pendant la retouche, en fractions de la scène.
                property real gx: modelData.x
                property real gy: modelData.y
                property real gw: modelData.w
                property real gh: modelData.h

                objectName: "sceneObject-" + index
                x: gx * canvas.width
                y: gy * canvas.height
                width: gw * canvas.width
                height: gh * canvas.height
                color: mover.pressed || sizer.pressed ? Qt.rgba(Theme.selection.r, Theme.selection.g, Theme.selection.b, 0.16) : "transparent"
                border.width: chosen ? 2 : 1
                border.color: chosen ? Theme.selection : (mover.containsMouse ? "#aaffffff" : "#40ffffff")

                function commit() {
                    const moved = Math.abs(gx - modelData.x) + Math.abs(gy - modelData.y) + Math.abs(gw - modelData.w) + Math.abs(gh - modelData.h)
                    if (moved > 0.0005)
                        Studio.updateObject(root.item, root.slide, modelData.id, { x: gx, y: gy, w: gw, h: gh })
                }

                MouseArea {
                    id: mover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                    property real startX: 0
                    property real startY: 0
                    property real originX: 0
                    property real originY: 0

                    onPressed: (mouse) => {
                        RegieView.selectedObjectId = frame.modelData.id
                        root.forceActiveFocus()   // Suppr et ⌘D s'adressent maintenant à la scène
                        const point = mapToItem(canvas, mouse.x, mouse.y)
                        startX = point.x
                        startY = point.y
                        originX = frame.gx
                        originY = frame.gy
                    }
                    onPositionChanged: (mouse) => {
                        if (!pressed)
                            return
                        const point = mapToItem(canvas, mouse.x, mouse.y)
                        frame.gx = root.clamp(originX + (point.x - startX) / canvas.width, 0, 1 - frame.gw)
                        frame.gy = root.clamp(originY + (point.y - startY) / canvas.height, 0, 1 - frame.gh)
                    }
                    onReleased: frame.commit()
                    onCanceled: { frame.gx = frame.modelData.x; frame.gy = frame.modelData.y }
                }

                // Poignée de redimensionnement.
                Rectangle {
                    objectName: "sceneHandle-" + frame.index
                    visible: frame.chosen
                    width: 14
                    height: 14
                    radius: 3
                    x: parent.width - width / 2
                    y: parent.height - height / 2
                    color: Theme.selection
                    border.width: 1
                    border.color: "white"

                    MouseArea {
                        id: sizer
                        anchors.fill: parent
                        anchors.margins: -5
                        cursorShape: Qt.SizeFDiagCursor
                        property real startX: 0
                        property real startY: 0
                        property real originW: 0
                        property real originH: 0

                        onPressed: (mouse) => {
                            const point = mapToItem(canvas, mouse.x, mouse.y)
                            startX = point.x
                            startY = point.y
                            originW = frame.gw
                            originH = frame.gh
                        }
                        onPositionChanged: (mouse) => {
                            if (!pressed)
                                return
                            const point = mapToItem(canvas, mouse.x, mouse.y)
                            frame.gw = root.clamp(originW + (point.x - startX) / canvas.width, 0.02, 1 - frame.gx)
                            frame.gh = root.clamp(originH + (point.y - startY) / canvas.height, 0.02, 1 - frame.gy)
                        }
                        onReleased: frame.commit()
                    }
                }

                // Ce qu'est l'objet, quand il est choisi.
                Rectangle {
                    visible: frame.chosen
                    x: 0
                    // Au ras du haut de la scène, l'étiquette passe à l'intérieur du cadre pour ne rien recouvrir.
                    y: frame.y < 20 ? 2 : -18
                    width: tag.implicitWidth + 10
                    height: 16
                    radius: 3
                    color: Theme.selection

                    Text {
                        id: tag
                        anchors.centerIn: parent
                        text: frame.modelData.type === "text" ? qsTr("Texte") : (frame.modelData.type === "shape" ? qsTr("Forme")
                              : (frame.modelData.type === "image" ? qsTr("Image")
                              : (frame.modelData.type === "video" ? qsTr("Vidéo") : qsTr("Compte à rebours"))))
                        color: "white"
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                    }
                }
            }
        }
    }

    Text {
        anchors.centerIn: parent
        width: parent.width - 40
        visible: root.item < 0 || root.slide < 0
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        color: Theme.textDim
        font.pixelSize: Theme.fontBase
        text: qsTr("Sélectionnez une diapositive pour la retoucher dans la scène.")
    }
}
