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

    ValueControl {
        objectName: root.prefix + "FocusX"
        entryName: root.prefix + "FocusXField"
        Layout.fillWidth: true
        label: qsTr("Partie ↔")
        value: Math.round((root.values.focusX === undefined ? 0.5 : root.values.focusX) * 100)
        from: 0; to: 100; step: 5; unit: "%"
        onEdited: (v) => root.changed("focusX", v / 100)
    }
    ValueControl {
        objectName: root.prefix + "FocusY"
        entryName: root.prefix + "FocusYField"
        Layout.fillWidth: true
        label: qsTr("Partie ↕")
        value: Math.round((root.values.focusY === undefined ? 0.5 : root.values.focusY) * 100)
        from: 0; to: 100; step: 5; unit: "%"
        onEdited: (v) => root.changed("focusY", v / 100)
    }
    ValueControl {
        objectName: root.prefix + "Zoom"
        entryName: root.prefix + "ZoomField"
        Layout.fillWidth: true
        label: qsTr("Zoom")
        value: Math.round((root.values.zoom === undefined ? 1 : root.values.zoom) * 100)
        from: 100; to: 400; step: 10; unit: "%"
        onEdited: (v) => root.changed("zoom", v / 100)
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 6

        Item { Layout.fillWidth: true }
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
