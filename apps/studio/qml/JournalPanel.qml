import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import Lyne.Backend

// Journal technique : tout ce que la régie a fait, accepté ou refusé.
Panel {
    id: root

    title: qsTr("Journal technique")
    badge: qsTr("%n entrée(s)", "", Journal.count)

    property string exportReport: ""

    FileDialog {
        id: exportDialog
        title: qsTr("Exporter le journal")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "log"
        nameFilters: [qsTr("Journal texte (*.log *.txt)")]
        onAccepted: {
            const error = Journal.exportTo(selectedFile)
            root.exportReport = error.length > 0 ? error : qsTr("Journal exporté.")
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 6

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: Journal

            // Reste collé à la dernière entrée tant que l'opérateur ne remonte pas.
            property bool follow: true
            onCountChanged: if (follow) Qt.callLater(positionViewAtEnd)
            onMovementEnded: follow = atYEnd

            ScrollBar.vertical: ScrollBar { }

            delegate: RowLayout {
                id: entry

                required property string time
                required property string level
                required property string category
                required property string message

                width: list.width - 12
                spacing: 8

                readonly property color tone: level === "erreur" ? Theme.error
                                              : (level === "avertissement" ? Theme.warn : Theme.textDim)

                Text {
                    text: entry.time
                    color: Theme.textDim
                    font.pixelSize: Theme.fontSmall
                    font.family: "Menlo"
                }

                FullText {
                    Layout.preferredWidth: 78
                    text: entry.category
                    color: entry.tone
                    font.pixelSize: Theme.fontSmall
                    elide: Text.ElideRight
                }

                Text {
                    Layout.fillWidth: true
                    text: entry.message
                    color: entry.level === "info" ? Theme.text : entry.tone
                    font.pixelSize: Theme.fontSmall
                    wrapMode: Text.WordWrap
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            FullText {
                Layout.fillWidth: true
                elide: Text.ElideMiddle
                color: Theme.textDim
                font.pixelSize: Theme.fontSmall
                text: root.exportReport.length > 0 ? root.exportReport
                      : (Journal.logFilePath.length > 0 ? qsTr("Fichier : %1").arg(Journal.logFileDisplayPath)
                                                        : qsTr("Journal en mémoire uniquement"))
            }

            LButton {
                text: qsTr("Exporter…")
                implicitHeight: 26
                enabled: Journal.count > 0
                disabledReason: qsTr("Le journal est vide")
                onClicked: exportDialog.open()
            }
        }
    }
}
