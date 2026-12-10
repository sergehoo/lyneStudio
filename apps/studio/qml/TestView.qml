import QtQuick

// Mire affichée quelques secondes sur un écran depuis la configuration des écrans.
Item {
    id: root

    property QtObject controller: null

    focus: true
    Keys.onEscapePressed: {
        if (root.controller)
            root.controller.close()
    }

    Rectangle { anchors.fill: parent; color: "black" }

    TestPattern {
        anchors.centerIn: parent
        scale: Math.min(root.width / width, root.height / height)
        caption: root.controller ? root.controller.targetScreenName : ""
    }
}
