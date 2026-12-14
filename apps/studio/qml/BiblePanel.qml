import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Espace Bible de la régie. Un seul champ : une référence (« Jean 3:16-18 »,
// « jn 3 16 », « John 3:16-4:2 ») est lue aussitôt ; tout autre texte est
// cherché par mots dans les traductions installées, sans jamais bloquer le
// direct. On parcourt aussi livre → chapitre → verset, on compare les
// traductions, on voit les diapositives telles qu'elles seront, puis on ajoute
// au déroulé ou on envoie à l'antenne en un geste. Lyne ne fournit aucun texte
// biblique : seules les traductions importées par l'organisation sont lues.
Panel {
    id: root

    title: qsTr("Bible")
    subtitle: Bible.translation.name ? qsTr("%1 · %2").arg(Bible.translation.abbreviation).arg(Bible.translation.rightsLabel) : ""
    accent: "#c59bff"

    signal workspaceRequested(string name)

    property string view: "read"        // read, browse, history, favorites
    property int browseBook: 0
    property int browseChapter: 0
    property string report: ""
    property bool reportFailed: false

    readonly property bool hasTranslation: Studio.translations.count > 0
    readonly property bool isPassage: Bible.mode === "passage"
    readonly property var passage: Bible.passage
    readonly property string noPassageReason: !root.hasTranslation ? qsTr("Importez d'abord une traduction (onglet Bible de la bibliothèque)")
                                                                   : qsTr("Saisissez d'abord une référence, par exemple « Jean 3:16-18 »")

    function focusField() {
        root.view = "read"
        queryField.forceActiveFocus()
        queryField.selectAll()
    }

    function tell(result) {
        root.report = result.message || ""
        root.reportFailed = result.ok !== true
        reportTimer.restart()
    }

    function openReference(reference) {
        Bible.query = reference
        root.view = "read"
    }

    Timer {
        id: reportTimer
        interval: 7000
        onTriggered: root.report = ""
    }

    tools: WorkspaceSwitch {
        current: "bible"
        onChosen: (name) => root.workspaceRequested(name)
    }

    component Note: Text {
        Layout.fillWidth: true
        color: Theme.textDim
        font.pixelSize: Theme.fontSmall
        wrapMode: Text.WordWrap
    }

    // Une ligne de verset : son numéro, son texte ; estompée quand elle n'est que le contexte.
    // Un verset de la lecture. Un clic l'envoie à l'antenne (« Clic = direct »), ou l'ouvre seul pour préparer.
    // Le verset à l'antenne est surligné de la couleur du programme.
    component VerseLine: Item {
        id: line
        property var verseData: ({})
        property bool context: false
        property bool withChapter: false
        readonly property var onAir: Bible.liveVerses
        readonly property bool isLive: onAir.chapter !== undefined
            && (verseData.chapter * 1000 + verseData.verse) >= (onAir.chapter * 1000 + onAir.verse)
            && (verseData.chapter * 1000 + verseData.verse) <= (onAir.toChapter * 1000 + onAir.toVerse)

        objectName: "bibleVerse-" + verseData.chapter + "-" + verseData.verse
        implicitHeight: verseRow.implicitHeight + 4
        opacity: context && !isLive ? 0.5 : 1

        Rectangle {
            anchors.fill: parent
            anchors.leftMargin: -4
            anchors.rightMargin: -4
            radius: 4
            color: line.isLive ? Qt.rgba(Theme.tone(Air.programTone).r, Theme.tone(Air.programTone).g, Theme.tone(Air.programTone).b, 0.22)
                               : (verseHover.hovered ? Qt.rgba(1, 1, 1, 0.06) : "transparent")
            border.width: line.isLive ? 1 : 0
            border.color: Theme.tone(Air.programTone)
        }

        Row {
            id: verseRow
            y: 2
            width: parent.width
            spacing: 8

            Text {
                width: 44
                horizontalAlignment: Text.AlignRight
                text: (line.withChapter ? line.verseData.chapter + ":" : "") + line.verseData.verse
                color: "#c59bff"
                font.pixelSize: Theme.fontSmall
                font.family: Theme.mono
                topPadding: 2
            }

            Text {
                width: parent.width - 52
                text: line.verseData.text || ""
                color: Theme.text
                font.pixelSize: Theme.fontBase
                wrapMode: Text.WordWrap
                textFormat: Text.PlainText
                lineHeight: 1.2
            }
        }

        HoverHandler {
            id: verseHover
            cursorShape: Qt.PointingHandCursor
        }
        TapHandler {
            onTapped: {
                if (RegieView.bibleClickLive)
                    root.tell(Bible.sendVerseLive(line.verseData.chapter, line.verseData.verse))
                else
                    root.openReference(Bible.referenceOf(Bible.passage.book || 0, line.verseData.chapter, line.verseData.verse, line.verseData.verse))
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 6

        // --- La demande ------------------------------------------------------------------
        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            LComboBox {
                id: translationBox
                objectName: "bibleTranslationBox"
                Layout.preferredWidth: 170
                textRole: "name"
                valueRole: "translationId"
                model: Studio.translations
                enabled: root.hasTranslation
                disabledReason: qsTr("Aucune traduction installée : importez-en une depuis l'onglet Bible de la bibliothèque")
                displayText: root.hasTranslation ? currentText : qsTr("Aucune traduction")
                onActivated: Bible.translationId = currentValue

                readonly property string wanted: Bible.translationId
                function align() { currentIndex = indexOfValue(wanted) }
                onWantedChanged: align()
                onCountChanged: align()
                Component.onCompleted: align()
            }

            LField {
                id: queryField
                objectName: "bibleField"
                Layout.fillWidth: true
                enabled: root.hasTranslation
                placeholderText: root.hasTranslation ? qsTr("Référence (Jean 3:16-18, jn 3 16, John 3:16) ou mots à chercher")
                                                     : qsTr("Aucune traduction installée")
                text: Bible.query
                onTextEdited: {
                    Bible.query = text
                    root.view = "read"
                }
                // Entrée : ajouter au déroulé (ou ouvrir le premier résultat) ; avec Maj : envoyer à l'antenne.
                Keys.onReturnPressed: (event) => {
                    if (Bible.mode === "search" && Bible.results.length > 0)
                        root.openReference(Bible.results[0].reference)
                    else if (root.isPassage)
                        root.tell((event.modifiers & Qt.ShiftModifier) ? Bible.sendLive() : Bible.addToRundown())
                }
            }

            LButton {
                text: "✕"
                implicitWidth: 30
                hint: qsTr("Effacer la demande")
                enabled: Bible.query.length > 0
                disabledReason: qsTr("Le champ est déjà vide")
                onClicked: {
                    Bible.query = ""
                    root.focusField()
                }
            }
        }

        // --- Vues ----------------------------------------------------------------------------
        Flow {
            id: viewsFlow
            Layout.fillWidth: true
            spacing: 6

            Repeater {
                model: [
                    { name: "read", label: qsTr("Lecture") },
                    { name: "browse", label: qsTr("Parcourir") },
                    { name: "history", label: qsTr("Historique (%1)").arg(Bible.history.length) },
                    { name: "favorites", label: qsTr("Favoris (%1)").arg(Bible.favorites.length) }
                ]

                LButton {
                    required property var modelData
                    objectName: "bibleView-" + modelData.name
                    text: modelData.label
                    implicitHeight: 26
                    leftPadding: 9
                    rightPadding: 9
                    font.pixelSize: Theme.fontSmall
                    active: root.view === modelData.name
                    onClicked: root.view = modelData.name
                }
            }

            LButton {
                id: compareButton
                objectName: "bibleCompareButton"
                text: Bible.compareIds.length > 0 ? qsTr("Comparer (%1)").arg(Bible.compareIds.length) : qsTr("Comparer")
                implicitHeight: 26
                leftPadding: 9
                rightPadding: 9
                font.pixelSize: Theme.fontSmall
                hint: qsTr("Afficher le même passage dans une autre traduction installée, côte à côte")
                active: Bible.compareIds.length > 0
                enabled: Studio.translations.count > 1
                disabledReason: qsTr("Il faut au moins deux traductions installées pour comparer")
                onClicked: comparePopup.opened ? comparePopup.close() : comparePopup.open()

                Popup {
                    id: comparePopup
                    y: parent.height + 4
                    padding: 8
                    background: Rectangle { color: Theme.panelAlt; radius: Theme.radius; border.width: 1; border.color: Theme.border }

                    Column {
                        spacing: 4

                        Repeater {
                            model: Studio.translations

                            LCheck {
                                required property string translationId
                                required property string name
                                visible: translationId !== Bible.translationId
                                text: name
                                checked: Bible.compareIds.indexOf(translationId) >= 0
                                onToggled: Bible.toggleCompare(translationId)
                            }
                        }
                    }
                }
            }

            LButton {
                objectName: "bibleClickLiveButton"
                text: qsTr("Clic = direct")
                implicitHeight: 26
                leftPadding: 9
                rightPadding: 9
                font.pixelSize: Theme.fontSmall
                active: RegieView.bibleClickLive
                accent: Theme.live
                hint: RegieView.bibleClickLive
                      ? qsTr("Un clic sur un verset l'envoie à l'antenne (le passage va au déroulé au premier clic). Cliquer ici pour préparer sans rien envoyer")
                      : qsTr("Un clic sur un verset l'ouvre seul, sans rien envoyer. Cliquer ici pour qu'un clic envoie le verset à l'antenne")
                onClicked: RegieView.bibleClickLive = !RegieView.bibleClickLive
            }

            // Où vont les versets : plein écran (ils deviennent la base) ou en bandeau, par-dessus la base qui reste.
            LButton {
                objectName: "bibleTargetButton"
                text: Bible.liveTarget === "band" ? qsTr("En bandeau") : qsTr("Plein écran")
                implicitHeight: 26
                leftPadding: 9
                rightPadding: 9
                font.pixelSize: Theme.fontSmall
                active: Bible.liveTarget === "band"
                accent: Theme.live
                hint: Bible.liveTarget === "band"
                      ? qsTr("Les versets passent en bandeau, par-dessus ce qui est à l'antenne (caméra, vidéo, fond), qui reste. Cliquer pour les envoyer en plein écran")
                      : qsTr("Les versets passent en plein écran et remplacent ce qui est à l'antenne. Cliquer pour les envoyer en bandeau, par-dessus")
                onClicked: Bible.liveTarget = Bible.liveTarget === "band" ? "full" : "band"
            }

            LButton {
                id: layoutButton
                objectName: "bibleLayoutButton"
                text: qsTr("Mise en page")
                implicitHeight: 26
                leftPadding: 9
                rightPadding: 9
                font.pixelSize: Theme.fontSmall
                hint: qsTr("Ce que montre chaque diapositive : numéros, référence, versets par diapositive…")
                onClicked: layoutPopup.opened ? layoutPopup.close() : layoutPopup.open()

                Popup {
                    id: layoutPopup
                    y: parent.height + 4
                    padding: 10
                    background: Rectangle { color: Theme.panelAlt; radius: Theme.radius; border.width: 1; border.color: Theme.border }

                    Column {
                        spacing: 6

                        LCheck {
                            objectName: "bibleNumbersBox"
                            text: qsTr("Numéros des versets")
                            checked: Bible.options.verseNumbers === true
                            onToggled: Bible.setOption("verseNumbers", checked)
                        }
                        LCheck {
                            text: qsTr("Référence en légende")
                            checked: Bible.options.showReference === true
                            onToggled: Bible.setOption("showReference", checked)
                        }
                        LCheck {
                            text: qsTr("Sigle de la traduction après la référence")
                            enabled: Bible.options.showReference === true
                            disabledReason: qsTr("Le sigle suit la référence : affichez d'abord la référence")
                            checked: Bible.options.showAbbreviation === true
                            onToggled: Bible.setOption("showAbbreviation", checked)
                        }
                        LCheck {
                            text: qsTr("Un verset par ligne")
                            checked: Bible.options.verseLineBreaks === true
                            onToggled: Bible.setOption("verseLineBreaks", checked)
                        }

                        Row {
                            spacing: 6

                            Text {
                                height: 28
                                verticalAlignment: Text.AlignVCenter
                                text: qsTr("Versets par diapositive : %1").arg(Bible.options.versesPerSlide || 2)
                                color: Theme.text
                                font.pixelSize: Theme.fontBase
                            }
                            LButton {
                                objectName: "bibleFewerVersesButton"
                                text: "−"
                                implicitWidth: 28
                                implicitHeight: 28
                                hint: qsTr("Moins de versets par diapositive : texte plus gros")
                                enabled: (Bible.options.versesPerSlide || 2) > 1
                                disabledReason: qsTr("Déjà un seul verset par diapositive")
                                onClicked: Bible.setOption("versesPerSlide", Bible.options.versesPerSlide - 1)
                            }
                            LButton {
                                objectName: "bibleMoreVersesButton"
                                text: "+"
                                implicitWidth: 28
                                implicitHeight: 28
                                hint: qsTr("Davantage de versets par diapositive ; un passage trop long est tout de même découpé")
                                enabled: (Bible.options.versesPerSlide || 2) < 6
                                disabledReason: qsTr("Six versets par diapositive au plus")
                                onClicked: Bible.setOption("versesPerSlide", Bible.options.versesPerSlide + 1)
                            }
                        }

                        Row {
                            spacing: 6

                            Text {
                                height: 28
                                verticalAlignment: Text.AlignVCenter
                                text: qsTr("Thème")
                                color: Theme.text
                                font.pixelSize: Theme.fontBase
                            }
                            LComboBox {
                                objectName: "bibleThemeBox"
                                width: 210
                                textRole: "name"
                                valueRole: "themeId"
                                model: {
                                    const rows = [{ themeId: "", name: qsTr("Thème du service") }]
                                    for (let i = 0; i < Studio.themes.count; ++i) {
                                        const theme = Studio.themes.get(i)
                                        rows.push({ themeId: theme.themeId, name: theme.name })
                                    }
                                    return rows
                                }
                                readonly property string wanted: Bible.options.themeId || ""
                                onWantedChanged: currentIndex = Math.max(0, indexOfValue(wanted))
                                onModelChanged: currentIndex = Math.max(0, indexOfValue(wanted))
                                onActivated: Bible.setOption("themeId", currentValue)
                            }
                        }

                        Text {
                            width: 280
                            text: (Bible.editing.itemId ? qsTr("Ces réglages valent pour le passage repris seulement. ")
                                                        : qsTr("Ces réglages valent pour les prochains passages ajoutés. "))
                                  + qsTr("Chaque diapositive est remplie à la taille du texte du thème, sans jamais le réduire ; un verset trop long est découpé en fin de phrase.")
                            color: Theme.textDim
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.WordWrap
                        }
                    }
                }
            }

            LCheck {
                id: everywhereBox
                objectName: "bibleEverywhereBox"
                visible: Studio.translations.count > 1
                height: 26
                text: qsTr("Mots : toutes les traductions")
                font.pixelSize: Theme.fontSmall
                checked: Bible.searchEverywhere
                onToggled: Bible.searchEverywhere = checked
            }

            // La traduction lue : ses droits, sa source et ses conditions d'usage, telles que déclarées à l'import.
            // Elle prend la place qui reste au bout de la rangée, ou une rangée à elle si cette place est trop étroite.
            FullText {
                objectName: "bibleProvenance"
                readonly property Item lastCommand: everywhereBox.visible ? everywhereBox : layoutButton
                readonly property real room: viewsFlow.width - lastCommand.x - lastCommand.width - viewsFlow.spacing
                width: room >= 220 ? room : viewsFlow.width
                height: 26
                verticalAlignment: Text.AlignVCenter
                visible: root.hasTranslation && (Bible.translation.name || "").length > 0
                text: qsTr("Droits : %1 · source : %2 · conditions : %3")
                          .arg(Bible.translation.rightsLabel || "")
                          .arg((Bible.translation.source || "").length > 0 ? Bible.translation.source : qsTr("non renseignée"))
                          .arg((Bible.translation.license || "").length > 0 ? Bible.translation.license : qsTr("non renseignées"))
                color: Bible.translation.rightsStatus === "unknown" ? Theme.warn : Theme.textDim
                font.pixelSize: Theme.fontSmall
                elide: Text.ElideRight
            }
        }

        // --- Corps ----------------------------------------------------------------------------
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: ["read", "browse", "history", "favorites"].indexOf(root.view)

            // ===== Lecture : passage, livre, résultats de recherche =====
            Item {
                // Rien de demandé.
                ColumnLayout {
                    anchors.fill: parent
                    visible: Bible.mode === "empty"
                    spacing: 8

                    Note {
                        text: !root.hasTranslation
                              ? qsTr("Lyne ne fournit aucune traduction biblique. Importez, depuis l'onglet Bible de la bibliothèque, un fichier au format « lyne-bible » d'une traduction que votre organisation a le droit d'utiliser, en déclarant ce droit.")
                              : qsTr("Tapez une référence — en français ou en anglais, abrégée ou non : « Jean 3:16-18 », « jn 3 16 », « John 3:16-4:2 », « Ps 23 », « 1 Co 13:4-7, 13 » — ou des mots à chercher dans le texte. Un nom de livre seul l'ouvre pour le parcourir. Entrée ajoute au déroulé, Maj+Entrée envoie au programme.")
                    }

                    Note {
                        visible: Bible.error.length > 0
                        color: Theme.warn
                        text: Bible.error
                    }

                    Item { Layout.fillHeight: true }
                }

                // Référence comprise, mais absente de la traduction.
                Note {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    visible: Bible.mode === "error"
                    color: Theme.warn
                    font.pixelSize: Theme.fontBase
                    text: Bible.error
                }

                // Un livre : ses chapitres.
                ColumnLayout {
                    anchors.fill: parent
                    visible: Bible.mode === "book"
                    spacing: 8

                    Text {
                        text: qsTr("%1 — choisissez un chapitre").arg(root.passage.bookName || "")
                        color: Theme.text
                        font.pixelSize: Theme.fontBase
                        font.weight: Font.DemiBold
                    }

                    ChapterGrid {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        book: Bible.mode === "book" ? (root.passage.book || 0) : 0
                        onChosen: (chapter) => root.openReference(Bible.referenceOf(book, chapter))
                    }
                }

                // Un passage : son texte avec son contexte à gauche, les autres traductions côte à côte,
                // et à droite les diapositives telles qu'elles passeront à l'antenne.
                ColumnLayout {
                    anchors.fill: parent
                    visible: root.isPassage
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        FullText {
                            objectName: "bibleReference"
                            Layout.fillWidth: true
                            text: (root.passage.reference || "") + (root.passage.abbreviation ? "  ·  " + root.passage.abbreviation : "")
                            color: Theme.text
                            font.pixelSize: Theme.fontTitle
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                            // Une référence à plusieurs plages tient sur deux lignes avant d'être coupée.
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                        }

                        LButton {
                            objectName: "biblePreviousButton"
                            text: qsTr("◀ Précédent")
                            implicitHeight: 28
                            hint: qsTr("Les versets qui précèdent, en même nombre")
                            enabled: root.passage.hasPrevious === true
                            disabledReason: root.passage.canStep ? qsTr("Rien avant ce passage dans ce livre")
                                                                 : qsTr("Indisponible pour un passage en plusieurs morceaux")
                            onClicked: Bible.step(-1)
                        }
                        LButton {
                            objectName: "bibleNextButton"
                            text: qsTr("Suivant ▶")
                            implicitHeight: 28
                            hint: qsTr("Les versets qui suivent, en même nombre")
                            enabled: root.passage.hasNext === true
                            disabledReason: root.passage.canStep ? qsTr("Rien après ce passage dans ce livre")
                                                                 : qsTr("Indisponible pour un passage en plusieurs morceaux")
                            onClicked: Bible.step(1)
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 10

                        // Texte de la traduction choisie.
                        ScrollView {
                            id: readingScroll
                            objectName: "bibleReading"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.preferredWidth: 300
                            clip: true
                            contentWidth: availableWidth

                            Column {
                                width: readingScroll.availableWidth - 10
                                spacing: 6

                                Column {
                                    width: parent.width
                                    spacing: 6
                                    Repeater {
                                        model: root.passage.before || []
                                        VerseLine { required property var modelData; width: parent.width; verseData: modelData; context: true }
                                    }
                                }
                                Column {
                                    id: passageBlock
                                    width: parent.width
                                    spacing: 6
                                    Repeater {
                                        model: root.passage.verses || []
                                        VerseLine {
                                            required property var modelData
                                            width: parent.width
                                            verseData: modelData
                                            withChapter: (root.passage.verses || []).length > 0
                                                         && root.passage.verses[0].chapter !== root.passage.verses[root.passage.verses.length - 1].chapter
                                        }
                                    }
                                }
                                Column {
                                    width: parent.width
                                    spacing: 6
                                    Repeater {
                                        model: root.passage.after || []
                                        VerseLine { required property var modelData; width: parent.width; verseData: modelData; context: true }
                                    }
                                }
                            }

                            // Le passage vient en vue ; son contexte reste juste au-dessus, à portée de molette.
                            function showPassage() {
                                const flick = readingScroll.contentItem
                                flick.contentY = Math.max(0, Math.min(passageBlock.y - 24, flick.contentHeight - flick.height))
                            }
                            Connections {
                                target: Bible
                                function onResultChanged() { Qt.callLater(readingScroll.showPassage) }
                            }
                        }

                        // Les autres traductions, côte à côte.
                        Repeater {
                            model: Bible.comparison

                            Rectangle {
                                id: otherColumn
                                required property var modelData
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                Layout.preferredWidth: 260
                                color: Theme.field
                                radius: Theme.radius
                                border.width: 1
                                border.color: Theme.border

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    spacing: 6

                                    FullText {
                                        Layout.fillWidth: true
                                        text: otherColumn.modelData.abbreviation + " — " + otherColumn.modelData.name
                                        color: Theme.text
                                        font.pixelSize: Theme.fontSmall
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                    }

                                    Note {
                                        visible: otherColumn.modelData.missing
                                        color: Theme.warn
                                        text: qsTr("Ce passage ne figure pas dans cette traduction.")
                                    }

                                    ScrollView {
                                        id: otherScroll
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        clip: true
                                        contentWidth: availableWidth

                                        Column {
                                            width: otherScroll.availableWidth - 10
                                            spacing: 6

                                            Repeater {
                                                model: otherColumn.modelData.verses
                                                VerseLine { required property var modelData; width: parent.width; verseData: modelData }
                                            }
                                        }
                                    }

                                    LButton {
                                        Layout.fillWidth: true
                                        implicitHeight: 26
                                        font.pixelSize: Theme.fontSmall
                                        text: qsTr("Passer à cette traduction")
                                        hint: qsTr("La traduction choisie devient celle-ci ; le passage reste affiché")
                                        onClicked: Bible.translationId = otherColumn.modelData.translationId
                                    }
                                }
                            }
                        }

                        // Les diapositives, telles qu'elles passeront à l'antenne avec le thème du service.
                        ColumnLayout {
                            Layout.preferredWidth: 148
                            Layout.maximumWidth: 148
                            Layout.fillHeight: true
                            visible: root.width >= 430
                            spacing: 4

                            FullText {
                                Layout.fillWidth: true
                                text: qsTr("%n verset(s)", "", root.passage.verseCount || 0) + " · " + qsTr("%n diapositive(s)", "", Bible.previewSlides.length)
                                color: Theme.textDim
                                font.pixelSize: 10
                                elide: Text.ElideRight
                            }

                            FullText {
                                objectName: "bibleReadability"
                                Layout.fillWidth: true
                                text: Bible.readability.text || ""
                                color: (Bible.readability.overflowing || 0) > 0 ? Theme.warn : Theme.textDim
                                font.pixelSize: 10
                                wrapMode: Text.Wrap
                                maximumLineCount: 4
                                elide: Text.ElideRight
                            }

                            ListView {
                                id: previewStrip
                                objectName: "biblePreview"
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                spacing: 6
                                clip: true
                                model: root.isPassage ? Bible.previewSlides : []
                                ScrollBar.vertical: ScrollBar { }

                                delegate: Column {
                                    required property var modelData
                                    required property int index
                                    spacing: 2

                                    Rectangle {
                                        width: 136
                                        height: 76.5
                                        color: "black"
                                        border.width: 1
                                        border.color: Theme.border

                                        SlideView {
                                            anchors.fill: parent
                                            anchors.margins: 1
                                            slide: parent.parent.modelData.slide
                                            operatorView: true
                                        }
                                    }

                                    FullText {
                                        width: 136
                                        text: (parent.index + 1) + ". " + parent.modelData.label
                                        color: Theme.textDim
                                        font.pixelSize: 10
                                        elide: Text.ElideRight
                                    }
                                }
                            }
                        }
                    }
                }

                // Recherche par mots.
                ColumnLayout {
                    anchors.fill: parent
                    visible: Bible.mode === "search"
                    spacing: 6

                    Note {
                        objectName: "bibleSearchStatus"
                        text: Bible.searching ? qsTr("Recherche…")
                              : (Bible.resultTotal === 0
                                 ? qsTr("Aucun verset ne contient ces mots. Si c'était une référence : %1").arg(Bible.error)
                                 : (Bible.resultTotal > Bible.results.length
                                    ? qsTr("%1 versets trouvés ; les %2 premiers sont affichés. Ajoutez un mot pour resserrer.").arg(Bible.resultTotal).arg(Bible.results.length)
                                    : qsTr("%n verset(s) trouvé(s)", "", Bible.resultTotal))
                                   + qsTr(" · %1 ms").arg(Bible.searchMs))
                        color: !Bible.searching && Bible.resultTotal === 0 ? Theme.warn : Theme.textDim
                    }

                    ListView {
                        id: resultList
                        objectName: "bibleResults"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 5
                        model: Bible.results
                        ScrollBar.vertical: ScrollBar { }

                        delegate: Rectangle {
                            id: hit
                            required property var modelData
                            width: resultList.width - 10
                            height: hitColumn.implicitHeight + 12
                            radius: Theme.radius
                            color: hitHover.hovered ? Qt.lighter(Theme.panelAlt, 1.15) : Theme.panelAlt
                            border.width: 1
                            border.color: Theme.border

                            Column {
                                id: hitColumn
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.margins: 8
                                spacing: 2

                                Text {
                                    text: hit.modelData.reference + "  ·  " + hit.modelData.abbreviation
                                    color: "#c59bff"
                                    font.pixelSize: Theme.fontSmall
                                    font.weight: Font.DemiBold
                                }
                                Text {
                                    width: parent.width
                                    text: hit.modelData.rich
                                    textFormat: Text.StyledText
                                    color: Theme.text
                                    font.pixelSize: Theme.fontBase
                                    wrapMode: Text.WordWrap
                                }
                            }

                            HoverHandler { id: hitHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler {
                                onTapped: {
                                    Bible.translationId = hit.modelData.translationId
                                    root.openReference(hit.modelData.reference)
                                }
                            }
                        }
                    }
                }
            }

            // ===== Parcourir : livre → chapitre → verset =====
            RowLayout {
                spacing: 8

                ListView {
                    id: bookList
                    objectName: "bibleBooks"
                    Layout.preferredWidth: 150
                    Layout.fillHeight: true
                    clip: true
                    spacing: 2
                    model: Bible.books
                    ScrollBar.vertical: ScrollBar { }

                    delegate: LButton {
                        required property var modelData
                        width: bookList.width - 10
                        implicitHeight: 26
                        font.pixelSize: Theme.fontSmall
                        text: modelData.name
                        active: root.browseBook === modelData.number
                        accent: modelData.testament === "old" ? "#7c8aa5" : Theme.selection
                        onClicked: {
                            root.browseBook = modelData.number
                            root.browseChapter = 0
                        }
                    }

                    Note {
                        anchors.centerIn: parent
                        width: parent.width - 16
                        visible: bookList.count === 0
                        horizontalAlignment: Text.AlignHCenter
                        text: qsTr("Aucune traduction installée.")
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 6

                    Note {
                        visible: root.browseBook === 0
                        text: qsTr("Choisissez un livre, puis un chapitre, puis un verset. Seuls les livres et chapitres présents dans la traduction sont proposés.")
                    }

                    // Tous les chapitres tant qu'aucun n'est choisi ; ensuite la place va aux versets.
                    ChapterGrid {
                        id: browseChapters
                        Layout.fillWidth: true
                        Layout.fillHeight: root.browseChapter === 0
                        Layout.preferredHeight: 98
                        visible: root.browseBook > 0
                        book: root.browseBook
                        current: root.browseChapter
                        onChosen: (chapter) => root.browseChapter = chapter
                    }

                    ListView {
                        id: browseVerses
                        objectName: "bibleBrowseVerses"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: root.browseChapter > 0
                        clip: true
                        spacing: 3
                        model: root.browseChapter > 0 ? Bible.chapterVerses(root.browseBook, root.browseChapter) : []
                        ScrollBar.vertical: ScrollBar { }

                        header: LButton {
                            width: browseVerses.width - 10
                            implicitHeight: 26
                            font.pixelSize: Theme.fontSmall
                            text: qsTr("Ouvrir tout le chapitre : %1").arg(Bible.referenceOf(root.browseBook, root.browseChapter))
                            onClicked: root.openReference(Bible.referenceOf(root.browseBook, root.browseChapter))
                        }

                        delegate: Rectangle {
                            id: verseRow
                            required property var modelData
                            width: browseVerses.width - 10
                            height: verseRowLine.implicitHeight + 8
                            radius: 4
                            color: verseRowHover.hovered ? Theme.panelAlt : "transparent"

                            VerseLine {
                                id: verseRowLine
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                verseData: verseRow.modelData
                            }

                            HoverHandler { id: verseRowHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: root.openReference(verseRow.modelData.reference) }
                        }
                    }
                }
            }

            // ===== Historique =====
            ColumnLayout {
                spacing: 6

                RowLayout {
                    Layout.fillWidth: true

                    Note { text: qsTr("Les passages ajoutés au déroulé ou envoyés au programme depuis cet espace, du plus récent au plus ancien. Gardés sur ce poste.") }

                    LButton {
                        text: qsTr("Vider")
                        implicitHeight: 26
                        font.pixelSize: Theme.fontSmall
                        enabled: Bible.history.length > 0
                        disabledReason: qsTr("L'historique est déjà vide")
                        onClicked: Bible.clearHistory()
                    }
                }

                ListView {
                    id: historyList
                    objectName: "bibleHistory"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 3
                    model: Bible.history
                    ScrollBar.vertical: ScrollBar { }

                    delegate: LButton {
                        required property var modelData
                        width: historyList.width - 10
                        implicitHeight: 28
                        text: modelData.reference + "  ·  " + modelData.abbreviation
                        onClicked: {
                            Bible.translationId = modelData.translationId
                            root.openReference(modelData.reference)
                        }
                    }
                }
            }

            // ===== Favoris =====
            ColumnLayout {
                spacing: 6

                Note { text: qsTr("Les références que vous avez marquées d'une étoile. Un favori s'ouvre dans la traduction choisie. Gardés sur ce poste.") }

                ListView {
                    id: favoriteList
                    objectName: "bibleFavorites"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 3
                    model: Bible.favorites
                    ScrollBar.vertical: ScrollBar { }

                    delegate: RowLayout {
                        id: favoriteRow
                        required property var modelData
                        width: favoriteList.width - 10
                        spacing: 4

                        LButton {
                            Layout.fillWidth: true
                            implicitHeight: 28
                            text: favoriteRow.modelData.reference + (favoriteRow.modelData.excerpt ? "  —  " + favoriteRow.modelData.excerpt : "")
                            onClicked: root.openReference(favoriteRow.modelData.reference)
                        }
                        LButton {
                            text: "✕"
                            implicitWidth: 28
                            implicitHeight: 28
                            hint: qsTr("Retirer des favoris")
                            onClicked: Bible.removeFavorite(favoriteRow.modelData.reference)
                        }
                    }
                }
            }
        }

        // --- Ce qui vient d'être fait -----------------------------------------------------------
        Text {
            objectName: "bibleReport"
            Layout.fillWidth: true
            visible: root.report.length > 0
            text: root.report
            color: root.reportFailed ? Theme.warn : Theme.ok
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }

        // --- Reprise d'un passage du déroulé ----------------------------------------------------------
        Rectangle {
            objectName: "bibleEditBanner"
            Layout.fillWidth: true
            visible: (Bible.editing.itemId || "").length > 0
            implicitHeight: editRow.implicitHeight + 12
            radius: Theme.radius
            color: Qt.rgba(Theme.preview.r, Theme.preview.g, Theme.preview.b, 0.14)
            border.width: 1
            border.color: Theme.preview

            RowLayout {
                id: editRow
                anchors.fill: parent
                anchors.margins: 6
                spacing: 6

                FullText {
                    Layout.fillWidth: true
                    text: qsTr("Reprise de « %1 » : modifiez la référence, la traduction ou la mise en page, puis mettez à jour l'élément du déroulé.").arg(Bible.editing.title || "")
                    color: Theme.text
                    font.pixelSize: Theme.fontSmall
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                }
                LButton {
                    objectName: "bibleApplyEditButton"
                    text: qsTr("Mettre à jour l'élément")
                    hint: qsTr("Remplace le passage repris dans le déroulé, à la même place ; une étape à annuler")
                    primary: enabled
                    accent: Theme.preview
                    enabled: root.isPassage
                    disabledReason: root.noPassageReason
                    onClicked: root.tell(Bible.applyEdit())
                }
                LButton {
                    objectName: "bibleCancelEditButton"
                    text: qsTr("Abandonner")
                    hint: qsTr("Laisse l'élément du déroulé tel qu'il était et rend les réglages habituels")
                    onClicked: Bible.cancelEdit()
                }
            }
        }

        // --- Navigation et envoi --------------------------------------------------------------------
        Flow {
            Layout.fillWidth: true
            spacing: 6

            LButton {
                objectName: "bibleShorterButton"
                text: qsTr("− verset")
                hint: qsTr("Raccourcir le passage d'un verset")
                enabled: root.isPassage && root.passage.canStep === true && (root.passage.verseCount || 0) > 1 && root.passage.wholeChapter !== true
                disabledReason: !root.isPassage ? root.noPassageReason : qsTr("Le passage ne compte qu'un verset, ou couvre un chapitre entier")
                onClicked: Bible.extend(-1)
            }
            LButton {
                objectName: "bibleLongerButton"
                text: qsTr("+ verset")
                hint: qsTr("Allonger le passage d'un verset")
                enabled: root.isPassage && root.passage.canStep === true && root.passage.wholeChapter !== true
                disabledReason: !root.isPassage ? root.noPassageReason : qsTr("Indisponible pour ce passage")
                onClicked: Bible.extend(1)
            }
            LButton {
                text: qsTr("Chapitre ◀")
                hint: qsTr("Chapitre précédent, en entier")
                enabled: root.isPassage && root.passage.hasPreviousChapter === true
                disabledReason: !root.isPassage ? root.noPassageReason : qsTr("Pas de chapitre avant celui-ci dans cette traduction")
                onClicked: Bible.stepChapter(-1)
            }
            LButton {
                text: qsTr("Chapitre ▶")
                hint: qsTr("Chapitre suivant, en entier")
                enabled: root.isPassage && root.passage.hasNextChapter === true
                disabledReason: !root.isPassage ? root.noPassageReason : qsTr("Pas de chapitre après celui-ci dans cette traduction")
                onClicked: Bible.stepChapter(1)
            }
            LButton {
                objectName: "bibleFavoriteButton"
                text: Bible.favorite ? qsTr("★ Favori") : qsTr("☆ Favori")
                hint: Bible.favorite ? qsTr("Retirer ce passage des favoris") : qsTr("Garder ce passage dans les favoris")
                active: Bible.favorite
                accent: Theme.preview
                enabled: root.isPassage
                disabledReason: root.noPassageReason
                onClicked: Bible.toggleFavorite()
            }
            LButton {
                objectName: "bibleAddButton"
                text: qsTr("Ajouter au déroulé")
                hint: qsTr("Place le passage après l'élément sélectionné du déroulé et le montre dans l'aperçu, hors antenne (Entrée)")
                primary: enabled
                accent: Theme.preview
                enabled: root.isPassage && Live.serviceOpen
                disabledReason: !root.isPassage ? root.noPassageReason : qsTr("Ouvrez ou créez d'abord un service")
                onClicked: root.tell(Bible.addToRundown())
            }
            LButton {
                objectName: "bibleLiveButton"
                text: Bible.liveTarget === "band" ? qsTr("Envoyer en bandeau") : qsTr("Envoyer en direct")
                hint: Bible.liveTarget === "band"
                      ? qsTr("Ajoute le passage au déroulé et le montre en bandeau, par-dessus ce qui est à l'antenne (Maj+Entrée)")
                      : qsTr("Ajoute le passage juste après ce qui est au programme et l'y envoie, en un geste (Maj+Entrée)")
                primary: enabled
                accent: Theme.live
                enabled: root.isPassage && Live.serviceOpen
                disabledReason: !root.isPassage ? root.noPassageReason : qsTr("Ouvrez ou créez d'abord un service")
                onClicked: root.tell(Bible.sendLive())
            }
        }
    }

    // Grille des chapitres d'un livre ; ceux que la traduction ne contient pas sont grisés, avec la raison.
    component ChapterGrid: Flickable {
        id: chapterGrid

        property int book: 0
        property int current: 0
        readonly property var sizes: book > 0 ? (Bible.translationId, Bible.chapterSizes(book)) : []

        signal chosen(int chapter)

        clip: true
        contentWidth: width
        contentHeight: chapterFlow.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { }

        Flow {
            id: chapterFlow
            width: chapterGrid.width - 10
            spacing: 4

            Repeater {
                model: chapterGrid.sizes

                LButton {
                    required property int index
                    required property var modelData
                    text: String(index + 1)
                    implicitWidth: 38
                    implicitHeight: 28
                    leftPadding: 2
                    rightPadding: 2
                    font.pixelSize: Theme.fontSmall
                    active: chapterGrid.current === index + 1
                    enabled: modelData > 0
                    disabledReason: qsTr("Ce chapitre ne figure pas dans cette traduction")
                    hint: qsTr("%n verset(s)", "", modelData)
                    onClicked: chapterGrid.chosen(index + 1)
                }
            }
        }
    }
}
