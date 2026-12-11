#pragma once

#include <QObject>
#include <QPointer>

class QQuickItem;
class QQuickWindow;

namespace lyne {

// Rend le clavier à la régie : un clic hors de la zone (Panel) du champ de saisie qui a le clavier le lui retire,
// pour que les raccourcis du direct (→, ←, Noir…) agissent de nouveau. Sans cela, après une recherche dans la
// bibliothèque, → déplacerait le curseur du champ au lieu de passer à la diapositive suivante. Dans la zone du
// champ, rien ne change. Le clic lui-même est livré normalement ; rien ne change dans une boîte de dialogue.
class KeyboardHome : public QObject
{
    Q_OBJECT

public:
    KeyboardHome(QQuickWindow *window, QQuickItem *home, QObject *parent = nullptr);

    // Vrai si l'élément est un champ de saisie (texte sur une ligne ou plusieurs).
    static bool isTextInput(const QQuickItem *item);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QPointer<QQuickWindow> m_window;
    QPointer<QQuickItem> m_home;
};

}  // namespace lyne
