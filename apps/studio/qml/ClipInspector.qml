import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Réglages du clip choisi dans la timeline d'une séquence, dans l'inspecteur. Chaque réglage se fait à la souris
// (− / +, curseur, valeur et unité). Une propriété animée (images clés) se règle à l'instant du curseur de
// lecture de l'aperçu : la valeur y devient une image clé. Chaque geste est une étape à annuler.
ColumnLayout {
    id: root
    objectName: "clipInspector"

    property int item: -1
    property string clipId: ""
    readonly property var seq: (Live.revision, item >= 0 ? Studio.sequenceOf(item) : ({}))
    readonly property var media: seq.media || ({})
    readonly property real playhead: PreviewSequence.loaded ? PreviewSequence.position : 0
    property string status: ""
    property bool statusFailed: false

    spacing: 4

    function edit(operation, args) {
        const result = Studio.editSequence(root.item, operation, args || {})
        root.status = result.ok ? "" : (result.message || "")
        root.statusFailed = result.ok !== true
        return result
    }
    function timeText(ms) {
        const total = Math.max(0, Math.round(ms / 100)) / 10
        const minutes = Math.floor(total / 60)
        const seconds = total - minutes * 60
        return minutes + ":" + (seconds < 10 ? "0" : "") + seconds.toFixed(1)
    }
    function findClip(id) {
        for (const track of (root.seq.tracks || [])) {
            for (const clip of track.clips) {
                if (clip.id === id)
                    return { clip: clip, track: track }
            }
        }
        return null
    }
    readonly property var current: (root.seq, findClip(root.clipId))
    readonly property var clip: current ? current.clip : null
    readonly property bool clipLocked: current ? current.track.locked === true : false

    // Valeur d'une propriété à l'instant du curseur : ses images clés, sinon sa valeur fixe.
    function valueAt(clip, property) {
        if (!clip)
            return 0
        const points = (clip.keyframes || {})[property] || []
        const local = Math.max(0, Math.min(clip.duration, root.playhead - clip.start))
        if (points.length === 0)
            return clip[property]
        if (local <= points[0][0])
            return points[0][1]
        for (let i = 1; i < points.length; ++i) {
            if (local <= points[i][0]) {
                const a = points[i - 1], b = points[i]
                return b[0] === a[0] ? b[1] : a[1] + (b[1] - a[1]) * (local - a[0]) / (b[0] - a[0])
            }
        }
        return points[points.length - 1][1]
    }
    function keyframeHere(clip, property) {
        if (!clip)
            return false
        const local = root.playhead - clip.start
        return ((clip.keyframes || {})[property] || []).some(p => Math.abs(p[0] - local) <= 20)
    }
    function animated(clip, property) {
        return clip && ((clip.keyframes || {})[property] || []).length > 0
    }
    // Une propriété animée se règle par une image clé à l'instant du curseur ; sinon, c'est sa valeur fixe.
    function setValue(property, value) {
        if (!root.clip)
            return
        if (animated(root.clip, property)) {
            const local = Math.max(0, Math.min(root.clip.duration, Math.round(root.playhead - root.clip.start)))
            root.edit("setKeyframe", { clipId: root.clip.id, property: property, t: local, value: value })
        } else {
            root.edit("setClip", { clipId: root.clip.id, field: property, value: value })
        }
    }
    function toggleKeyframe(property) {
        if (!root.clip)
            return
        const local = Math.round(root.playhead - root.clip.start)
        if (local < 0 || local > root.clip.duration) {
            root.status = qsTr("Placez le curseur de lecture dans le clip pour y poser une image clé.")
            root.statusFailed = true
            return
        }
        if (keyframeHere(root.clip, property)) {
            const point = (root.clip.keyframes[property] || []).find(p => Math.abs(p[0] - local) <= 20)
            root.edit("removeKeyframe", { clipId: root.clip.id, property: property, t: point[0] })
        } else {
            root.edit("setKeyframe", { clipId: root.clip.id, property: property, t: local, value: valueAt(root.clip, property) })
        }
    }

    Text {
        Layout.fillWidth: true
        visible: !root.clip
        text: qsTr("Choisissez un clip dans la timeline pour le régler. Ajoutez des médias, des textes et des titres avec les boutons ci-dessous : ils se posent à l'instant du curseur.")
        color: Theme.textDim
        font.pixelSize: Theme.fontSmall
        wrapMode: Text.WordWrap
    }

    FullText {
        Layout.fillWidth: true
        visible: root.clip !== null
        text: root.clip ? (root.clip.kind === "text" || root.clip.kind === "title"
                           ? qsTr("%1 « %2 »").arg(root.clip.kind === "title" ? qsTr("Titre") : qsTr("Texte")).arg((root.clip.text || "").split("\n")[0])
                           : ((root.media[root.clip.mediaId] || {}).name || qsTr("Média")))
                          + qsTr(" · %1 → %2").arg(root.timeText(root.clip.start)).arg(root.timeText(root.clip.start + root.clip.duration))
                          + (root.clipLocked ? qsTr(" · piste verrouillée") : "")
                        : ""
        color: Theme.text
        font.pixelSize: Theme.fontSmall
        font.weight: Font.DemiBold
        elide: Text.ElideRight
    }

    LField {
        objectName: "clipText"
        Layout.fillWidth: true
        visible: root.clip !== null && (root.clip.kind === "text" || root.clip.kind === "title")
        enabled: !root.clipLocked
        text: root.clip ? (root.clip.text || "") : ""
        placeholderText: qsTr("Texte du clip")
        onEditingFinished: if (root.clip && text !== root.clip.text) root.edit("setClip", { clipId: root.clip.id, field: "text", value: text })
    }

    ValueControl {
        objectName: "clipSize"
        Layout.fillWidth: true
        visible: root.clip !== null && (root.clip.kind === "text" || root.clip.kind === "title")
        label: qsTr("Taille")
        value: root.clip && root.clip.style ? (root.clip.style.size || 64) : 64
        from: 16; to: 200; step: 4; unit: "px"
        canEdit: !root.clipLocked
        onEdited: (v) => root.edit("setClip", { clipId: root.clip.id, field: "style.size", value: Math.round(v) })
    }
    ValueControl {
        objectName: "clipOpacity"
        Layout.fillWidth: true
        visible: root.clip !== null && root.clip.kind !== "audio"
        label: qsTr("Opacité")
        value: Math.round(root.valueAt(root.clip, "opacity") * 100)
        from: 0; to: 100; step: 5; unit: "%"
        animatable: "opacity"
        keyed: root.keyframeHere(root.clip, "opacity")
        canEdit: !root.clipLocked
        onEdited: (v) => root.setValue("opacity", v / 100)
        onKeyframeToggled: root.toggleKeyframe("opacity")
    }
    ValueControl {
        objectName: "clipScale"
        Layout.fillWidth: true
        visible: root.clip !== null && root.clip.kind !== "audio"
        label: qsTr("Échelle")
        value: Math.round(root.valueAt(root.clip, "scale") * 100)
        from: 5; to: 400; step: 5; unit: "%"
        animatable: "scale"
        keyed: root.keyframeHere(root.clip, "scale")
        canEdit: !root.clipLocked
        onEdited: (v) => root.setValue("scale", v / 100)
        onKeyframeToggled: root.toggleKeyframe("scale")
    }
    ValueControl {
        objectName: "clipX"
        Layout.fillWidth: true
        visible: root.clip !== null && root.clip.kind !== "audio"
        label: qsTr("Position X")
        value: Math.round(root.valueAt(root.clip, "x") * 100)
        from: -100; to: 100; step: 1; unit: "%"
        animatable: "x"
        keyed: root.keyframeHere(root.clip, "x")
        canEdit: !root.clipLocked
        onEdited: (v) => root.setValue("x", v / 100)
        onKeyframeToggled: root.toggleKeyframe("x")
    }
    ValueControl {
        objectName: "clipY"
        Layout.fillWidth: true
        visible: root.clip !== null && root.clip.kind !== "audio"
        label: qsTr("Position Y")
        value: Math.round(root.valueAt(root.clip, "y") * 100)
        from: -100; to: 100; step: 1; unit: "%"
        animatable: "y"
        keyed: root.keyframeHere(root.clip, "y")
        canEdit: !root.clipLocked
        onEdited: (v) => root.setValue("y", v / 100)
        onKeyframeToggled: root.toggleKeyframe("y")
    }
    ValueControl {
        objectName: "clipVolume"
        Layout.fillWidth: true
        visible: root.clip !== null && (root.clip.kind === "video" || root.clip.kind === "audio")
        label: qsTr("Volume")
        value: Math.round(root.valueAt(root.clip, "volume") * 100)
        from: 0; to: 100; step: 5; unit: "%"
        animatable: "volume"
        keyed: root.keyframeHere(root.clip, "volume")
        canEdit: !root.clipLocked
        onEdited: (v) => root.setValue("volume", v / 100)
        onKeyframeToggled: root.toggleKeyframe("volume")
    }
    ValueControl {
        objectName: "clipFadeIn"
        Layout.fillWidth: true
        visible: root.clip !== null
        label: qsTr("Fondu entrée")
        value: root.clip ? root.clip.fadeIn / 1000 : 0
        from: 0; to: root.clip ? Math.max(0.1, root.clip.duration / 1000) : 1; step: 0.1; unit: "s"; decimals: 1
        canEdit: !root.clipLocked
        onEdited: (v) => root.edit("setClip", { clipId: root.clip.id, field: "fadeIn", value: Math.round(v * 1000) })
    }
    ValueControl {
        objectName: "clipFadeOut"
        Layout.fillWidth: true
        visible: root.clip !== null
        label: qsTr("Fondu sortie")
        value: root.clip ? root.clip.fadeOut / 1000 : 0
        from: 0; to: root.clip ? Math.max(0.1, root.clip.duration / 1000) : 1; step: 0.1; unit: "s"; decimals: 1
        canEdit: !root.clipLocked
        onEdited: (v) => root.edit("setClip", { clipId: root.clip.id, field: "fadeOut", value: Math.round(v * 1000) })
    }
    RowLayout {
        Layout.fillWidth: true
        visible: root.clip !== null && (root.clip.kind === "video" || root.clip.kind === "image" || root.clip.kind === "audio")
        spacing: 6

        Text {
            Layout.preferredWidth: 62
            text: qsTr("Cadrage")
            color: Theme.textDim
            font.pixelSize: Theme.fontSmall
            visible: root.clip !== null && root.clip.kind !== "audio"
        }
        LComboBox {
            objectName: "clipFit"
            Layout.fillWidth: true
            visible: root.clip !== null && root.clip.kind !== "audio"
            enabled: !root.clipLocked
            disabledReason: qsTr("Piste verrouillée")
            textRole: "label"
            valueRole: "fit"
            model: [ { fit: "contain", label: qsTr("Ajuster") }, { fit: "cover", label: qsTr("Remplir") },
                     { fit: "stretch", label: qsTr("Étirer") } ]
            readonly property string wanted: root.clip ? root.clip.fit : "contain"
            onWantedChanged: currentIndex = Math.max(0, indexOfValue(wanted))
            Component.onCompleted: currentIndex = Math.max(0, indexOfValue(wanted))
            onActivated: root.edit("setClip", { clipId: root.clip.id, field: "fit", value: currentValue })
        }
    }

    ValueControl {
        objectName: "clipZoom"
        Layout.fillWidth: true
        visible: root.clip !== null && (root.clip.kind === "video" || root.clip.kind === "image")
        label: qsTr("Recadrage")
        value: root.clip ? Math.round((root.clip.zoom || 1) * 100) : 100
        from: 100; to: 400; step: 10; unit: "%"
        canEdit: !root.clipLocked
        onEdited: (v) => root.edit("setClip", { clipId: root.clip.id, field: "zoom", value: v / 100 })
    }
    ValueControl {
        objectName: "clipFocusX"
        Layout.fillWidth: true
        visible: root.clip !== null && (root.clip.kind === "video" || root.clip.kind === "image") && (root.clip.zoom > 1 || root.clip.fit === "cover")
        label: qsTr("Partie ↔")
        value: root.clip ? Math.round((root.clip.focusX === undefined ? 0.5 : root.clip.focusX) * 100) : 50
        from: 0; to: 100; step: 5; unit: "%"
        canEdit: !root.clipLocked
        onEdited: (v) => root.edit("setClip", { clipId: root.clip.id, field: "focusX", value: v / 100 })
    }
    ValueControl {
        objectName: "clipFocusY"
        Layout.fillWidth: true
        visible: root.clip !== null && (root.clip.kind === "video" || root.clip.kind === "image") && (root.clip.zoom > 1 || root.clip.fit === "cover")
        label: qsTr("Partie ↕")
        value: root.clip ? Math.round((root.clip.focusY === undefined ? 0.5 : root.clip.focusY) * 100) : 50
        from: 0; to: 100; step: 5; unit: "%"
        canEdit: !root.clipLocked
        onEdited: (v) => root.edit("setClip", { clipId: root.clip.id, field: "focusY", value: v / 100 })
    }

    LCheck {
        objectName: "clipLoop"
        Layout.fillWidth: true
        visible: root.clip !== null && (root.clip.kind === "video" || root.clip.kind === "audio")
        enabled: !root.clipLocked
        disabledReason: qsTr("Piste verrouillée")
        text: qsTr("Boucle dans le clip")
        hint: qsTr("Le média recommence s'il est plus court que le clip ; sans boucle, le clip ne dépasse pas la fin du média")
        checked: root.clip ? root.clip.loop === true : false
        onToggled: root.edit("setClip", { clipId: root.clip.id, field: "loop", value: checked })
    }

    Text {
        objectName: "clipInspectorStatus"
        Layout.fillWidth: true
        visible: root.status.length > 0
        text: root.status
        color: root.statusFailed ? Theme.warn : Theme.ok
        font.pixelSize: Theme.fontSmall
        wrapMode: Text.WordWrap
    }
}
