import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lyne.Backend

// Aide et réglage des raccourcis clavier.
LDialog {
    id: root

    property string report: ""

    title: qsTr("Raccourcis clavier")
    width: 560
    height: Math.min(620, parent ? parent.height - 60 : 620)
    note: root.report
    noteIsError: root.report.length > 0

    onOpened: root.report = ""

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        Text {
            Layout.fillWidth: true
            text: qsTr("Modifiez un raccourci puis validez avec Entrée. Notation : F12, Ctrl+R, PgDown, Shift+Space… Échap ferme toujours un dialogue sans quitter l'application.")
            color: Theme.textDim
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 6
            model: Shortcuts.actions
            ScrollBar.vertical: ScrollBar { }

            delegate: RowLayout {
                id: row

                required property var modelData

                width: list.width - 10
                spacing: 10

                FullText {
                    Layout.fillWidth: true
                    text: row.modelData.label
                    color: Theme.text
                    font.pixelSize: Theme.fontBase
                    elide: Text.ElideRight
                }

                Text {
                    text: row.modelData.display
                    color: Theme.textDim
                    font.pixelSize: Theme.fontBase
                    font.family: "Menlo"
                }

                BoundField {
                    Layout.preferredWidth: 170
                    value: row.modelData.sequence
                    onCommit: (text) => {
                        root.report = Shortcuts.setSequence(row.modelData.key, text)
                        if (root.report.length > 0)
                            sync()
                    }
                }
            }
        }
    }

    actions: [
        LButton {
            text: qsTr("Rétablir les raccourcis d'origine")
            onClicked: {
                Shortcuts.reset()
                root.report = ""
            }
        },
        LButton {
            text: qsTr("Fermer")
            onClicked: root.close()
        }
    ]
}
