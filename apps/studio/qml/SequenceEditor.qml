import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Éditeur d'une séquence de montage, dans la zone Édition. En haut : l'aperçu (un lecteur à part, qui ne
// diffuse rien) et le réglage du clip choisi. Au milieu : les outils. En bas : la timeline — règle, curseur,
// repères, et les pistes de bas en haut de la pile (la piste du haut de la liste passe par-dessus les autres).
// Chaque geste est une étape à annuler (⌘Z). Rien ne part à l'antenne d'ici : « Envoyer en direct » envoie la
// séquence au programme, qui la joue depuis le début.
Item {
    id: root
    objectName: "sequenceEditor"

    property int item: -1
    readonly property var seq: (Live.revision, item >= 0 ? Studio.sequenceOf(item) : ({}))
    readonly property var tracks: seq.tracks || []
    readonly property var media: seq.media || ({})
    readonly property real duration: seq.duration || 0
    // La piste du haut de la pile s'affiche en haut : l'ordre de la liste est l'inverse de celui des calques.
    readonly property var lanes: tracks.slice().reverse()

    property string selectedTrack: ""
    property bool snapping: true
    property real pps: 80            // pixels par seconde sur la règle
    property string status: ""
    property bool statusFailed: false

    readonly property int headerWidth: 150
    readonly property int laneHeight: 28
    readonly property int rulerHeight: 22
    readonly property real playhead: PreviewSequence.loaded ? PreviewSequence.position : 0

    // --- Aperçu : la séquence de cet élément, dans le lecteur de l'aperçu --------------------------------------
    readonly property var resolved: (Live.revision, item >= 0 ? Live.resolvedSlide(item, 0) : ({}))
    onResolvedChanged: {
        if (!resolved || resolved.layout !== "sequence")
            return
        PreviewSequence.load(resolved, PreviewSequence.slideId === resolved.id)
    }
    Component.onCompleted: if (resolved && resolved.layout === "sequence") PreviewSequence.load(resolved, false)
    Component.onDestruction: PreviewSequence.unload()

    function edit(operation, args) {
        const result = Studio.editSequence(root.item, operation, args || {})
        root.status = result.message || ""
        root.statusFailed = result.ok !== true
        statusTimer.restart()
        return result
    }
    Timer { id: statusTimer; interval: 6000; onTriggered: root.status = "" }

    function timeText(ms) {
        const total = Math.max(0, Math.round(ms / 100)) / 10
        const minutes = Math.floor(total / 60)
        const seconds = total - minutes * 60
        return minutes + ":" + (seconds < 10 ? "0" : "") + seconds.toFixed(1)
    }
    function xOf(ms) { return ms * root.pps / 1000 }
    function msOf(x) { return Math.max(0, Math.round(x * 1000 / root.pps)) }
    function deltaMs(dx) { return Math.round(dx * 1000 / root.pps) }
    function snapped(t, ignore) {
        return root.snapping ? Studio.snapSequenceTime(root.item, t, root.msOf(8), root.playhead, ignore || "") : t
    }

    function findClip(id) {
        for (const track of root.tracks) {
            for (const clip of track.clips) {
                if (clip.id === id)
                    return { clip: clip, track: track }
            }
        }
        return null
    }
    readonly property var current: (root.seq, findClip(RegieView.selectedClipId))
    readonly property var clip: current ? current.clip : null
    readonly property bool clipLocked: current ? current.track.locked === true : false

    function trackOfKind(kinds) {
        const chosen = root.tracks.find(t => t.id === root.selectedTrack)
        if (chosen && kinds.indexOf(chosen.kind) >= 0)
            return chosen.id
        const first = root.tracks.find(t => kinds.indexOf(t.kind) >= 0 && !t.locked)
        return first ? first.id : ""
    }

    // Bouton compact de la barre d'outils.
    component Tool: LButton {
        implicitHeight: 24
        leftPadding: 8
        rightPadding: 8
        font.pixelSize: Theme.fontSmall
    }

    // Petit bouton d'une piste : visible, muette, solo, verrouillée, ordre.
    component TrackToggle: LButton {
        implicitWidth: 20
        implicitHeight: 22
        leftPadding: 0
        rightPadding: 0
        font.pixelSize: 10
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 6

        // --- Aperçu et réglage du clip ------------------------------------------------------------------------
        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.max(92, tools.implicitHeight)
            spacing: 8

            ColumnLayout {
                Layout.preferredWidth: 160
                Layout.alignment: Qt.AlignTop
                spacing: 2

                Rectangle {
                    Layout.preferredWidth: 160
                    Layout.preferredHeight: 90
                    color: "black"
                    border.width: 1
                    border.color: Theme.preview

                    SlideView {
                        objectName: "sequencePreview"
                        anchors.fill: parent
                        anchors.margins: 1
                        slide: root.resolved || ({})
                        sequencePlayer: PreviewSequence
                        operatorView: true
                        animated: true
                    }

                    Text {
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.margins: 4
                        text: qsTr("APERÇU")
                        color: Theme.preview
                        font.pixelSize: 9
                        font.weight: Font.Bold
                    }
                }
            }


            // --- Outils ---------------------------------------------------------------------------------------------
            Flow {
                id: tools
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                spacing: 5

                Tool {
                    objectName: "sequencePlayButton"
                    text: PreviewSequence.playing ? qsTr("⏸") : qsTr("▶")
                    implicitWidth: 30
                    implicitHeight: 24
                    hint: qsTr("Lire l'aperçu de la séquence depuis le curseur, sans rien diffuser")
                    active: PreviewSequence.playing
                    accent: Theme.preview
                    enabled: root.duration > 0
                    disabledReason: qsTr("La séquence est vide : ajoutez d'abord un média ou un texte")
                    onClicked: PreviewSequence.togglePlay()
                }
                Tool {
                    objectName: "sequenceStopButton"
                    text: qsTr("■")
                    implicitWidth: 30
                    implicitHeight: 24
                    hint: qsTr("Arrêter l'aperçu et revenir au début")
                    enabled: root.duration > 0
                    disabledReason: qsTr("La séquence est vide")
                    onClicked: PreviewSequence.stop()
                }
                Text {
                    objectName: "sequenceTime"
                    height: 24
                    verticalAlignment: Text.AlignVCenter
                    text: root.timeText(root.playhead) + " / " + root.timeText(root.duration)
                    color: Theme.text
                    font.family: Theme.mono
                    font.pixelSize: Theme.fontSmall
                }
                Tool {
                    id: addTrackButton
                    objectName: "sequenceAddTrackButton"
                    text: qsTr("+ Piste")
                    implicitHeight: 24
                    hint: qsTr("Ajouter une piste : vidéo, images, textes, titres ou son")
                    onClicked: trackMenu.opened ? trackMenu.close() : trackMenu.open()
                    Popup {
                        id: trackMenu
                        // Cliquer sur le bouton qui l'ouvre le referme, sans le rouvrir aussitôt.
                        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                        y: parent.height + 2
                        padding: 6
                        background: Rectangle { color: Theme.panelAlt; radius: Theme.radius; border.width: 1; border.color: Theme.border }
                        Column {
                            spacing: 3
                            Repeater {
                                model: root.seq.trackKinds || []
                                Tool {
                                    required property var modelData
                                    objectName: "sequenceAddTrack-" + modelData.kind
                                    width: 150
                                    implicitHeight: 24
                                    text: modelData.label
                                    onClicked: { trackMenu.close(); root.edit("addTrack", { kind: modelData.kind }) }
                                }
                            }
                            Tool {
                                width: 150
                                implicitHeight: 24
                                text: qsTr("Caméra")
                                enabled: false
                                disabledReason: qsTr("Non pris en charge : aucune caméra n'est pilotée par Lyne Studio. Une vidéo enregistrée se pose sur une piste Vidéo.")
                            }
                        }
                    }
                }
                Tool {
                    objectName: "sequenceAddMediaButton"
                    text: qsTr("+ Média")
                    implicitHeight: 24
                    hint: qsTr("Poser une image, une vidéo ou un son de la bibliothèque à l'instant du curseur")
                    enabled: Studio.media.count > 0
                    disabledReason: qsTr("La bibliothèque n'a aucun média : importez-en depuis l'onglet Médias")
                    onClicked: mediaMenu.opened ? mediaMenu.close() : mediaMenu.open()
                    Popup {
                        id: mediaMenu
                        // Cliquer sur le bouton qui l'ouvre le referme, sans le rouvrir aussitôt.
                        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                        y: parent.height + 2
                        width: 300
                        height: Math.min(300, mediaList.contentHeight + 12)
                        padding: 6
                        background: Rectangle { color: Theme.panelAlt; radius: Theme.radius; border.width: 1; border.color: Theme.border }
                        ListView {
                            id: mediaList
                            objectName: "sequenceMediaList"
                            anchors.fill: parent
                            clip: true
                            spacing: 3
                            model: Studio.media
                            delegate: LButton {
                                required property string mediaId
                                required property string name
                                required property string kind
                                required property bool missing
                                required property int index
                                objectName: "sequenceMedia-" + index
                                width: mediaList.width
                                implicitHeight: 24
                                text: name + (kind === "video" ? qsTr(" · vidéo") : (kind === "audio" ? qsTr(" · son") : qsTr(" · image")))
                                enabled: !missing
                                disabledReason: qsTr("Fichier introuvable : reliez-le dans l'onglet Médias")
                                onClicked: {
                                    mediaMenu.close()
                                    const wanted = kind === "audio" ? ["audio"] : (kind === "video" ? ["video"] : ["image", "video"])
                                    const track = root.trackOfKind(wanted)
                                    const result = root.edit("addMedia", { trackId: track, mediaId: mediaId, start: Math.round(root.playhead) })
                                    if (result.ok) RegieView.selectedClipId = result.id
                                }
                            }
                        }
                    }
                }
                Tool {
                    objectName: "sequenceAddTextButton"
                    text: qsTr("+ Texte")
                    implicitHeight: 24
                    hint: qsTr("Poser un texte (ou un titre, si une piste Titres est choisie) à l'instant du curseur")
                    onClicked: {
                        const result = root.edit("addText", { trackId: root.trackOfKind(["text", "title"]), start: Math.round(root.playhead) })
                        if (result.ok) RegieView.selectedClipId = result.id
                    }
                }
                Tool {
                    objectName: "sequenceTextsFromButton"
                    text: qsTr("Textes…")
                    implicitHeight: 24
                    hint: qsTr("Reprendre les diapositives d'un chant, d'un passage ou d'une annonce du déroulé, à la suite (sous-titres)")
                    onClicked: sourceMenu.opened ? sourceMenu.close() : sourceMenu.open()
                    Popup {
                        id: sourceMenu
                        // Cliquer sur le bouton qui l'ouvre le referme, sans le rouvrir aussitôt.
                        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                        y: parent.height + 2
                        width: 300
                        height: Math.min(300, sourceList.contentHeight + 12)
                        padding: 6
                        background: Rectangle { color: Theme.panelAlt; radius: Theme.radius; border.width: 1; border.color: Theme.border }
                        ListView {
                            id: sourceList
                            anchors.fill: parent
                            clip: true
                            spacing: 3
                            model: Live.rundown
                            delegate: LButton {
                                required property string title
                                required property string kind
                                required property int index
                                objectName: "sequenceTextsFrom-" + index
                                width: sourceList.width
                                implicitHeight: 24
                                visible: kind === "song" || kind === "bible" || kind === "announcement" || kind === "free" || kind === "presentation"
                                height: visible ? implicitHeight : 0
                                text: title
                                onClicked: {
                                    sourceMenu.close()
                                    const result = root.edit("addTextsFromItem", { trackId: root.trackOfKind(["text"]), sourceItem: index, start: Math.round(root.playhead) })
                                    if (result.ok) RegieView.selectedClipId = result.id
                                }
                            }
                        }
                    }
                }
                Tool {
                    objectName: "sequenceSplitButton"
                    text: qsTr("✂")
                    implicitWidth: 30
                    implicitHeight: 24
                    hint: qsTr("Couper le clip choisi à l'instant du curseur")
                    enabled: root.clip !== null && root.playhead > root.clip.start && root.playhead < root.clip.start + root.clip.duration
                    disabledReason: root.clip ? qsTr("Placez le curseur à l'intérieur du clip choisi") : qsTr("Choisissez d'abord un clip")
                    onClicked: root.edit("splitClip", { clipId: root.clip.id, at: Math.round(root.playhead) })
                }
                Tool {
                    objectName: "sequenceDuplicateButton"
                    text: qsTr("Dupliquer")
                    implicitHeight: 24
                    hint: qsTr("Copier le clip choisi juste après lui")
                    enabled: root.clip !== null
                    disabledReason: qsTr("Choisissez d'abord un clip")
                    onClicked: { const r = root.edit("duplicateClip", { clipId: root.clip.id }); if (r.ok) RegieView.selectedClipId = r.id }
                }
                Tool {
                    objectName: "sequenceRemoveButton"
                    text: qsTr("Retirer")
                    implicitHeight: 24
                    hint: qsTr("Retirer le clip choisi (⌘Z le rétablit)")
                    enabled: root.clip !== null
                    disabledReason: qsTr("Choisissez d'abord un clip")
                    onClicked: { if (root.edit("removeClip", { clipId: root.clip.id }).ok) RegieView.selectedClipId = "" }
                }
                Tool {
                    objectName: "sequenceMarkerButton"
                    text: qsTr("+ Repère")
                    implicitHeight: 24
                    hint: qsTr("Poser un repère à l'instant du curseur ; les clips s'y aimantent")
                    onClicked: root.edit("addMarker", { t: Math.round(root.playhead) })
                }
                Tool {
                    objectName: "sequenceZoomOut"
                    text: "−"
                    implicitWidth: 26
                    implicitHeight: 24
                    hint: qsTr("Dézoomer la règle de temps")
                    enabled: root.pps > 10
                    disabledReason: qsTr("Règle déjà au plus large")
                    onClicked: root.pps = Math.max(10, root.pps / 1.5)
                }
                Tool {
                    objectName: "sequenceZoomIn"
                    text: "+"
                    implicitWidth: 26
                    implicitHeight: 24
                    hint: qsTr("Zoomer sur la règle de temps")
                    enabled: root.pps < 600
                    disabledReason: qsTr("Règle déjà au plus serré")
                    onClicked: root.pps = Math.min(600, root.pps * 1.5)
                }
                Tool {
                    objectName: "sequenceOptionsButton"
                    text: qsTr("Réglages")
                    hint: qsTr("Aimantation, règle de fin, boucle de la séquence, son de l'aperçu")
                    onClicked: optionsMenu.opened ? optionsMenu.close() : optionsMenu.open()

                    Popup {
                        id: optionsMenu

                        // Cliquer sur le bouton qui l'ouvre le referme, sans le rouvrir aussitôt.

                        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                        y: parent.height + 2
                        padding: 8
                        background: Rectangle { color: Theme.panelAlt; radius: Theme.radius; border.width: 1; border.color: Theme.border }
                        Column {
                            spacing: 6
                        LCheck {
                            objectName: "sequenceSnapBox"
                            height: 24
                            text: qsTr("Aimanter")
                            hint: qsTr("Les clips s'accrochent aux bords des autres, aux repères et au curseur")
                            checked: root.snapping
                            onToggled: root.snapping = checked
                        }
                        LComboBox {
                            objectName: "sequenceEndBox"
                            width: 210
                            height: 24
                            textRole: "label"
                            valueRole: "action"
                            model: [ { action: "hold", label: qsTr("Fin : garder l'image") }, { action: "black", label: qsTr("Fin : noir") },
                                     { action: "next", label: qsTr("Fin : élément suivant") } ]
                            readonly property string wanted: root.seq.endAction || "hold"
                            onWantedChanged: currentIndex = Math.max(0, indexOfValue(wanted))
                            Component.onCompleted: currentIndex = Math.max(0, indexOfValue(wanted))
                            onActivated: root.edit("setSequence", { field: "endAction", value: currentValue })
                        }
                        LCheck {
                            objectName: "sequenceLoopBox"
                            height: 24
                            text: qsTr("Boucle")
                            hint: qsTr("La séquence entière recommence à sa fin")
                            checked: root.seq.loop === true
                            onToggled: root.edit("setSequence", { field: "loop", value: checked })
                        }
                        LCheck {
                            objectName: "sequenceAudibleBox"
                            height: 24
                            text: qsTr("Son de l'aperçu")
                            hint: qsTr("Entendre l'aperçu sur la sortie son de la régie ; le programme n'est jamais touché")
                            checked: PreviewSequence.audible
                            onToggled: PreviewSequence.audible = checked
                        }
                        }
                    }
                }
            }
        }

        // --- Timeline -------------------------------------------------------------------------------------------
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 120
            color: Theme.field
            radius: Theme.radius
            border.width: 1
            border.color: Theme.border
            clip: true

            Flickable {
                id: timeline
                objectName: "sequenceTimeline"
                anchors.fill: parent
                anchors.margins: 1
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                contentWidth: root.headerWidth + Math.max(width - root.headerWidth, root.xOf(root.duration + 10000))
                contentHeight: root.rulerHeight + root.lanes.length * root.laneHeight
                ScrollBar.horizontal: ScrollBar { }
                ScrollBar.vertical: ScrollBar { }

                // Pistes : en-tête fixe à gauche, clips à droite.
                Repeater {
                    model: root.lanes

                    Item {
                        id: lane
                        required property var modelData
                        required property int index
                        readonly property var track: modelData
                        readonly property bool chosen: root.selectedTrack === track.id

                        y: root.rulerHeight + index * root.laneHeight
                        width: timeline.contentWidth
                        height: root.laneHeight

                        Rectangle {
                            x: root.headerWidth
                            width: parent.width - root.headerWidth
                            height: parent.height - 1
                            color: lane.chosen ? Qt.rgba(Theme.selection.r, Theme.selection.g, Theme.selection.b, 0.08)
                                               : (lane.index % 2 ? "#15181d" : "#12151a")
                            opacity: lane.track.visible === false ? 0.5 : 1

                            // Clic dans le vide : curseur ici, piste choisie, plus de clip choisi.
                            MouseArea {
                                anchors.fill: parent
                                onClicked: (mouse) => {
                                    root.selectedTrack = lane.track.id
                                    RegieView.selectedClipId = ""
                                    PreviewSequence.seek(root.msOf(mouse.x))
                                }
                            }
                        }

                        Repeater {
                            model: lane.track.clips

                            Rectangle {
                                id: clipBox
                                required property var modelData
                                readonly property var clipData: modelData
                                readonly property bool chosen: RegieView.selectedClipId === clipData.id
                                readonly property var info: root.media[clipData.mediaId] || ({})
                                property real dragDx: 0
                                property real dragDy: 0
                                property real trimStart: 0
                                property real trimEnd: 0
                                objectName: "sequenceClip"
                                property string clipId: clipData.id
                                property string clipKind: clipData.kind

                                x: root.headerWidth + root.xOf(clipData.start) + dragDx + trimStart
                                y: 3 + dragDy
                                z: dragDy !== 0 || dragDx !== 0 ? 10 : 1
                                width: Math.max(4, root.xOf(clipData.duration) - trimStart + trimEnd)
                                height: root.laneHeight - 7
                                radius: 4
                                color: clipData.kind === "video" ? "#2f6db5" : clipData.kind === "image" ? "#2a8a6a"
                                     : clipData.kind === "audio" ? "#7a4fc2" : clipData.kind === "title" ? "#b5651d" : "#8a7a2a"
                                border.width: chosen ? 2 : 1
                                border.color: chosen ? "#ffffff" : Qt.darker(color, 1.4)
                                opacity: lane.track.locked ? 0.6 : 1
                                clip: true

                                // Image fixe d'une vidéo ou d'une image au début du clip.
                                Image {
                                    visible: (clipBox.clipData.kind === "video" || clipBox.clipData.kind === "image") && clipBox.info.missing !== true
                                    x: 2
                                    y: 2
                                    height: parent.height - 4
                                    width: visible ? height * 16 / 9 : 0
                                    fillMode: Image.PreserveAspectCrop
                                    asynchronous: true
                                    source: !visible ? "" : (clipBox.clipData.kind === "video" ? "image://poster/" + encodeURIComponent(clipBox.info.source || "")
                                                                                               : (clipBox.info.source || ""))
                                    sourceSize.height: 48
                                }
                                // Son : sa forme d'onde, alignée sur le point d'entrée (« lorsque disponible » : un fichier
                                // que le décodeur ne lit pas n'en a pas, le clip reste nu).
                                Image {
                                    readonly property bool wanted: (clipBox.clipData.kind === "audio" || lane.track.kind === "audio")
                                                                   && clipBox.info.missing !== true && (clipBox.info.durationMs || 0) > 0
                                    visible: wanted && status === Image.Ready
                                    x: -root.xOf(clipBox.clipData.in || 0)
                                    y: 3
                                    width: wanted ? root.xOf(clipBox.info.durationMs) : 0
                                    height: parent.height - 6
                                    fillMode: Image.Stretch
                                    asynchronous: true
                                    cache: true
                                    opacity: 0.55
                                    source: wanted ? "image://waveform/" + encodeURIComponent(clipBox.info.source || "") : ""
                                    sourceSize.width: 600
                                    sourceSize.height: 40
                                }
                                // Fondus : un biseau au début et à la fin.
                                Rectangle {
                                    visible: clipBox.clipData.fadeIn > 0
                                    width: root.xOf(clipBox.clipData.fadeIn)
                                    height: 3
                                    color: "#ffffff"
                                    opacity: 0.7
                                }
                                Rectangle {
                                    visible: clipBox.clipData.fadeOut > 0
                                    anchors.right: parent.right
                                    width: root.xOf(clipBox.clipData.fadeOut)
                                    height: 3
                                    color: "#ffffff"
                                    opacity: 0.7
                                }
                                Text {
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.leftMargin: (clipBox.clipData.kind === "video" || clipBox.clipData.kind === "image") ? parent.height * 16 / 9 + 6 : 6
                                    anchors.rightMargin: 4
                                    text: (clipBox.clipData.kind === "text" || clipBox.clipData.kind === "title")
                                          ? (clipBox.clipData.text || "").split("\n")[0]
                                          : (clipBox.info.missing === true ? qsTr("⚠ %1 (introuvable)").arg(clipBox.info.name || "") : (clipBox.info.name || ""))
                                          + (clipBox.clipData.loop ? " ↻" : "")
                                    color: "white"
                                    font.pixelSize: 10
                                    elide: Text.ElideRight
                                }
                                // Images clés du clip choisi.
                                Repeater {
                                    model: clipBox.chosen ? Object.keys(clipBox.clipData.keyframes || {}).reduce((all, p) => all.concat(clipBox.clipData.keyframes[p].map(k => k[0])), []) : []
                                    Text {
                                        required property var modelData
                                        x: root.xOf(modelData) - clipBox.trimStart - 4
                                        anchors.bottom: parent.bottom
                                        text: "◆"
                                        color: "#ffd84d"
                                        font.pixelSize: 9
                                    }
                                }

                                // Déplacer : glisser le corps du clip, vers une autre piste au besoin.
                                MouseArea {
                                    anchors.fill: parent
                                    anchors.leftMargin: 7
                                    anchors.rightMargin: 7
                                    enabled: !lane.track.locked
                                    cursorShape: Qt.OpenHandCursor
                                    preventStealing: true
                                    property point origin
                                    onPressed: (mouse) => { origin = mapToItem(timeline.contentItem, mouse.x, mouse.y); RegieView.selectedClipId = clipBox.clipData.id; root.selectedTrack = lane.track.id }
                                    onPositionChanged: (mouse) => {
                                        const p = mapToItem(timeline.contentItem, mouse.x, mouse.y)
                                        const wanted = Math.max(0, clipBox.clipData.start + root.deltaMs(p.x - origin.x))
                                        // Aimanté par le début ou par la fin, au plus proche.
                                        const byStart = root.snapped(wanted, clipBox.clipData.id)
                                        const byEnd = root.snapped(wanted + clipBox.clipData.duration, clipBox.clipData.id) - clipBox.clipData.duration
                                        const start = Math.abs(byStart - wanted) <= Math.abs(byEnd - wanted) ? byStart : byEnd
                                        clipBox.dragDx = root.xOf(Math.max(0, start) - clipBox.clipData.start)
                                        clipBox.dragDy = Math.round((p.y - origin.y) / root.laneHeight) * root.laneHeight
                                    }
                                    onReleased: {
                                        const target = Math.max(0, Math.min(root.lanes.length - 1, lane.index + Math.round(clipBox.dragDy / root.laneHeight)))
                                        const moved = clipBox.dragDx !== 0 || clipBox.dragDy !== 0
                                        const newStart = clipBox.clipData.start + root.deltaMs(clipBox.dragDx)
                                        clipBox.dragDx = 0
                                        clipBox.dragDy = 0
                                        if (moved)
                                            root.edit("moveClip", { clipId: clipBox.clipData.id, start: Math.max(0, newStart), trackId: root.lanes[target].id })
                                    }
                                }
                                // Raccourcir ou prolonger : les bords.
                                MouseArea {
                                    objectName: "trimStart"
                                    width: 7
                                    height: parent.height
                                    enabled: !lane.track.locked
                                    cursorShape: Qt.SizeHorCursor
                                    preventStealing: true
                                    property real originX
                                    onPressed: (mouse) => { originX = mapToItem(timeline.contentItem, mouse.x, 0).x; RegieView.selectedClipId = clipBox.clipData.id }
                                    onPositionChanged: (mouse) => {
                                        const x = mapToItem(timeline.contentItem, mouse.x, 0).x
                                        const t = root.snapped(Math.max(0, clipBox.clipData.start + root.deltaMs(x - originX)), clipBox.clipData.id)
                                        clipBox.trimStart = root.xOf(Math.min(t, clipBox.clipData.start + clipBox.clipData.duration - 100) - clipBox.clipData.start)
                                    }
                                    onReleased: {
                                        const time = clipBox.clipData.start + root.deltaMs(clipBox.trimStart)
                                        const moved = clipBox.trimStart !== 0
                                        clipBox.trimStart = 0
                                        if (moved)
                                            root.edit("trimClip", { clipId: clipBox.clipData.id, edge: "start", time: Math.max(0, time) })
                                    }
                                }
                                MouseArea {
                                    objectName: "trimEnd"
                                    anchors.right: parent.right
                                    width: 7
                                    height: parent.height
                                    enabled: !lane.track.locked
                                    cursorShape: Qt.SizeHorCursor
                                    preventStealing: true
                                    property real originX
                                    onPressed: (mouse) => { originX = mapToItem(timeline.contentItem, mouse.x, 0).x; RegieView.selectedClipId = clipBox.clipData.id }
                                    onPositionChanged: (mouse) => {
                                        const x = mapToItem(timeline.contentItem, mouse.x, 0).x
                                        const end = clipBox.clipData.start + clipBox.clipData.duration
                                        const t = root.snapped(end + root.deltaMs(x - originX), clipBox.clipData.id)
                                        clipBox.trimEnd = root.xOf(Math.max(clipBox.clipData.start + 100, t) - end)
                                    }
                                    onReleased: {
                                        const time = clipBox.clipData.start + clipBox.clipData.duration + root.deltaMs(clipBox.trimEnd)
                                        const moved = clipBox.trimEnd !== 0
                                        clipBox.trimEnd = 0
                                        if (moved)
                                            root.edit("trimClip", { clipId: clipBox.clipData.id, edge: "end", time: time })
                                    }
                                }
                            }
                        }

                        // En-tête de piste, collé à gauche pendant le défilement.
                        Rectangle {
                            objectName: "sequenceTrack-" + lane.index
                            x: timeline.contentX
                            z: 20
                            width: root.headerWidth
                            height: parent.height - 1
                            color: lane.chosen ? Qt.rgba(Theme.selection.r, Theme.selection.g, Theme.selection.b, 0.25) : Theme.panelAlt

                            MouseArea {
                                anchors.fill: parent
                                onClicked: root.selectedTrack = lane.track.id
                            }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 6
                                anchors.rightMargin: 3
                                spacing: 2

                                FullText {
                                    Layout.fillWidth: true
                                    text: lane.track.name
                                    color: Theme.text
                                    font.pixelSize: Theme.fontSmall
                                    elide: Text.ElideRight
                                }
                                TrackToggle {
                                    objectName: "trackVisible-" + lane.index
                                    visible: lane.track.kind !== "audio"
                                    text: "V"
                                    active: lane.track.visible !== false
                                    hint: lane.track.visible !== false ? qsTr("Visible : cliquer pour masquer la piste") : qsTr("Masquée : cliquer pour la montrer")
                                    onClicked: root.edit("setTrack", { trackId: lane.track.id, flag: "visible", on: lane.track.visible === false })
                                }
                                TrackToggle {
                                    objectName: "trackMute-" + lane.index
                                    visible: lane.track.kind === "video" || lane.track.kind === "audio"
                                    text: "M"
                                    active: lane.track.muted === true
                                    accent: Theme.warn
                                    hint: lane.track.muted ? qsTr("Muette : cliquer pour rendre le son") : qsTr("Couper le son de la piste")
                                    onClicked: root.edit("setTrack", { trackId: lane.track.id, flag: "muted", on: !lane.track.muted })
                                }
                                TrackToggle {
                                    objectName: "trackSolo-" + lane.index
                                    text: "S"
                                    active: lane.track.solo === true
                                    accent: Theme.preview
                                    hint: lane.track.solo ? qsTr("Solo : seules les pistes en solo se voient et s'entendent") : qsTr("Solo : n'écouter et ne voir que cette piste (et les autres en solo)")
                                    onClicked: root.edit("setTrack", { trackId: lane.track.id, flag: "solo", on: !lane.track.solo })
                                }
                                TrackToggle {
                                    objectName: "trackLock-" + lane.index
                                    text: lane.track.locked ? "🔒" : "🔓"
                                    active: lane.track.locked === true
                                    hint: lane.track.locked ? qsTr("Verrouillée : cliquer pour pouvoir la modifier") : qsTr("Verrouiller : plus aucun clip de cette piste ne bouge")
                                    onClicked: root.edit("setTrack", { trackId: lane.track.id, flag: "locked", on: !lane.track.locked })
                                }
                                TrackToggle {
                                    objectName: "trackMenu-" + lane.index
                                    text: "⋯"
                                    hint: qsTr("Ordre de la piste dans la pile, ou la supprimer")
                                    onClicked: trackActions.opened ? trackActions.close() : trackActions.open()

                                    Popup {
                                        id: trackActions

                                        // Cliquer sur le bouton qui l'ouvre le referme, sans le rouvrir aussitôt.

                                        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                                        y: parent.height + 2
                                        padding: 6
                                        background: Rectangle { color: Theme.panelAlt; radius: Theme.radius; border.width: 1; border.color: Theme.border }
                                        Column {
                                            spacing: 3
                                            LButton {
                                                objectName: "trackUp-" + lane.index
                                                width: 210
                                                implicitHeight: 26
                                                text: qsTr("▲ Passer par-dessus")
                                                hint: qsTr("Passer par-dessus la piste au-dessus dans la pile")
                                                enabled: lane.index > 0
                                                disabledReason: qsTr("Déjà tout en haut de la pile")
                                                onClicked: { trackActions.close(); root.edit("moveTrack", { trackId: lane.track.id, delta: 1 }) }
                                            }
                                            LButton {
                                                objectName: "trackDown-" + lane.index
                                                width: 210
                                                implicitHeight: 26
                                                text: qsTr("▼ Passer dessous")
                                                hint: qsTr("Passer sous la piste en dessous dans la pile")
                                                enabled: lane.index < root.lanes.length - 1
                                                disabledReason: qsTr("Déjà tout en bas de la pile")
                                                onClicked: { trackActions.close(); root.edit("moveTrack", { trackId: lane.track.id, delta: -1 }) }
                                            }
                                            LButton {
                                                objectName: "trackRemove-" + lane.index
                                                width: 210
                                                implicitHeight: 26
                                                text: qsTr("✕ Supprimer la piste")
                                                hint: qsTr("Supprimer la piste et ses clips (⌘Z la rétablit)")
                                                enabled: !lane.track.locked
                                                disabledReason: qsTr("Piste verrouillée")
                                                onClicked: { trackActions.close(); root.edit("removeTrack", { trackId: lane.track.id }) }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // Règle de temps, collée en haut : cliquer ou glisser y place le curseur.
                Rectangle {
                    id: ruler
                    objectName: "sequenceRuler"
                    y: timeline.contentY
                    z: 30
                    x: root.headerWidth
                    width: timeline.contentWidth - root.headerWidth
                    height: root.rulerHeight
                    color: Theme.panelAlt

                    readonly property int stepMs: root.pps >= 160 ? 500 : (root.pps >= 40 ? 1000 : (root.pps >= 15 ? 5000 : 10000))
                    Repeater {
                        model: Math.ceil(timeline.contentWidth / root.xOf(ruler.stepMs)) + 1
                        Item {
                            required property int index
                            readonly property int t: index * ruler.stepMs
                            x: root.xOf(t)
                            height: root.rulerHeight
                            Rectangle { width: 1; height: parent.t % 5000 === 0 ? 10 : 5; anchors.bottom: parent.bottom; color: Theme.textDim }
                            Text {
                                visible: parent.t % (ruler.stepMs * (root.pps >= 40 ? 1 : 2)) === 0
                                x: 3
                                y: 2
                                text: root.timeText(parent.t).replace(".0", "")
                                color: Theme.textDim
                                font.pixelSize: 9
                                font.family: Theme.mono
                            }
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        preventStealing: true
                        onPressed: (mouse) => PreviewSequence.seek(root.snapped(root.msOf(mouse.x), ""))
                        onPositionChanged: (mouse) => PreviewSequence.seek(root.msOf(mouse.x))
                    }
                    // Repères : clic pour y aller, double-clic pour le retirer.
                    Repeater {
                        model: root.seq.markers || []
                        Text {
                            required property var modelData
                            objectName: "sequenceMarker"
                            x: root.xOf(modelData.t) - 5
                            y: 10
                            text: "▼"
                            color: Theme.preview
                            font.pixelSize: 12
                            MouseArea {
                                anchors.fill: parent
                                anchors.margins: -4
                                onClicked: PreviewSequence.seek(parent.modelData.t)
                                onDoubleClicked: root.edit("removeMarker", { markerId: parent.modelData.id })
                            }
                        }
                    }
                }
                // Coin de la règle, au-dessus des en-têtes.
                Rectangle {
                    x: timeline.contentX
                    y: timeline.contentY
                    z: 31
                    width: root.headerWidth
                    height: root.rulerHeight
                    color: Theme.panel
                    Text {
                        anchors.centerIn: parent
                        text: qsTr("Pistes (haut = dessus)")
                        color: Theme.textDim
                        font.pixelSize: 9
                    }
                }
                // Curseur de lecture.
                Rectangle {
                    objectName: "sequencePlayhead"
                    x: root.headerWidth + root.xOf(root.playhead)
                    y: timeline.contentY
                    z: 25
                    width: 2
                    height: Math.max(timeline.height, timeline.contentHeight)
                    color: Theme.live
                }
            }
        }

        Text {
            objectName: "sequenceStatus"
            Layout.fillWidth: true
            visible: root.status.length > 0
            text: root.status
            color: root.statusFailed ? Theme.warn : Theme.ok
            font.pixelSize: Theme.fontSmall
            elide: Text.ElideRight
        }
    }
}
