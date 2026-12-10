#pragma once

#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QString>
#include <QTimer>

class QQuickItem;
class QQuickWindow;

namespace lyne {

// Dit pourquoi une commande est indisponible, là où l'opérateur la cherche.
//
// Un contrôle désactivé ne reçoit ni survol ni clic : sans aide, un bouton gris
// reste muet. Cet observateur regarde la souris à la place du contrôle. Tout
// contrôle désactivé qui porte une propriété `disabledReason` est expliqué :
//   - au survol, tout de suite, dans `hint` (affiché dans la barre d'état) ;
//   - au clic, par le signal `refused`, que la fenêtre montre en bandeau.
// Il ne consomme aucun événement et ne change rien au comportement des
// contrôles actifs.
class CommandHelp : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString hint READ hint NOTIFY hintChanged)
    Q_PROPERTY(QString hintLabel READ hintLabel NOTIFY hintChanged)

public:
    explicit CommandHelp(QObject *parent = nullptr);

    void watch(QQuickWindow *window);

    QString hint() const { return m_hint; }
    QString hintLabel() const { return m_label; }

    // Raison du contrôle désactivé qui se trouve sous ce point de la scène ; vide s'il n'y en a pas
    // (contrôle actif, zone vide, contrôle caché par un autre ou hors de la zone visible d'une liste).
    static QString reasonAt(QQuickItem *root, const QPointF &scenePoint, QString *label = nullptr);
    // L'élément visible le plus en avant sous ce point, comme le voit l'opérateur (nul s'il n'y en a pas).
    static QQuickItem *itemAt(QQuickItem *root, const QPointF &scenePoint);

signals:
    void hintChanged();
    void refused(const QString &label, const QString &reason);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void setHint(const QString &label, const QString &reason);
    void updateHover();

    QPointer<QQuickWindow> m_window;
    QTimer m_hoverTimer;
    QPointF m_position;
    QString m_hint;
    QString m_label;
};

} // namespace lyne
