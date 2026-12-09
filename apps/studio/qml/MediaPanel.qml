import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import Lyne.Backend

// Test de décodage d'un fichier, puis lecture dans le direct.
Item {
    id: root

    function formatTime(ms) {
        const total = Math.max(0, Math.floor(ms / 1000))
        const minutes = Math.floor(total / 60)
        const seconds = total % 60
        return minutes + ":" + (seconds < 10 ? "0" : "") + seconds
    }

    FileDialog {
        id: fileDialog
        title: qsTr("Choisir un média à tester")
        onAccepted: {
            pathField.text = selectedFile.toString()
            MediaLab.probe(pathField.text)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.gap

        Text {
            Layout.fillWidth: true
            text: qsTr("Un fichier n'est proposé au direct qu'après un test de décodage réussi sur ce poste.")
            color: Theme.textDim
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            LField {
                id: pathField
                Layout.fillWidth: true
                placeholderText: qsTr("Chemin du fichier (vidéo, audio ou image)")
                onAccepted: MediaLab.probe(text)
            }

            LButton {
                text: qsTr("Parcourir…")
                onClicked: fileDialog.open()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            LButton {
                text: MediaLab.probing ? qsTr("Test en cours…") : qsTr("Tester le décodage")
                enabled: !MediaLab.probing && pathField.text.trim().length > 0
                disabledReason: MediaLab.probing ? qsTr("Un test est déjà en cours") : qsTr("Indiquez d'abord un fichier")
                onClicked: MediaLab.probe(pathField.text)
            }

            LButton {
                Layout.fillWidth: true
                text: qsTr("Charger pour le direct")
                primary: enabled
                accent: Theme.preview
                enabled: MediaLab.hasResult && MediaLab.lastOk && MediaLab.lastKind !== "image" && !MediaLab.probing
                disabledReason: !MediaLab.hasResult ? qsTr("Testez d'abord le fichier")
                                : (!MediaLab.lastOk ? qsTr("Le fichier n'a pas passé le test de décodage")
                                   : qsTr("Les images seront gérées par l'éditeur de diapositives (Phase 1)"))
                onClicked: {
                    MediaEngine.load(MediaLab.lastSource)
                    LiveState.setContentMode("video")
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: resultText.implicitHeight + 16
            radius: Theme.radius
            color: Theme.field
            border.width: 1
            border.color: !MediaLab.hasResult ? Theme.border : (MediaLab.lastOk ? Theme.ok : Theme.error)

            Text {
                id: resultText
                anchors.fill: parent
                anchors.margins: 8
                wrapMode: Text.WordWrap
                font.pixelSize: Theme.fontSmall
                color: !MediaLab.hasResult ? Theme.textDim : (MediaLab.lastOk ? Theme.text : Theme.error)
                text: MediaLab.probing ? qsTr("Décodage en cours…")
                      : (MediaLab.hasResult ? MediaLab.lastFileName + "\n" + MediaLab.lastSummary
                                            : qsTr("Aucun fichier testé."))
            }
        }

        // --- Lecteur du direct -----------------------------------------------
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.border }

        Text {
            Layout.fillWidth: true
            elide: Text.ElideMiddle
            color: MediaEngine.error.length > 0 ? Theme.error : Theme.text
            font.pixelSize: Theme.fontBase
            text: MediaEngine.error.length > 0
                  ? qsTr("Média indisponible : %1").arg(MediaEngine.error)
                  : (MediaEngine.sourceName.length > 0
                     ? qsTr("Média du direct : %1").arg(MediaEngine.sourceName)
                     : qsTr("Aucun média chargé dans le direct."))
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            LButton {
                text: qsTr("Lecture")
                active: MediaEngine.state === "playing"
                accent: Theme.live
                enabled: MediaEngine.loaded && MediaEngine.state !== "playing"
                disabledReason: MediaEngine.loaded ? qsTr("Lecture déjà en cours") : qsTr("Aucun média prêt")
                onClicked: MediaEngine.play()
            }

            LButton {
                text: qsTr("Pause")
                active: MediaEngine.state === "paused"
                enabled: MediaEngine.state === "playing"
                disabledReason: qsTr("Aucune lecture en cours")
                onClicked: MediaEngine.pause()
            }

            LButton {
                text: qsTr("Arrêt")
                enabled: MediaEngine.state !== "stopped"
                disabledReason: qsTr("Le média est déjà arrêté")
                onClicked: MediaEngine.stop()
            }

            Item { Layout.fillWidth: true }

            Text {
                text: root.formatTime(MediaEngine.position) + " / " + root.formatTime(MediaEngine.duration)
                color: Theme.textDim
                font.pixelSize: Theme.fontBase
                font.family: "Menlo"
            }
        }

        Slider {
            id: seek
            Layout.fillWidth: true
            from: 0
            to: Math.max(1, MediaEngine.duration)
            enabled: MediaEngine.loaded && MediaEngine.duration > 0
            onMoved: MediaEngine.seek(value)
        }

        // Le curseur suit la lecture, sauf pendant que l'opérateur le déplace.
        Binding {
            target: seek
            property: "value"
            value: MediaEngine.position
            when: !seek.pressed
            restoreMode: Binding.RestoreNone
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                text: qsTr("Volume du média")
                color: Theme.textDim
                font.pixelSize: Theme.fontBase
            }

            Slider {
                Layout.fillWidth: true
                from: 0
                to: 1
                value: MediaEngine.volume
                onMoved: MediaEngine.volume = value
            }

            LButton {
                text: MediaEngine.muted ? qsTr("Son coupé") : qsTr("Couper le son")
                active: MediaEngine.muted
                accent: Theme.warn
                onClicked: MediaEngine.muted = !MediaEngine.muted
            }

            LButton {
                text: qsTr("Boucle")
                active: MediaEngine.looping
                onClicked: MediaEngine.looping = !MediaEngine.looping
            }
        }

        Text {
            Layout.fillWidth: true
            visible: MediaEngine.frameInfo.length > 0
            text: qsTr("Images reçues : %1").arg(MediaEngine.frameInfo)
            color: Theme.textDim
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }

        // --- Capacités déclarées par le backend -------------------------------
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.border }

        ScrollView {
            id: capabilitiesView
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            Text {
                width: capabilitiesView.availableWidth
                wrapMode: Text.WordWrap
                color: Theme.textDim
                font.pixelSize: Theme.fontSmall
                lineHeight: 1.25
                text: qsTr("Déclaré par le backend multimédia de ce poste (%1) — une déclaration ne vaut pas test :")
                          .arg(MediaCapabilities.backendPlugins.length > 0 ? MediaCapabilities.backendPlugins.join(", ")
                                                                           : qsTr("greffon non identifié"))
                      + "\n" + qsTr("Conteneurs : ") + MediaCapabilities.containers.join(", ")
                      + "\n" + qsTr("Vidéo : ") + MediaCapabilities.videoCodecs.join(", ")
                      + "\n" + qsTr("Audio : ") + MediaCapabilities.audioCodecs.join(", ")
            }
        }
    }
}
