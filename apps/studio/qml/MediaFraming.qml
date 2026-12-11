import QtQuick
import QtQuick.Layouts

// Réglages de mise à l'échelle d'un média, pour l'inspecteur : le mode (Ajuster, Remplir,
// Étirer, Remplir avec flou), la partie gardée quand le média dépasse (horizontale, verticale)
// et l'agrandissement. Chaque changement est envoyé par `changed(clé, valeur)` et enregistré
// dans le service : il est conservé avec lui, et dans son paquet .lyne-show.
ColumnLayout {
    id: root

    property var values: ({})          // fit, focusX, focusY, zoom (tels que résolus)
    property string defaultFit: "cover"
    property string prefix: "media"    // préfixe des noms d'objet (essais)

    signal changed(string key, var value)

    spacing: 4

    function percent(value, fallback) {
        return String(Math.round((value === undefined ? fallback : value) * 100))
    }

    LComboBox {
        objectName: root.prefix + "FitBox"
        Layout.fillWidth: true
        textRole: "label"
        valueRole: "key"
        model: [{ key: "contain", label: qsTr("Ajuster : entier, bandes si besoin") },
                { key: "cover", label: qsTr("Remplir : rogné si besoin") },
                { key: "stretch", label: qsTr("Étirer : déformé pour remplir") },
                { key: "blur", label: qsTr("Remplir avec flou : entier sur fond flouté") }]
        readonly property string wanted: root.values.fit || root.defaultFit
        onWantedChanged: currentIndex = Math.max(0, indexOfValue(wanted))
        Component.onCompleted: currentIndex = Math.max(0, indexOfValue(wanted))
        onActivated: root.changed("fit", currentValue)
    }

    Text {
        Layout.fillWidth: true
        text: qsTr("Cadrage : partie gardée à l'horizontale et à la verticale (%), zoom (%)")
        color: Theme.textDim
        font.pixelSize: Theme.fontSmall
        wrapMode: Text.WordWrap
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 6

        BoundField {
            objectName: root.prefix + "FocusXField"
            Layout.preferredWidth: 52
            value: root.percent(root.values.focusX, 0.5)
            validator: IntValidator { bottom: 0; top: 100 }
            onCommit: (text) => root.changed("focusX", Math.max(0, Math.min(100, parseInt(text) || 0)) / 100)
        }
        BoundField {
            objectName: root.prefix + "FocusYField"
            Layout.preferredWidth: 52
            value: root.percent(root.values.focusY, 0.5)
            validator: IntValidator { bottom: 0; top: 100 }
            onCommit: (text) => root.changed("focusY", Math.max(0, Math.min(100, parseInt(text) || 0)) / 100)
        }
        BoundField {
            objectName: root.prefix + "ZoomField"
            Layout.preferredWidth: 60
            value: root.percent(root.values.zoom, 1)
            validator: IntValidator { bottom: 100; top: 400 }
            onCommit: (text) => root.changed("zoom", Math.max(100, Math.min(400, parseInt(text) || 100)) / 100)
        }
        LButton {
            objectName: root.prefix + "RecenterButton"
            text: qsTr("Recentrer")
            implicitHeight: 28
            hint: qsTr("Revenir au centre, sans agrandissement")
            enabled: (root.values.focusX !== undefined && root.values.focusX !== 0.5)
                     || (root.values.focusY !== undefined && root.values.focusY !== 0.5)
                     || (root.values.zoom !== undefined && root.values.zoom !== 1)
            disabledReason: qsTr("Le média est déjà centré, sans agrandissement")
            onClicked: {
                root.changed("focusX", 0.5)
                root.changed("focusY", 0.5)
                root.changed("zoom", 1)
            }
        }
    }
}
