#include "app/KeyboardHome.h"

#include <QMouseEvent>
#include <QQuickItem>
#include <QQuickWindow>

namespace lyne {

namespace {

bool isA(const QQuickItem *item, const char *className)
{
    return item && item->inherits(className);
}

// Un élément d'une boîte de dialogue ou d'un menu ouvert par-dessus la fenêtre.
bool insidePopup(const QQuickItem *item)
{
    for (const QQuickItem *ancestor = item; ancestor; ancestor = ancestor->parentItem()) {
        const QByteArray name = ancestor->metaObject()->className();
        if (name.contains("Popup") || name.contains("Overlay"))
            return true;
    }
    return false;
}

}  // namespace

KeyboardHome::KeyboardHome(QQuickWindow *window, QQuickItem *home, QObject *parent)
    : QObject(parent)
    , m_window(window)
    , m_home(home)
{
    if (m_window)
        m_window->installEventFilter(this);
}

bool KeyboardHome::isTextInput(const QQuickItem *item)
{
    return isA(item, "QQuickTextInput") || isA(item, "QQuickTextEdit");
}

bool KeyboardHome::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != m_window || event->type() != QEvent::MouseButtonPress || !m_home)
        return false;
    QQuickItem *focused = m_window->activeFocusItem();
    if (!isTextInput(focused) || insidePopup(focused))
        return false;
    // Tant qu'on clique dans la zone du champ (la bibliothèque, l'espace Bible…), il garde le clavier : on peut
    // poser un favori puis corriger sa recherche. Un clic dans une autre zone le rend à la régie.
    const QQuickItem *zone = focused;
    while (zone && !zone->property("keyboardZone").toBool())
        zone = zone->parentItem();
    const QQuickItem *keeper = zone ? zone : focused;
    const auto *press = static_cast<QMouseEvent *>(event);
    if (!keeper->contains(keeper->mapFromScene(press->scenePosition())))
        m_home->forceActiveFocus(Qt::MouseFocusReason);
    return false;   // le clic suit son chemin
}

}  // namespace lyne
