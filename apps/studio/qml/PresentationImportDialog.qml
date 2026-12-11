import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import Lyne.Backend

// Import d'une présentation PowerPoint : on choisit le fichier, Lyne l'analyse et dit, élément par
// élément, ce qui sera repris, converti, à vérifier ou ignoré. Ensuite seulement on importe :
// modifiable (diapositives Lyne) ou aplati (une image par diapositive, apparence gardée).
LDialog {
    id: root
    objectName: "presentationDialog"

    title: qsTr("Importer une présentation PowerPoint")
    width: 720
    height: Math.min(760, (parent ? parent.height : 800) - 60)

    readonly property var analysis: Presentations.analysis
    readonly property bool ready: analysis.ok === true && !Presentations.busy

    function start() {
        Presentations.reset()
        note = ""
        noteIsError = false
        open()
        fileDialog.open()
    }

    // Ouvre la boîte sur un fichier déjà choisi (glisser-déposer, parcours d'essai).
    function openWith(url) {
        Presentations.reset()
        note = ""
        noteIsError = false
        open()
        Presentations.analyze(url)
    }

    function outcomeLabel(outcome) {
        switch (outcome) {
        case "kept": return qsTr("Repris")
        case "converted": return qsTr("Converti")
        case "fallback": return qsTr("À vérifier")
        case "ignored": return qsTr("Ignoré")
        }
        return outcome
    }
    function outcomeTone(outcome) {
        switch (outcome) {
        case "kept": return Theme.ok
        case "converted": return Theme.selection
        case "fallback": return Theme.warn
        case "ignored": return Theme.error
        }
        return Theme.textDim
    }

    FileDialog {
        id: fileDialog
        title: qsTr("Choisir une présentation (.pptx)")
        nameFilters: [qsTr("Présentations PowerPoint (*.pptx)")]
        onAccepted: Presentations.analyze(selectedFile)
        onRejected: if (root.analysis.ok !== true) root.close()
    }

    Connections {
        target: Presentations
        function onAnalyzed(ok, message) {
            root.note = ok ? "" : message
            root.noteIsError = !ok
        }
        function onFinished(ok, message, itemIndex) {
            root.note = message
            root.noteIsError = !ok
            if (ok)
                root.close()
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        // --- En cours -------------------------------------------------------------------------------
        RowLayout {
            visible: Presentations.busy
            Layout.fillWidth: true
            spacing: 8
            BusyIndicator { running: Presentations.busy; implicitWidth: 28; implicitHeight: 28 }
            FullText {
                Layout.fillWidth: true
                text: Presentations.stateText
                color: Theme.text
                font.pixelSize: Theme.fontBase
            }
        }

        // --- Rien d'analysé -------------------------------------------------------------------------
        Text {
            visible: !Presentations.busy && root.analysis.ok !== true
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textDim
            font.pixelSize: Theme.fontBase
            text: root.analysis.error ? qsTr("Analyse impossible : %1").arg(root.analysis.error)
                                      : qsTr("Choisissez un fichier .pptx. Rien n'est importé avant que vous ayez lu le rapport ; le fichier d'origine n'est jamais modifié.")
        }

        // --- Le rapport ------------------------------------------------------------------------------
        ColumnLayout {
            visible: root.ready
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8

            FullText {
                objectName: "presentationSummary"
                Layout.fillWidth: true
                text: qsTr("« %1 » — %2 diapositive(s), format %3, %4 média(s)")
                      .arg(root.analysis.title || "").arg(root.analysis.slideCount || 0).arg(root.analysis.aspect || "").arg(root.analysis.mediaCount || 0)
                color: Theme.text
                font.pixelSize: Theme.fontTitle
                font.weight: Font.DemiBold
            }

            Flow {
                Layout.fillWidth: true
                spacing: 8
                Repeater {
                    model: [{ key: "kept", count: root.analysis.kept || 0 }, { key: "converted", count: root.analysis.converted || 0 },
                            { key: "fallback", count: root.analysis.fallback || 0 }, { key: "ignored", count: root.analysis.ignored || 0 }]
                    StateChip {
                        required property var modelData
                        objectName: "presentationCount-" + modelData.key
                        family: root.outcomeLabel(modelData.key)
                        label: String(modelData.count)
                        tone: root.outcomeTone(modelData.key)
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: (root.analysis.fallback || 0) + (root.analysis.ignored || 0) > 0 ? Theme.warn : Theme.textDim
                font.pixelSize: Theme.fontSmall
                text: (root.analysis.fallback || 0) + (root.analysis.ignored || 0) > 0
                      ? qsTr("Certains éléments ne seront pas repris tels quels (voir ci-dessous). L'import modifiable laisse tout retoucher dans Lyne ; l'import aplati garde l'apparence exacte, mais le texte n'est plus modifiable.")
                      : qsTr("Tout est repris. L'import modifiable est conseillé : chaque texte reste modifiable dans Lyne.")
            }

            ListView {
                id: lines
                objectName: "presentationReport"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 3
                model: root.analysis.report || []
                ScrollBar.vertical: ScrollBar { }

                section.property: "slide"
                section.delegate: Text {
                    required property string section
                    width: lines.width
                    height: 24
                    verticalAlignment: Text.AlignBottom
                    text: section === "0" ? qsTr("Présentation") : qsTr("Diapositive %1").arg(section)
                    color: Theme.textDim
                    font.pixelSize: Theme.fontSmall
                    font.weight: Font.DemiBold
                    font.capitalization: Font.AllUppercase
                }

                delegate: RowLayout {
                    required property var modelData
                    width: lines.width - 12
                    spacing: 8

                    Rectangle {
                        Layout.preferredWidth: 78
                        Layout.preferredHeight: 18
                        Layout.alignment: Qt.AlignTop
                        radius: 3
                        color: "transparent"
                        border.width: 1
                        border.color: root.outcomeTone(parent.modelData.outcome)
                        Text {
                            anchors.centerIn: parent
                            text: root.outcomeLabel(parent.parent.modelData.outcome)
                            color: root.outcomeTone(parent.parent.modelData.outcome)
                            font.pixelSize: 10
                            font.weight: Font.Bold
                        }
                    }
                    Text {
                        Layout.preferredWidth: 150
                        Layout.alignment: Qt.AlignTop
                        text: parent.modelData.element
                        color: Theme.text
                        font.pixelSize: Theme.fontSmall
                        font.weight: Font.DemiBold
                        wrapMode: Text.WordWrap
                    }
                    Text {
                        Layout.fillWidth: true
                        text: parent.modelData.detail
                        color: Theme.textDim
                        font.pixelSize: Theme.fontSmall
                        wrapMode: Text.WordWrap
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Text {
                    text: qsTr("Droits du contenu")
                    color: Theme.textDim
                    font.pixelSize: Theme.fontSmall
                }
                LComboBox {
                    id: rightsBox
                    objectName: "presentationRightsBox"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "key"
                    model: Studio.rightsChoices()
                }
            }
        }
    }

    actions: [
        LButton {
            objectName: "presentationChooseButton"
            text: qsTr("Autre fichier…")
            enabled: !Presentations.busy
            disabledReason: qsTr("Une analyse ou un import est en cours")
            onClicked: fileDialog.open()
        },
        LButton {
            objectName: "presentationFlatButton"
            text: qsTr("Importer aplatie")
            hint: qsTr("Une image par diapositive, dessinée par LibreOffice : l'apparence est gardée, le texte n'est plus modifiable")
            enabled: root.ready && Presentations.flatAvailable && Live.serviceOpen
            disabledReason: !root.ready ? qsTr("Analysez d'abord une présentation")
                          : (!Presentations.flatAvailable ? Presentations.flatUnavailableReason : qsTr("Ouvrez ou créez d'abord un service"))
            onClicked: Presentations.importFlat(rightsBox.currentValue)
        },
        LButton {
            objectName: "presentationEditableButton"
            text: qsTr("Importer modifiable")
            primary: root.ready
            hint: qsTr("Chaque diapositive devient une diapositive Lyne : textes, images, formes et vidéo restent modifiables")
            enabled: root.ready && Live.serviceOpen
            disabledReason: !root.ready ? qsTr("Analysez d'abord une présentation") : qsTr("Ouvrez ou créez d'abord un service")
            onClicked: Presentations.importEditable(rightsBox.currentValue)
        },
        LButton {
            text: qsTr("Fermer")
            enabled: !Presentations.busy
            disabledReason: qsTr("Une analyse ou un import est en cours")
            onClicked: root.close()
        }
    ]
}
