import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic
import Lyne.Backend

// Espace Régie : deux pistes sous les moniteurs PREVIEW et LIVE.
// Piste 2 : les superpositions, chacune allumée ou éteinte seule, sans toucher à la base.
// Piste 1 : la base, un élément du déroulé et ses diapositives.
// « Aperçu » prépare dans PREVIEW sans toucher l'antenne ; « Direct » agit tout de suite sans toucher PREVIEW ;
// « Prendre » passe PREVIEW à l'antenne avec la transition choisie. Le texte reste toujours au-dessus des médias.
Panel {
    id: root

    signal workspaceRequested(string name)

    title: qsTr("Régie")
    subtitle: Live.previewPrepared ? qsTr("préparation en cours") : ""
    accent: Theme.live
    tools: WorkspaceSwitch {
        current: "regie"
        onChosen: (name) => root.workspaceRequested(name)
    }

    // Un clic sur une carte ou une vignette : PREVIEW, ou l'antenne si « Clic = direct » est allumé.
    // Largeurs minimales des cartes des pistes : rien n'y est coupé à ces largeurs (essayé par l'autotest).
    readonly property int minCard: 170
    readonly property int minSource: 186   // trois boutons : « Aperçu », « Direct », « PiP »
    // La largeur disponible, celle de la zone (pas celle des grilles : elle dépend de leur nombre de colonnes).
    readonly property real trackWidth: scroll.availableWidth
    function gridColumns(width, count, minimum) {
        const cell = (minimum || minCard) + 6
        return Math.max(1, Math.min(Math.max(1, count), Math.floor((width + 6) / cell)))
    }
    function scrollTrack(view, direction) {
        trackScroll.target = view
        trackScroll.to = Math.max(view.originX, Math.min(view.originX + view.contentWidth - view.width,
                                                          view.contentX + direction * view.width * 0.8))
        trackScroll.restart()
    }
    NumberAnimation { id: trackScroll; property: "contentX"; duration: 220; easing.type: Easing.OutCubic }

    function send(ref) {
        return RegieView.regieClickLive ? Live.sendDirectToLive(ref) : Live.sendToPreview(ref)
    }
    function overlayOn(scene, id) {
        return (scene.overlays || []).some(o => o.id === id && o.on === true)
    }
    function overlayKnown(scene, id) {
        return (scene.overlays || []).some(o => o.id === id)
    }
    readonly property bool sectionChosen: Live.selectedItemKind === "section"
    // Les caméras du poste, demandées seulement quand l'espace Régie est montré.
    readonly property var cameras: root.visible ? Sources.cameras : []
    // PREVIEW et LIVE lus une fois pour tout le panneau.
    readonly property var preview: Live.previewScene
    readonly property var onAir: Live.liveScene

    // --- Incrustation : le média et le cadre de PREVIEW s'il y est préparé, sinon de l'antenne -------------------
    property var pipChoices: {
        Live.revision
        return root.visible ? Live.pipChoices() : []
    }
    readonly property var pipPrepared: root.preview.pip || ({})
    readonly property bool pipOnlyInPreview: (pipPrepared.mediaId || pipPrepared.cameraId || "").length > 0 && !root.overlayOn(root.onAir, "pip")
    readonly property string cameraRefusal: Sources.cameraPermission === "denied"
                                            ? qsTr("Accès aux caméras refusé : Réglages Système › Confidentialité et sécurité › Caméra")
                                            : qsTr("Accès aux caméras pas encore autorisé : « Autoriser les caméras »")
    readonly property var pipShown: pipOnlyInPreview ? pipPrepared : (Live.pip.mediaId ? Live.pip : pipPrepared)
    // Le son de l'incrustation : coupé par défaut ; activé, il part avec elle quand elle est à l'antenne (jamais depuis
    // PREVIEW). L'état écrit sur la carte vient de la session (la règle) et du pool des sources (ce qui sort vraiment).
    readonly property string pipUrl: root.pipShown.source || ""
    readonly property bool pipIsVideo: root.pipShown.kind === "video"
    readonly property int pipHasAudio: { Sources.revision; return root.pipIsVideo ? Sources.audioOf(root.pipUrl) : -1 }
    readonly property bool pipAudibleNow: { Sources.revision; return root.pipUrl.length > 0 && Sources.audibleSource === root.pipUrl }
    readonly property string pipAudioText: {
        if ((root.pipShown.cameraId || "").length > 0)
            return qsTr("Caméra : image seule, sans son")
        if (root.pipShown.kind === "image")
            return qsTr("Image : sans son")
        if (!root.pipIsVideo)
            return ""
        if (root.pipHasAudio === 0)
            return qsTr("Vidéo sans piste son")
        if (!Live.pipAudio)
            return qsTr("Son coupé")
        if (Live.pipAudioHold.length > 0)
            return qsTr("Son retenu")
        if (root.pipAudibleNow)
            return qsTr("SON À L'ANTENNE · %1 %").arg(Math.round(Live.pipVolume * 100))
        return root.overlayOn(root.onAir, "pip") ? qsTr("Son activé") : qsTr("Son activé : s'entendra à l'antenne")
    }
    readonly property string pipAudioReason: !root.pipIsVideo ? qsTr("Seule une vidéo incrustée a un son (une image ou une caméra n'en ont pas)")
                                           : (root.pipHasAudio === 0 ? qsTr("Cette vidéo n'a pas de piste son") : "")
    readonly property string pipMediaId: pipShown.mediaId || pipShown.cameraId || ""
    readonly property var pipRect: ({ x: pipShown.x === undefined ? 0.64 : pipShown.x, y: pipShown.y === undefined ? 0.06 : pipShown.y,
                                      w: pipShown.w || 0.3, h: pipShown.h || 0.3 })
    // Le cadre se règle là où l'incrustation est : en PREVIEW si elle n'y est que préparée, sinon à l'antenne.
    function setPipRect(rect) {
        if (root.pipOnlyInPreview)
            Live.sendToPreview({ track: "overlay", kind: "pip", on: true,
                                 params: root.pipShown.kind === "camera" ? { source: { kind: "camera", deviceId: root.pipShown.cameraId }, rect: rect }
                                                                         : { mediaId: root.pipMediaId, rect: rect } })
        else
            Live.setPipRect(rect.x, rect.y, rect.w, rect.h)
    }
    function pipCorner(corner, size) {
        const w = size, h = size
        const left = corner === "tl" || corner === "bl"
        const top = corner === "tl" || corner === "tr"
        return { x: left ? 0.04 : 1 - w - 0.04, y: top ? 0.06 : 1 - h - 0.06, w: w, h: h }
    }
    readonly property string pipCornerNow: (pipRect.x < 0.5 ? (pipRect.y < 0.5 ? "tl" : "bl") : (pipRect.y < 0.5 ? "tr" : "br"))

    function networkChip(state) {
        return ({ waiting: qsTr("ATTENTE"), live: qsTr("REÇU"), stalled: qsTr("FIGÉE"), lost: qsTr("PERDUE"),
                  reconnecting: qsTr("RECONNEXION"), error: qsTr("ERREUR"), stopped: qsTr("ARRÊTÉ") })[state] || qsTr("TÉLÉPHONE")
    }

    // Lyne Broadcast : un QR à usage unique (10 minutes) pour appairer un téléphone ; les téléphones appairés, leur état.
    Popup {
        id: lynePopup
        parent: Overlay.overlay
        x: (parent.width - width) / 2
        y: (parent.height - height) / 2
        width: Math.min(640, parent.width - 40)
        padding: 14
        modal: false
        background: Rectangle { color: Theme.panel; border.color: Theme.border; radius: Theme.radius }
        onClosed: Broadcast.cancelInvite()

        contentItem: ColumnLayout {
            objectName: "lynePopupContent"
            spacing: 8
            Text {
                text: qsTr("Lyne Broadcast")
                color: Theme.text
                font.pixelSize: Theme.fontBase
                font.weight: Font.DemiBold
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.textDim
                font.pixelSize: Theme.fontSmall
                text: qsTr("Le téléphone (application Lyne Broadcast, même réseau) scanne ce QR : il est appairé, reçoit son nom de caméra, "
                           + "et voit son tally (rouge : à l'antenne, vert : dans PREVIEW). Le QR ne sert qu'une fois et expire au bout de 10 minutes. "
                           + "Quand il diffuse, il apparaît dans la Piste 1 comme une caméra.")
            }
            FullText {
                objectName: "lyneGatewayState"
                Layout.fillWidth: true
                color: BroadcastGateway.running || BroadcastGateway.available ? Theme.textDim : Theme.warn
                font.pixelSize: Theme.fontSmall
                text: !BroadcastGateway.available
                      ? qsTr("Passerelle vidéo absente sur ce poste (MediaMTX, installée par tools/fetch-mediamtx.sh) : les téléphones s'appairent, mais leur image ne peut pas arriver.")
                      : BroadcastGateway.running ? qsTr("Passerelle vidéo en marche : les téléphones appairés peuvent diffuser.")
                      : (BroadcastGateway.errorText !== "" ? BroadcastGateway.errorText
                                                          : qsTr("Passerelle vidéo prête : elle démarre au premier téléphone appairé."))
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                LField { id: lyneLabel; objectName: "lyneLabel"; Layout.fillWidth: true; placeholderText: qsTr("Nom de la caméra") }
                LButton {
                    objectName: "lyneInviteCreate"
                    text: (Broadcast.invite.link || "").length > 0 ? qsTr("Nouveau QR") : qsTr("Créer le QR")
                    primary: true
                    hint: qsTr("Ouvre l'écoute du poste sur le réseau local (port %1) et affiche un QR à usage unique").arg(9443)
                    onClicked: lyneMessage.text = Broadcast.createInvite(lyneLabel.text).message || ""
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                visible: (Broadcast.invite.link || "").length > 0
                Image {
                    objectName: "lyneQr"
                    Layout.preferredWidth: 220
                    Layout.preferredHeight: 220
                    sourceSize.width: 220
                    sourceSize.height: 220
                    smooth: false
                    source: (Broadcast.invite.link || "").length > 0 ? "image://qr/" + encodeURIComponent(Broadcast.invite.link) : ""
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    FullText {
                        Layout.fillWidth: true
                        text: Broadcast.invite.slotLabel || ""
                        color: Theme.text
                        font.pixelSize: Theme.fontBase
                        font.weight: Font.DemiBold
                    }
                    Text {
                        objectName: "lyneCountdown"
                        text: qsTr("Valable encore %1 min %2 s, une seule fois").arg(Math.floor((Broadcast.invite.secondsLeft || 0) / 60))
                              .arg(String((Broadcast.invite.secondsLeft || 0) % 60).padStart(2, "0"))
                        color: Theme.textDim
                        font.pixelSize: Theme.fontSmall
                    }
                    LButton {
                        objectName: "lyneInviteCancel"
                        text: qsTr("Annuler le QR")
                        implicitHeight: 26
                        font.pixelSize: Theme.fontSmall
                        hint: qsTr("Le QR affiché ne servira plus")
                        onClicked: Broadcast.cancelInvite()
                    }
                }
            }
            FullText {
                id: lyneMessage
                objectName: "lyneMessage"
                Layout.fillWidth: true
                visible: text.length > 0 || Broadcast.errorText.length > 0
                text: Broadcast.errorText
                color: Theme.error
                font.pixelSize: Theme.fontSmall
            }
            Repeater {
                model: Broadcast.phones
                RowLayout {
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    spacing: 8
                    FullText {
                        Layout.fillWidth: true
                        color: modelData.connected ? Theme.text : Theme.textDim
                        font.pixelSize: Theme.fontSmall
                        text: modelData.name + " — " + (modelData.connected
                              ? qsTr("relié · %1 · %2 · tally %3").arg(modelData.state || qsTr("prêt"))
                                    .arg(modelData.battery === undefined || modelData.battery === null || modelData.battery < 0
                                         ? qsTr("batterie inconnue") : qsTr("batterie %1 %").arg(modelData.battery))
                                    .arg(modelData.tally === "program" ? qsTr("antenne") : (modelData.tally === "preview" ? qsTr("PREVIEW") : qsTr("éteint")))
                              : qsTr("non relié")) + (modelData.model ? " · " + modelData.model : "")
                    }
                    LButton {
                        // Retirer oblige à rescanner un QR (et coupe l'image s'il est à l'antenne) : un second clic confirme.
                        property bool armed: false
                        objectName: "lynePhoneRemove-" + index
                        text: armed ? qsTr("Confirmer le retrait") : qsTr("Retirer")
                        implicitHeight: 26
                        font.pixelSize: Theme.fontSmall
                        hint: armed ? qsTr("Cliquez encore pour retirer ce téléphone : il devra scanner un nouveau QR")
                                    : qsTr("Ce téléphone ne sera plus appairé : il devra scanner un nouveau QR")
                        onClicked: {
                            if (!armed) {
                                armed = true
                                disarm.restart()
                            } else {
                                Broadcast.removePhone(modelData.id)
                            }
                        }
                        Timer { id: disarm; interval: 5000; onTriggered: parent.armed = false }
                    }
                }
            }
            LButton {
                objectName: "lyneClose"
                Layout.alignment: Qt.AlignRight
                text: qsTr("Fermer")
                onClicked: lynePopup.close()
            }
        }
    }

    // Les téléphones en SRT : ajouter (port, latence, mot de passe), l'adresse à saisir dans l'appli, retirer.
    Popup {
        id: phonePopup
        parent: Overlay.overlay
        x: (parent.width - width) / 2
        y: (parent.height - height) / 2
        width: Math.min(620, parent.width - 40)
        padding: 14
        modal: false
        background: Rectangle { color: Theme.panel; border.color: Theme.border; radius: Theme.radius }

        contentItem: ColumnLayout {
            objectName: "phonePopupContent"
            spacing: 8
            Text {
                text: qsTr("Téléphones en SRT (réseau local)")
                color: Theme.text
                font.pixelSize: Theme.fontBase
                font.weight: Font.DemiBold
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.textDim
                font.pixelSize: Theme.fontSmall
                text: qsTr("Le téléphone et ce poste sont sur le même réseau (même Wi-Fi). Dans l'appli du téléphone (par exemple Larix Broadcaster), "
                           + "créez une connexion SRT en mode « caller » vers l'adresse ci-dessous, avec son mot de passe ; vidéo H.264 ou HEVC, une image "
                           + "clé par seconde. Le son n'est pas repris. Au premier usage, macOS peut demander d'autoriser les connexions entrantes.")
            }
            Repeater {
                model: Sources.networkSources
                RowLayout {
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    spacing: 8
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        FullText {
                            Layout.fillWidth: true
                            text: modelData.name + " — " + modelData.label
                            color: modelData.state === "live" ? Theme.ok : Theme.text
                            font.pixelSize: Theme.fontSmall
                            font.weight: Font.DemiBold
                        }
                        TextEdit {
                            objectName: "phoneAddress-" + index
                            Layout.fillWidth: true
                            readOnly: true
                            selectByMouse: true
                            wrapMode: TextEdit.WrapAnywhere
                            color: Theme.text
                            font.pixelSize: Theme.fontSmall
                            text: qsTr("%1   ·   mot de passe : %2   ·   latence : %3 ms").arg(modelData.address)
                                  .arg(modelData.passphrase.length > 0 ? modelData.passphrase : qsTr("aucun")).arg(modelData.latencyMs)
                        }
                    }
                    LButton {
                        objectName: "phoneRemove-" + index
                        text: qsTr("Retirer")
                        implicitHeight: 26
                        font.pixelSize: Theme.fontSmall
                        hint: qsTr("Ferme l'écoute de ce téléphone (s'il est à l'antenne, il disparaît)")
                        onClicked: Sources.removeNetworkSource(modelData.id)
                    }
                }
            }
            GridLayout {
                Layout.fillWidth: true
                columns: 4
                columnSpacing: 8
                rowSpacing: 4
                Text { text: qsTr("Nom"); color: Theme.textDim; font.pixelSize: Theme.fontSmall }
                Text { text: qsTr("Port"); color: Theme.textDim; font.pixelSize: Theme.fontSmall }
                Text { text: qsTr("Latence (ms)"); color: Theme.textDim; font.pixelSize: Theme.fontSmall }
                Text { text: qsTr("Mot de passe"); color: Theme.textDim; font.pixelSize: Theme.fontSmall }
                LField { id: phoneName; objectName: "phoneName"; Layout.fillWidth: true; placeholderText: qsTr("Téléphone") }
                LField { id: phonePort; objectName: "phonePort"; Layout.preferredWidth: 80; text: "9000"; inputMethodHints: Qt.ImhDigitsOnly }
                LField { id: phoneLatency; objectName: "phoneLatency"; Layout.preferredWidth: 80; text: "200"; inputMethodHints: Qt.ImhDigitsOnly }
                LField { id: phonePassphrase; objectName: "phonePassphrase"; Layout.fillWidth: true }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                FullText {
                    id: phoneMessage
                    objectName: "phoneMessage"
                    Layout.fillWidth: true
                    color: Theme.textDim
                    font.pixelSize: Theme.fontSmall
                }
                LButton {
                    objectName: "phoneAdd"
                    text: qsTr("Ajouter")
                    primary: true
                    onClicked: {
                        const result = Sources.addSrtSource(phoneName.text, parseInt(phonePort.text), parseInt(phoneLatency.text), phonePassphrase.text)
                        phoneMessage.text = result.message
                        if (result.ok) {
                            phonePort.text = String(parseInt(phonePort.text) + 1)
                            phonePassphrase.text = Sources.generatePassphrase()
                        }
                    }
                }
                LButton {
                    objectName: "phoneClose"
                    text: qsTr("Fermer")
                    onClicked: phonePopup.close()
                }
            }
        }
    }

    Popup {
        id: pipFramePopup
        parent: Overlay.overlay
        x: (parent.width - width) / 2
        y: (parent.height - height) / 2
        padding: 12
        modal: false
        background: Rectangle { color: Theme.panel; border.color: Theme.border; radius: Theme.radius }

        contentItem: ColumnLayout {
            objectName: "pipFrameContent"
            spacing: 8
            Text {
                text: qsTr("Cadre de l'incrustation")
                Layout.fillWidth: true
                color: Theme.text
                font.pixelSize: Theme.fontBase
                font.weight: Font.DemiBold
            }
            RowLayout {
                spacing: 4
                Repeater {
                    model: [ { key: "tl", label: "↖", hint: qsTr("En haut à gauche") }, { key: "tr", label: "↗", hint: qsTr("En haut à droite") },
                             { key: "bl", label: "↙", hint: qsTr("En bas à gauche") }, { key: "br", label: "↘", hint: qsTr("En bas à droite") } ]
                    LButton {
                        required property var modelData
                        objectName: "pipCorner-" + modelData.key
                        text: modelData.label
                        hint: modelData.hint
                        active: root.pipCornerNow === modelData.key
                        onClicked: root.setPipRect(root.pipCorner(modelData.key, root.pipRect.w))
                    }
                }
            }
            RowLayout {
                spacing: 4
                Repeater {
                    model: [ { key: "s", size: 0.22, label: qsTr("Petit") }, { key: "m", size: 0.3, label: qsTr("Moyen") },
                             { key: "l", size: 0.4, label: qsTr("Grand") } ]
                    LButton {
                        required property var modelData
                        objectName: "pipSize-" + modelData.key
                        text: modelData.label
                        hint: qsTr("%1 % de la largeur de l'image").arg(Math.round(modelData.size * 100))
                        active: Math.abs(root.pipRect.w - modelData.size) < 0.005
                        onClicked: root.setPipRect(root.pipCorner(root.pipCornerNow, modelData.size))
                    }
                }
            }
            Text {
                text: qsTr("Son de l'incrustation")
                color: Theme.text
                font.pixelSize: Theme.fontBase
                font.weight: Font.DemiBold
            }
            RowLayout {
                spacing: 8
                Text {
                    text: qsTr("Volume")
                    color: Theme.textDim
                    font.pixelSize: Theme.fontSmall
                }
                Slider {
                    objectName: "pipVolume"
                    Layout.preferredWidth: 160
                    from: 0
                    to: 1
                    value: Live.pipVolume
                    enabled: Live.pipAudio && root.pipAudioReason.length === 0
                    onMoved: Live.setPipVolume(value)
                    ToolTip.visible: hovered
                    ToolTip.text: Live.pipAudio ? qsTr("Volume du son de l'incrustation (distinct de celui de la base)")
                                                : qsTr("Activez d'abord « Son » sur la carte de l'incrustation")
                }
                Text {
                    text: qsTr("%1 %").arg(Math.round(Live.pipVolume * 100))
                    color: Theme.textDim
                    font.pixelSize: Theme.fontSmall
                }
            }
            FullText {
                objectName: "pipAudioState"
                Layout.preferredWidth: 260
                wrapMode: Text.WordWrap
                text: Live.pipAudioHold.length > 0 && Live.pipAudio ? Live.pipAudioHold : root.pipAudioText
                color: root.pipAudibleNow ? Theme.live : Theme.textDim
                font.pixelSize: Theme.fontSmall
            }
            LButton {
                objectName: "pipFrameClose"
                Layout.alignment: Qt.AlignRight
                text: qsTr("Fermer")
                onClicked: pipFramePopup.close()
            }
        }
    }

    // Une superposition de la Piste 2 : son état à l'antenne et en PREVIEW, et deux gestes.
    component OverlayCard: Rectangle {
        id: card
        required property string overlayId
        required property string name
        property string detail: ""
        property bool available: true
        property string reason: ""
        property string idle: reason       // sur la carte, quand rien n'est disponible : court ; la raison entière est sur les boutons
        // Facultatif : une ligne de commandes de plus (média et cadre de l'incrustation), sous le détail.
        property Component chooser: null
        readonly property bool liveOn: root.overlayOn(root.onAir, overlayId)
        readonly property bool previewOn: root.overlayOn(root.preview, overlayId)

        objectName: "overlayCard-" + overlayId
        // Grille fluide : au moins root.minCard de large, la place restante partagée ; la hauteur suit le contenu.
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumWidth: root.minCard
        Layout.alignment: Qt.AlignTop
        implicitWidth: root.minCard
        implicitHeight: cardColumn.implicitHeight + 14
        radius: Theme.radius
        color: Theme.panelAlt
        border.width: liveOn || previewOn ? 2 : 1
        border.color: liveOn ? Theme.live : (previewOn ? Theme.preview : Theme.border)

        ColumnLayout {
            id: cardColumn
            anchors.fill: parent
            anchors.margins: 7
            spacing: 4

            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Text {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    text: card.name
                    wrapMode: Text.WordWrap
                    color: Theme.text
                    font.pixelSize: Theme.fontSmall
                    font.weight: Font.DemiBold
                }
                Text {
                    Layout.alignment: Qt.AlignTop
                    objectName: "overlayState-" + card.overlayId
                    text: card.liveOn ? qsTr("À L'ANTENNE") : (card.previewOn ? qsTr("EN PREVIEW") : qsTr("éteint"))
                    color: card.liveOn ? Theme.live : (card.previewOn ? Theme.preview : Theme.textDim)
                    font.pixelSize: Theme.fontSmall
                    font.weight: Font.DemiBold
                }
            }
            FullText {
                Layout.fillWidth: true
                visible: text.length > 0
                text: card.available ? card.detail : card.idle
                fullText: card.available ? card.detail : card.reason
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                color: Theme.textDim
                font.pixelSize: Theme.fontSmall
            }
            Loader {
                Layout.fillWidth: true
                visible: card.chooser !== null
                sourceComponent: card.chooser
            }
            Item { Layout.fillHeight: true }   // les boutons restent en bas, à la même hauteur d'une carte à l'autre
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                LButton {
                    objectName: "overlayPreview-" + card.overlayId
                    Layout.fillWidth: true
                    text: qsTr("Aperçu")
                    implicitHeight: 24
                    font.pixelSize: Theme.fontSmall
                    active: card.previewOn
                    accent: Theme.preview
                    enabled: card.available && Live.serviceOpen
                    disabledReason: !Live.serviceOpen ? qsTr("Ouvrez ou créez d'abord un service") : card.reason
                    hint: card.previewOn ? qsTr("Éteindre dans PREVIEW (l'antenne ne bouge pas)")
                                         : qsTr("Allumer dans PREVIEW (l'antenne ne bouge pas) ; « Prendre » l'enverra")
                    onClicked: Live.sendToPreview({ track: "overlay", id: card.overlayId, on: !card.previewOn })
                }
                LButton {
                    objectName: "overlayLive-" + card.overlayId
                    Layout.fillWidth: true
                    text: qsTr("Direct")
                    implicitHeight: 24
                    font.pixelSize: Theme.fontSmall
                    active: card.liveOn
                    accent: Theme.live
                    enabled: card.available && Live.serviceOpen
                    disabledReason: !Live.serviceOpen ? qsTr("Ouvrez ou créez d'abord un service") : card.reason
                    hint: card.liveOn ? qsTr("Retirer de l'antenne tout de suite (la base et PREVIEW ne bougent pas)")
                                      : qsTr("À l'antenne tout de suite, par-dessus la base (PREVIEW ne bouge pas)")
                    onClicked: Live.sendDirectToLive({ track: "overlay", id: card.overlayId, on: !card.liveOn })
                }
            }
        }
    }

    component TrackLabel: Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.textDim
        font.pixelSize: Theme.fontSmall
        font.weight: Font.DemiBold
        font.letterSpacing: 0.6
    }

    ScrollView {
        id: scroll
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth

        ColumnLayout {
            width: scroll.availableWidth
            height: Math.max(scroll.availableHeight, implicitHeight)
            spacing: 6

            // --- Prise, transition, clic direct ---------------------------------------------------------
            Flow {
                Layout.fillWidth: true
                spacing: 6

                LButton {
                    objectName: "regieTake"
                    text: qsTr("Prendre ▶")
                    implicitHeight: 28
                    primary: enabled
                    accent: Theme.live
                    enabled: Live.serviceOpen && Live.hasNext
                    disabledReason: !Live.serviceOpen ? qsTr("Ouvrez ou créez d'abord un service")
                                                      : qsTr("Rien de préparé, et rien après dans le déroulé")
                    hint: qsTr("PREVIEW passe à l'antenne avec la transition choisie (comme « Suivant », %1)").arg(Shortcuts.labels.next)
                    onClicked: Live.takePreviewToLive()
                }
                Text {
                    height: 28
                    verticalAlignment: Text.AlignVCenter
                    text: qsTr("Transition :")
                    color: Theme.textDim
                    font.pixelSize: Theme.fontSmall
                }
                Repeater {
                    model: [
                        { key: "slide", label: qsTr("Diapositive"), hint: qsTr("Chaque diapositive arrive avec sa propre transition (réglée dans l'inspecteur)") },
                        { key: "cut", label: qsTr("Cut"), hint: qsTr("Les envois de la régie passent d'un coup, sans fondu") },
                        { key: "fade", label: qsTr("Fondu"), hint: qsTr("Les envois de la régie arrivent en fondu d'une demi-seconde") }
                    ]
                    LButton {
                        required property var modelData
                        objectName: "regieTransition-" + modelData.key
                        text: modelData.label
                        hint: modelData.hint
                        implicitHeight: 28
                        font.pixelSize: Theme.fontSmall
                        active: Live.takeTransition === modelData.key
                        onClicked: Live.takeTransition = modelData.key
                    }
                }
                LButton {
                    objectName: "regieClickLive"
                    text: qsTr("Clic = direct")
                    implicitHeight: 28
                    font.pixelSize: Theme.fontSmall
                    active: RegieView.regieClickLive
                    accent: Theme.live
                    hint: RegieView.regieClickLive
                          ? qsTr("Un clic sur une vignette l'envoie à l'antenne. Cliquer ici pour qu'un clic la prépare dans PREVIEW")
                          : qsTr("Un clic sur une vignette la prépare dans PREVIEW. Cliquer ici pour qu'un clic l'envoie à l'antenne")
                    onClicked: RegieView.regieClickLive = !RegieView.regieClickLive
                }
                LButton {
                    objectName: "regieClearPreview"
                    text: qsTr("Vider PREVIEW")
                    implicitHeight: 28
                    font.pixelSize: Theme.fontSmall
                    enabled: Live.previewPrepared
                    disabledReason: qsTr("Rien de préparé : PREVIEW montre la diapositive suivante")
                    hint: qsTr("Oublie ce qui est préparé : PREVIEW revient à la diapositive suivante")
                    onClicked: Live.clearPreview()
                }
            }

            // --- Piste 2 : superpositions ----------------------------------------------------------------
            TrackLabel { text: qsTr("PISTE 2 — SUPERPOSITIONS, toujours au-dessus des médias") }
            GridLayout {
                    id: overlays
                    objectName: "regieTrack2"
                    Layout.fillWidth: true
                    columns: root.gridColumns(root.trackWidth, 5)
                    columnSpacing: 6
                    rowSpacing: 6

                    OverlayCard {
                        overlayId: "bandeau"
                        name: qsTr("Bandeau")
                        available: root.overlayKnown(root.onAir, "bandeau") || root.overlayKnown(root.preview, "bandeau")
                        // Le bandeau préparé s'il y en a un, sinon le dernier montré.
                        detail: root.preview.bandLabel || Live.bandSourceLabel
                        idle: qsTr("Aucun bandeau préparé")
                        reason: qsTr("Aucun bandeau encore : choisissez une diapositive (Piste 1) puis « Diapositive choisie en bandeau »")
                    }
                    OverlayCard {
                        overlayId: "defilant"
                        name: qsTr("Bande défilante")
                        available: (Live.ticker.messages || []).length > 0
                        detail: qsTr("%n message(s) en boucle", "", (Live.ticker.messages || []).length)
                        idle: qsTr("Aucun message")
                        reason: qsTr("Aucun message : Bibliothèque › Annonces › « Bande défilante… »")
                    }
                    OverlayCard {
                        overlayId: "annonces"
                        name: qsTr("Annonces")
                        available: Live.announcementCount > 0
                        detail: qsTr("%n annonce(s) en boucle", "", Live.announcementCount)
                        idle: qsTr("Aucune annonce")
                        reason: qsTr("Aucune annonce dans le déroulé")
                    }
                    OverlayCard {
                        overlayId: "pip"
                        name: qsTr("Incrustation (PiP)")
                        available: root.overlayKnown(root.onAir, "pip") || root.overlayKnown(root.preview, "pip")
                        // Le nom du média choisi s'écrit en entier dans le détail ; la liste ne montre qu'un libellé court.
                        detail: root.pipChoices.find(choice => choice.id === root.pipMediaId)?.name ?? ""
                        idle: qsTr("Aucun média choisi")
                        reason: qsTr("Choisissez d'abord une image ou une vidéo dans « Média… »")
                        chooser: Component {
                          ColumnLayout {
                            spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                LComboBox {
                                    objectName: "pipChooser"
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: implicitWidth
                                    implicitHeight: 24
                                    popup.width: Math.max(width, 280)
                                    font.pixelSize: Theme.fontSmall
                                    model: root.pipChoices
                                    textRole: "name"
                                    currentIndex: root.pipChoices.findIndex(choice => choice.id === root.pipMediaId || choice.id === root.pipShown.cameraId)
                                    displayText: qsTr("Média…")
                                    enabled: Live.serviceOpen && root.pipChoices.length > 0
                                    disabledReason: !Live.serviceOpen ? qsTr("Ouvrez ou créez d'abord un service")
                                                                      : qsTr("Aucune image ni vidéo dans la bibliothèque (onglet Médias)")
                                    onActivated: (index) => {
                                        const choice = root.pipChoices[index]
                                        root.send({ track: "overlay", kind: "pip", on: true,
                                                    params: choice.kind === "camera" ? { source: { kind: "camera", deviceId: choice.id }, rect: root.pipRect }
                                                                                     : { mediaId: choice.id, rect: root.pipRect } })
                                    }
                                }
                                LButton {
                                    objectName: "pipFrameButton"
                                    text: qsTr("Cadre…")
                                    implicitHeight: 24
                                    font.pixelSize: Theme.fontSmall
                                    enabled: Live.serviceOpen && root.pipMediaId.length > 0
                                    disabledReason: qsTr("Choisissez d'abord une image ou une vidéo dans la liste")
                                    hint: qsTr("Coin et taille de l'incrustation")
                                    onClicked: pipFramePopup.opened ? pipFramePopup.close() : pipFramePopup.open()
                                }
                            }
                            // Le son : son état en clair, et le bouton qui l'active ou le coupe.
                            RowLayout {
                                Layout.fillWidth: true
                                visible: root.pipAudioText.length > 0
                                spacing: 4
                                FullText {
                                    objectName: "pipAudioLine"
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    maximumLineCount: 2
                                    text: root.pipAudioText
                                    fullText: Live.pipAudio && Live.pipAudioHold.length > 0 ? Live.pipAudioHold : root.pipAudioText
                                    color: root.pipAudibleNow ? Theme.live : Theme.textDim
                                    font.pixelSize: Theme.fontSmall
                                    font.weight: root.pipAudibleNow ? Font.DemiBold : Font.Normal
                                }
                                LButton {
                                    objectName: "pipAudioToggle"
                                    Layout.minimumWidth: implicitWidth
                                    text: qsTr("Son")
                                    implicitHeight: 24
                                    font.pixelSize: Theme.fontSmall
                                    active: Live.pipAudio && root.pipIsVideo
                                    accent: Theme.live
                                    enabled: Live.serviceOpen && root.pipAudioReason.length === 0
                                    disabledReason: !Live.serviceOpen ? qsTr("Ouvrez ou créez d'abord un service") : root.pipAudioReason
                                    hint: Live.pipAudio ? qsTr("Couper le son de l'incrustation (l'image reste)")
                                                        : qsTr("Activer le son de l'incrustation : il part avec elle quand elle est à l'antenne, jamais depuis PREVIEW. Le volume se règle dans « Cadre… »")
                                    onClicked: Live.setPipAudio(!Live.pipAudio)
                                }
                            }
                          }
                        }
                    }
            }

            // --- Piste 1 : la base ------------------------------------------------------------------------
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                TrackLabel {
                    Layout.alignment: Qt.AlignVCenter
                    text: qsTr("PISTE 1 — BASE, un élément à la fois")
                }
                LButton {
                    objectName: "bandFromSelection"
                    Layout.minimumWidth: implicitWidth
                    text: qsTr("Diapositive choisie en bandeau")
                    implicitHeight: 24
                    font.pixelSize: Theme.fontSmall
                    enabled: Live.serviceOpen && Live.selectedItem >= 0 && Live.selectedSlide >= 0 && !root.sectionChosen
                    disabledReason: qsTr("Choisissez d'abord une diapositive dans la Piste 1")
                    hint: RegieView.regieClickLive ? qsTr("La diapositive choisie passe en bandeau à l'antenne, par-dessus la base")
                                                   : qsTr("La diapositive choisie se prépare en bandeau dans PREVIEW (Piste 2)")
                    onClicked: root.send({ track: "overlay", kind: "band", on: true,
                                           params: { item: Live.selectedItem, slide: Live.selectedSlide } })
                }
            }

            // Les sources de la base : caméras du poste, téléphones (et l'accès à demander à macOS tant qu'il n'est pas
            // donné). Grille fluide : autant de colonnes que la largeur en permet, aucun titre coupé.
            GridLayout {
                id: sources
                objectName: "regieSources"
                Layout.fillWidth: true
                columns: root.gridColumns(root.trackWidth, root.cameras.length + 2 + (root.cameras.length > 0 && Sources.cameraPermission !== "granted" ? 1 : 0), root.minSource)
                columnSpacing: 6
                rowSpacing: 6

                Rectangle {
                    objectName: "regieCameraPermission"
                    visible: root.cameras.length > 0 && Sources.cameraPermission !== "granted"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumWidth: root.minSource
                    implicitWidth: root.minSource
                    implicitHeight: permissionColumn.implicitHeight + 12
                    radius: Theme.radius
                    color: Theme.panelAlt
                    border.width: 1
                    border.color: Theme.border
                    ColumnLayout {
                        id: permissionColumn
                        anchors.fill: parent
                        anchors.margins: 6
                        spacing: 4
                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: qsTr("Caméras : %n proposée(s) par le poste", "", root.cameras.length)
                            color: Theme.text
                            font.pixelSize: Theme.fontSmall
                            font.weight: Font.DemiBold
                        }
                        Item { Layout.fillHeight: true }
                        LButton {
                            objectName: "cameraPermissionButton"
                            Layout.fillWidth: true
                            text: qsTr("Autoriser les caméras")
                            implicitHeight: 24
                            font.pixelSize: Theme.fontSmall
                            enabled: Sources.cameraPermission === "undetermined"
                            disabledReason: root.cameraRefusal
                            hint: qsTr("macOS demande votre accord. Lyne montre les images sur les sorties, sans les enregistrer ni les envoyer ailleurs")
                            onClicked: Sources.requestCameraPermission()
                        }
                    }
                }

                Rectangle {
                    objectName: "regiePhoneCard"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumWidth: root.minSource
                    implicitWidth: root.minSource
                    implicitHeight: phoneColumn.implicitHeight + 12
                    radius: Theme.radius
                    color: Theme.panelAlt
                    border.width: 1
                    border.color: Theme.border
                    ColumnLayout {
                        id: phoneColumn
                        anchors.fill: parent
                        anchors.margins: 6
                        spacing: 4
                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: qsTr("Téléphone (SRT, même Wi-Fi)")
                            color: Theme.text
                            font.pixelSize: Theme.fontSmall
                            font.weight: Font.DemiBold
                        }
                        Item { Layout.fillHeight: true }
                        LButton {
                            objectName: "addPhoneSource"
                            Layout.fillWidth: true
                            text: Sources.networkSources.length > 0 ? qsTr("Téléphones…") : qsTr("Ajouter un téléphone…")
                            implicitHeight: 24
                            font.pixelSize: Theme.fontSmall
                            enabled: Sources.srtAvailable
                            disabledReason: qsTr("La réception SRT n'est pas dans cette construction de Lyne (tools/build-media-deps.sh)")
                            hint: qsTr("Un téléphone sur le même réseau envoie sa caméra ou son écran en SRT (appli comme Larix Broadcaster)")
                            onClicked: {
                                phonePassphrase.text = Sources.generatePassphrase()
                                phoneMessage.text = ""
                                phonePopup.open()
                            }
                        }
                    }
                }

                Rectangle {
                    objectName: "regieLyneCard"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumWidth: root.minSource
                    implicitWidth: root.minSource
                    implicitHeight: lyneColumn.implicitHeight + 12
                    radius: Theme.radius
                    color: Theme.panelAlt
                    border.width: 1
                    border.color: Theme.border
                    ColumnLayout {
                        id: lyneColumn
                        anchors.fill: parent
                        anchors.margins: 6
                        spacing: 4
                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: Broadcast.phones.length > 0 ? qsTr("Lyne Broadcast : %n téléphone(s)", "", Broadcast.phones.length)
                                                              : qsTr("Lyne Broadcast (appli Lyne)")
                            color: Theme.text
                            font.pixelSize: Theme.fontSmall
                            font.weight: Font.DemiBold
                        }
                        Item { Layout.fillHeight: true }
                        LButton {
                            objectName: "addLynePhone"
                            Layout.fillWidth: true
                            text: Broadcast.phones.length > 0 ? qsTr("Téléphones Lyne…") : qsTr("Appairer par QR…")
                            implicitHeight: 24
                            font.pixelSize: Theme.fontSmall
                            hint: qsTr("Un téléphone avec l'application Lyne Broadcast s'appaire en scannant un QR : tally et état ici")
                            onClicked: {
                                lyneLabel.text = qsTr("Caméra %1").arg(Broadcast.phones.length + 1)
                                lynePopup.open()
                            }
                        }
                    }
                }

                Repeater {
                    model: root.cameras
                    Rectangle {
                        id: cameraCard
                        required property var modelData
                        required property int index
                        // Un téléphone (SRT) : son état de réception ; une caméra : l'autorisation de macOS.
                        readonly property var network: {
                            Sources.revision
                            if (modelData.network !== true)
                                return null
                            if (modelData.kind === "broadcast")   // téléphone Lyne Broadcast, relu à la passerelle
                                return Object.assign({ name: modelData.name }, Sources.stateOf(modelData.source))
                            return Sources.networkSources.find(n => n.id === modelData.id) || null
                        }
                        readonly property string refusal: network ? (network.visible ? "" : qsTr("« %1 » n'envoie rien pour l'instant : %2").arg(network.name).arg(network.label))
                                                                  : root.cameraRefusal
                        readonly property bool onAir: (Live.cameraBase.cameraId || "") === modelData.id
                        readonly property bool prepared: !onAir && (root.preview.baseSource || {}).cameraId === modelData.id
                        readonly property bool usable: Live.serviceOpen && (network ? network.visible : Sources.cameraPermission === "granted")

                        objectName: "regieCamera-" + index
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumWidth: root.minSource
                        implicitWidth: root.minSource
                        implicitHeight: cameraColumn.implicitHeight + 12
                        radius: Theme.radius
                        color: Theme.panelAlt
                        border.width: onAir || prepared ? 2 : 1
                        border.color: onAir ? Theme.live : (prepared ? Theme.preview : Theme.border)
                        ColumnLayout {
                            id: cameraColumn
                            anchors.fill: parent
                            anchors.margins: 6
                            spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                Text {
                                    Layout.fillWidth: true
                                    Layout.alignment: Qt.AlignTop
                                    wrapMode: Text.WordWrap
                                    text: cameraCard.modelData.name
                                    color: Theme.text
                                    font.pixelSize: Theme.fontSmall
                                    font.weight: Font.DemiBold
                                }
                                Text {
                                    Layout.alignment: Qt.AlignTop
                                    text: cameraCard.onAir ? qsTr("PROGRAMME") : (cameraCard.prepared ? qsTr("PREVIEW")
                                          : (cameraCard.network ? root.networkChip(cameraCard.network.state) : qsTr("CAMÉRA")))
                                    color: cameraCard.onAir ? Theme.live : (cameraCard.prepared ? Theme.preview
                                           : (cameraCard.network && cameraCard.network.state === "live" ? Theme.ok : Theme.textDim))
                                    font.pixelSize: Theme.fontSmall
                                    font.weight: Font.DemiBold
                                }
                            }
                            Item { Layout.fillHeight: true }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                LButton {
                                    objectName: "regieCameraPreview-" + cameraCard.index
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: implicitWidth
                                    text: qsTr("Aperçu")
                                    implicitHeight: 24
                                    font.pixelSize: Theme.fontSmall
                                    accent: Theme.preview
                                    enabled: cameraCard.usable
                                    disabledReason: !Live.serviceOpen ? qsTr("Ouvrez ou créez d'abord un service") : cameraCard.refusal
                                    hint: qsTr("La caméra se prépare en base dans PREVIEW (l'antenne ne bouge pas)")
                                    onClicked: Live.sendToPreview({ track: "base", kind: "camera", deviceId: cameraCard.modelData.id })
                                }
                                LButton {
                                    objectName: "regieCameraLive-" + cameraCard.index
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: implicitWidth
                                    text: qsTr("Direct")
                                    implicitHeight: 24
                                    font.pixelSize: Theme.fontSmall
                                    accent: Theme.live
                                    enabled: cameraCard.usable
                                    disabledReason: !Live.serviceOpen ? qsTr("Ouvrez ou créez d'abord un service") : cameraCard.refusal
                                    hint: qsTr("La caméra passe en base à l'antenne tout de suite : elle remplace la diapositive, ce qui passe par-dessus reste")
                                    onClicked: Live.sendDirectToLive({ track: "base", kind: "camera", deviceId: cameraCard.modelData.id })
                                }
                                LButton {
                                    objectName: "regieCameraPip-" + cameraCard.index
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: implicitWidth
                                    text: qsTr("PiP")
                                    implicitHeight: 24
                                    font.pixelSize: Theme.fontSmall
                                    active: (root.pipShown.cameraId || "") === cameraCard.modelData.id
                                    enabled: cameraCard.usable
                                    disabledReason: !Live.serviceOpen ? qsTr("Ouvrez ou créez d'abord un service") : cameraCard.refusal
                                    hint: RegieView.regieClickLive
                                          ? qsTr("La caméra s'incruste à l'antenne tout de suite, par-dessus la base et sous le texte")
                                          : qsTr("La caméra se prépare en incrustation dans PREVIEW, par-dessus la base et sous le texte")
                                    onClicked: root.send({ track: "overlay", kind: "pip", on: true,
                                                           params: { source: { kind: "camera", deviceId: cameraCard.modelData.id }, rect: root.pipRect } })
                                }
                            }
                        }
                    }
                }
            }

            // Le déroulé : un carrousel ; ◀ et ▶ le font défiler (la molette et le glisser aussi).
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                LButton {
                    objectName: "regieTrack1Back"
                    Layout.fillHeight: true
                    text: "◀"
                    font.pixelSize: Theme.fontSmall
                    enabled: !items.atXBeginning
                    disabledReason: qsTr("Début du déroulé")
                    hint: qsTr("Faire défiler le déroulé vers la gauche")
                    onClicked: root.scrollTrack(items, -1)
                }
                ListView {
                    id: items
                    objectName: "regieTrack1"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 84
                    orientation: ListView.Horizontal
                    spacing: 6
                    clip: true
                    model: Live.rundown
                    boundsBehavior: Flickable.StopAtBounds

                    delegate: Rectangle {
                        id: itemCard
                        required property int index
                        required property string title
                        required property string kind
                        required property string kindLabel
                        required property int slideCount
                        required property bool live
                        required property bool next
                        required property bool selected
                        readonly property bool section: kind === "section"

                        objectName: "regieItem-" + index
                        // À la largeur de son titre (entre root.minCard et 280) ; au-delà, le titre passe sur plusieurs lignes.
                        width: Math.min(280, Math.max(section ? 120 : root.minCard, sectionMetrics.width + (live || next ? 90 : 24)))
                        height: items.height
                        radius: Theme.radius
                        color: selected ? Qt.rgba(0.24, 0.55, 0.99, 0.16) : Theme.panelAlt
                        border.width: live || next ? 2 : 1
                        border.color: live ? Theme.live : (next ? Theme.preview : (selected ? Theme.selection : Theme.border))

                        TextMetrics {
                            id: sectionMetrics
                            text: itemCard.section ? itemCard.title.toUpperCase() : itemCard.title
                            font.pixelSize: Theme.fontSmall
                            font.weight: Font.DemiBold
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: Live.selectItem(itemCard.index)
                        }
                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 6
                            spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                FullText {
                                    Layout.fillWidth: true
                                    Layout.alignment: Qt.AlignTop
                                    wrapMode: Text.WordWrap
                                    maximumLineCount: 3
                                    text: itemCard.section ? itemCard.title.toUpperCase() : itemCard.title
                                    color: itemCard.section ? Theme.textDim : Theme.text
                                    font.pixelSize: Theme.fontSmall
                                    font.weight: Font.DemiBold
                                }
                                Text {
                                    Layout.alignment: Qt.AlignTop
                                    visible: !itemCard.section && (itemCard.live || itemCard.next)
                                    text: itemCard.live ? qsTr("PROGRAMME") : qsTr("PREVIEW")
                                    color: itemCard.live ? Theme.live : Theme.preview
                                    font.pixelSize: Theme.fontSmall
                                    font.weight: Font.DemiBold
                                }
                            }
                            FullText {
                                Layout.fillWidth: true
                                visible: itemCard.section
                                text: qsTr("Section")
                                color: Theme.textDim
                                font.pixelSize: Theme.fontSmall
                            }
                            Item { Layout.fillHeight: true }
                            RowLayout {
                                Layout.fillWidth: true
                                visible: !itemCard.section
                                spacing: 4
                                LButton {
                                    objectName: "regieItemPreview-" + itemCard.index
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: implicitWidth
                                    text: qsTr("Aperçu")
                                    implicitHeight: 24
                                    font.pixelSize: Theme.fontSmall
                                    accent: Theme.preview
                                    enabled: itemCard.slideCount > 0
                                    disabledReason: qsTr("Cet élément n'a pas de diapositive")
                                    hint: qsTr("%1 · %n diapo(s). Sa première diapositive se prépare dans PREVIEW (l'antenne ne bouge pas)", "", itemCard.slideCount).arg(itemCard.kindLabel)
                                    onClicked: {
                                        Live.selectItem(itemCard.index)
                                        Live.sendToPreview({ track: "base", item: itemCard.index, slide: 0 })
                                    }
                                }
                                LButton {
                                    objectName: "regieItemLive-" + itemCard.index
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: implicitWidth
                                    text: qsTr("Direct")
                                    implicitHeight: 24
                                    font.pixelSize: Theme.fontSmall
                                    accent: Theme.live
                                    enabled: itemCard.slideCount > 0
                                    disabledReason: qsTr("Cet élément n'a pas de diapositive")
                                    hint: qsTr("%1 · %n diapo(s). Sa première diapositive passe à l'antenne tout de suite (PREVIEW ne bouge pas)", "", itemCard.slideCount).arg(itemCard.kindLabel)
                                    onClicked: {
                                        Live.selectItem(itemCard.index)
                                        Live.sendDirectToLive({ track: "base", item: itemCard.index, slide: 0 })
                                    }
                                }
                            }
                        }
                    }
                }
                LButton {
                    objectName: "regieTrack1Next"
                    Layout.fillHeight: true
                    text: "▶"
                    font.pixelSize: Theme.fontSmall
                    enabled: !items.atXEnd
                    disabledReason: qsTr("Fin du déroulé")
                    hint: qsTr("Faire défiler le déroulé vers la droite")
                    onClicked: root.scrollTrack(items, 1)
                }
            }

            // Les diapositives de l'élément choisi : un clic prépare (ou envoie, si « Clic = direct »), un double-clic envoie.
            ListView {
                id: slides
                objectName: "regieSlides"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 84
                orientation: ListView.Horizontal
                spacing: 8
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: root.sectionChosen ? null : Live.slides

                delegate: Item {
                    id: slideCell
                    required property int index
                    required property string label
                    required property var slide
                    required property bool live
                    required property bool next
                    required property bool selected

                    objectName: "regieSlide-" + index
                    width: Math.max(110, (slides.height - 20) * 16 / 9)
                    height: slides.height

                    Rectangle {
                        id: frame
                        width: parent.width
                        height: parent.width * 9 / 16
                        color: "black"
                        border.width: slideCell.live || slideCell.next || slideCell.selected ? 2 : 1
                        border.color: slideCell.live ? Theme.live : (slideCell.next ? Theme.preview
                                                                                    : (slideCell.selected ? Theme.selection : Theme.border))
                        SlideView {
                            anchors.fill: parent
                            anchors.margins: 2
                            slide: slideCell.slide
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                Live.selectSlide(Live.selectedItem, slideCell.index)
                                root.send({ track: "base", item: Live.selectedItem, slide: slideCell.index })
                            }
                            onDoubleClicked: Live.sendDirectToLive({ track: "base", item: Live.selectedItem, slide: slideCell.index })
                        }
                    }
                    FullText {
                        anchors.top: frame.bottom
                        anchors.topMargin: 2
                        width: parent.width
                        text: (slideCell.live ? qsTr("PROGRAMME · ") : (slideCell.next ? qsTr("PREVIEW · ") : "")) + slideCell.label
                        color: slideCell.live ? Theme.live : (slideCell.next ? Theme.preview : Theme.textDim)
                        font.pixelSize: Theme.fontSmall
                    }
                }

                Text {
                    anchors.centerIn: parent
                    visible: slides.count === 0
                    width: parent.width - 20
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    text: !Live.serviceOpen ? qsTr("Aucun service ouvert.")
                                            : (root.sectionChosen ? qsTr("Une section n'a pas de diapositive.")
                                                                  : qsTr("Choisissez un élément de la Piste 1 pour voir ses diapositives."))
                    color: Theme.textDim
                    font.pixelSize: Theme.fontSmall
                }
            }
        }
    }
}
