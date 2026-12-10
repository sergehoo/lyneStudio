#include "app/CommandHelp.h"

#include <QEvent>
#include <QMouseEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QVariant>

#include <algorithm>

namespace lyne {

namespace {

// L'élément visible le plus en avant sous le point, comme le verrait l'opérateur.
QQuickItem *frontmostAt(QQuickItem *item, const QPointF &scenePoint)
{
    if (!item || !item->isVisible() || item->opacity() <= 0.0)
        return nullptr;
    // Barre de menus confiée au système (macOS) : ses éléments existent dans la scène sans y être dessinés.
    if (item->inherits("QQuickMenuBar") && item->height() < 1)
        return nullptr;
    // Une zone de dépôt (glisser-déposer) ne dessine rien et laisse passer la souris : elle ne cache rien.
    if (item->inherits("QQuickDropArea"))
        return nullptr;
    const bool inside = item->contains(item->mapFromScene(scenePoint));
    // Ce qui dépasse d'une zone découpée (liste défilée, panneau replié) n'est pas à l'écran.
    if (item->clip() && !inside)
        return nullptr;

    QList<QQuickItem *> children = item->childItems();
    std::stable_sort(children.begin(), children.end(), [](const QQuickItem *a, const QQuickItem *b) { return a->z() < b->z(); });
    for (auto child = children.crbegin(); child != children.crend(); ++child) {
        if (QQuickItem *found = frontmostAt(*child, scenePoint))
            return found;
    }
    // Le calque des infobulles et des dialogues couvre toute la fenêtre sans rien dessiner lui-même :
    // seul ce qu'il porte (un dialogue, son voile) cache la régie, pas lui.
    if (item->inherits("QQuickOverlay"))
        return nullptr;
    return inside && item->width() > 0 && item->height() > 0 ? item : nullptr;
}

} // namespace

CommandHelp::CommandHelp(QObject *parent)
    : QObject(parent)
{
    // Le survol est examiné une fois la souris posée : pas à chaque pixel parcouru.
    m_hoverTimer.setSingleShot(true);
    m_hoverTimer.setInterval(40);
    connect(&m_hoverTimer, &QTimer::timeout, this, &CommandHelp::updateHover);
}

void CommandHelp::watch(QQuickWindow *window)
{
    if (m_window)
        m_window->removeEventFilter(this);
    m_window = window;
    if (m_window)
        m_window->installEventFilter(this);
}

QQuickItem *CommandHelp::itemAt(QQuickItem *root, const QPointF &scenePoint)
{
    return frontmostAt(root, scenePoint);
}

QString CommandHelp::reasonAt(QQuickItem *root, const QPointF &scenePoint, QString *label)
{
    for (QQuickItem *item = frontmostAt(root, scenePoint); item; item = item->parentItem()) {
        const QVariant reason = item->property("disabledReason");
        if (!reason.isValid())
            continue;
        // Le premier contrôle rencontré décide : actif, ou sans raison à donner, il n'y a rien à expliquer.
        if (item->isEnabled() || reason.toString().trimmed().isEmpty())
            return {};
        if (label)
            *label = item->property("text").toString().trimmed();
        return reason.toString().trimmed();
    }
    return {};
}

void CommandHelp::setHint(const QString &label, const QString &reason)
{
    if (m_hint == reason && m_label == label)
        return;
    m_hint = reason;
    m_label = label;
    emit hintChanged();
}

void CommandHelp::updateHover()
{
    if (!m_window) {
        setHint({}, {});
        return;
    }
    QString label;
    const QString reason = reasonAt(m_window->contentItem(), m_position, &label);
    setHint(reason.isEmpty() ? QString() : label, reason);
}

bool CommandHelp::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != m_window)
        return false;
    switch (event->type()) {
    case QEvent::MouseMove:
        m_position = static_cast<QMouseEvent *>(event)->scenePosition();
        m_hoverTimer.start();
        break;
    case QEvent::MouseButtonPress: {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() != Qt::LeftButton)
            break;
        m_position = mouse->scenePosition();
        QString label;
        const QString reason = reasonAt(m_window->contentItem(), m_position, &label);
        setHint(reason.isEmpty() ? QString() : label, reason);
        if (!reason.isEmpty())
            emit refused(label, reason);
        break;
    }
    case QEvent::Leave:
        m_hoverTimer.stop();
        setHint({}, {});
        break;
    default:
        break;
    }
    return false;   // jamais consommé : la fenêtre traite l'événement comme d'habitude
}

} // namespace lyne
