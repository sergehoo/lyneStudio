import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Le texte d'un objet, mis en forme comme il s'affichera : gras, italique, souligné et couleur se posent sur
// la sélection seulement ; sans sélection, sur tout le bloc. Les boutons disent l'état de la sélection (ou du
// caractère avant le curseur) : allumé, éteint, ou « mixte » (≈). Chaque mise en forme est enregistrée aussitôt
// (une étape à annuler) ; le texte tapé l'est à chaque pause de la frappe et en quittant le champ.
ColumnLayout {
    id: editor

    property var object: ({})            // l'objet tel que la diapositive le décrit (text, runs, weight, italic…)
    property string objectId: ""
    property string themeColor: "#ffffff"
    property var themeColors: []
    signal changed(var changes)

    // Le style du bloc, lu sur l'objet au moment même : une liaison pourrait n'être pas encore à jour quand
    // l'objet change (on chargerait le texte d'un objet avec le style du précédent).
    function blockOf(object) {
        return {
            bold: ((object || {}).weight || 600) >= 700,
            italic: (object || {}).italic === true,
            underline: (object || {}).underline === true,
            color: (object || {}).color || ""
        }
    }
    readonly property var block: blockOf(editor.object)
    // La sélection gardée même quand un bouton prend le clic.
    property int selectionStart: 0
    property int selectionEnd: 0
    readonly property bool hasSelection: selectionStart !== selectionEnd
    property int stateRevision: 0
    readonly property var state: (stateRevision, editor.object, area.textDocument
                                  ? RichText.state(area.textDocument, selectionStart, selectionEnd, editor.blockOf(editor.object)) : ({}))
    property bool loading: false

    spacing: 4

    function reload() {
        editor.loading = true
        RichText.load(area.textDocument, editor.object.text || "", editor.object.runs || [], editor.blockOf(editor.object))
        editor.loading = false
        editor.stateRevision++
    }
    onObjectIdChanged: reload()
    Component.onCompleted: reload()
    // Changé ailleurs (annuler, scène, autre fenêtre) : le champ suit, sauf pendant qu'on y tape.
    onObjectChanged: if (!area.activeFocus) reload()

    function commit() {
        typing.stop()
        const data = RichText.read(area.textDocument, editor.blockOf(editor.object))
        const runs = data.runs.length > 0 ? data.runs : null
        if (data.text === (editor.object.text || "") && JSON.stringify(runs) === JSON.stringify(editor.object.runs || null))
            return
        editor.changed({ text: data.text, runs: runs })
    }
    // Pose un attribut : sur la sélection, ou sur tout le bloc (le style du bloc change, les morceaux le suivent).
    function format(key, value) {
        typing.stop()
        if (editor.hasSelection) {
            RichText.apply(area.textDocument, editor.selectionStart, editor.selectionEnd, key, value)
            const data = RichText.read(area.textDocument, editor.blockOf(editor.object))
            editor.changed({ text: data.text, runs: data.runs.length > 0 ? data.runs : null })
        } else {
            RichText.apply(area.textDocument, 0, 0, key, value)
            const newBlock = editor.blockOf(editor.object)
            newBlock[key] = value
            const data = RichText.read(area.textDocument, newBlock)
            const changes = { text: data.text, runs: data.runs.length > 0 ? data.runs : null }
            if (key === "bold")
                changes.weight = value ? 700 : 400
            else if (key === "color")
                changes.color = value.length > 0 ? value : null
            else
                changes[key] = value ? true : null
            editor.changed(changes)
        }
        editor.stateRevision++
    }

    Timer {
        id: typing
        interval: 700
        onTriggered: editor.commit()
    }

    component Toggle: LButton {
        property string key: ""
        readonly property string now: editor.state[key] || "off"
        implicitWidth: 30
        implicitHeight: 26
        leftPadding: 0
        rightPadding: 0
        active: now === "on"
        onClicked: editor.format(key, now !== "on")
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 4

        Toggle {
            objectName: "textBoldButton"
            key: "bold"
            text: now === "mixed" ? "≈" : "G"
            font.weight: Font.Bold
            hint: (editor.hasSelection ? qsTr("Gras sur la sélection") : qsTr("Gras sur tout le texte")) + (now === "mixed" ? qsTr(" (en partie gras)") : "")
        }
        Toggle {
            objectName: "textItalicButton"
            key: "italic"
            text: now === "mixed" ? "≈" : "I"
            font.italic: true
            hint: (editor.hasSelection ? qsTr("Italique sur la sélection") : qsTr("Italique sur tout le texte")) + (now === "mixed" ? qsTr(" (en partie italique)") : "")
        }
        Toggle {
            objectName: "textUnderlineButton"
            key: "underline"
            text: now === "mixed" ? "≈" : "S"
            font.underline: true
            hint: (editor.hasSelection ? qsTr("Souligner la sélection") : qsTr("Souligner tout le texte")) + (now === "mixed" ? qsTr(" (en partie souligné)") : "")
        }
        Text {
            objectName: "textFormatScope"
            Layout.fillWidth: true
            text: editor.hasSelection ? qsTr("Sur la sélection (%n caractère(s))", "", Math.abs(editor.selectionEnd - editor.selectionStart))
                                      : qsTr("Sur tout le texte")
            color: editor.hasSelection ? Theme.selection : Theme.textDim
            font.pixelSize: Theme.fontSmall
            elide: Text.ElideRight
        }
    }

    ColorPicker {
        objectName: "textColorPicker"
        Layout.fillWidth: true
        label: qsTr("Couleur")
        color: editor.hasSelection ? (editor.state.color || "") : (editor.object.color || "")
        mixed: editor.hasSelection && editor.state.colorMixed === true
        themeColor: editor.themeColor
        themeColors: editor.themeColors
        allowTheme: true
        onPicked: (color) => editor.format("color", color.length > 0 ? color : (editor.hasSelection ? editor.themeColor : ""))
    }

    // Le texte, mis en forme : un fond neutre pour que toutes les couleurs restent lisibles.
    ScrollView {
        Layout.fillWidth: true
        Layout.preferredHeight: 96
        clip: true
        background: Rectangle { color: "#4a505c"; radius: Theme.radius; border.width: 1; border.color: area.activeFocus ? Theme.selection : Theme.border }

        TextArea {
            id: area
            objectName: "richTextArea"
            textFormat: TextEdit.RichText
            wrapMode: TextEdit.Wrap
            selectByMouse: true
            persistentSelection: true
            color: editor.block.color.length > 0 ? editor.block.color : editor.themeColor
            font.pixelSize: Theme.fontBase
            placeholderText: qsTr("Texte de l'objet")
            background: null
            onSelectionStartChanged: { editor.selectionStart = selectionStart; editor.stateRevision++ }
            onSelectionEndChanged: { editor.selectionEnd = selectionEnd; editor.stateRevision++ }
            onCursorPositionChanged: if (selectionStart === selectionEnd) { editor.selectionStart = cursorPosition; editor.selectionEnd = cursorPosition; editor.stateRevision++ }
            onTextChanged: if (!editor.loading && activeFocus) typing.restart()
            onEditingFinished: editor.commit()
        }
    }
}
