#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace lyne {

class Library;

// Raccourcis clavier de la régie, personnalisables et conservés dans la
// bibliothèque locale. Deux actions ne peuvent pas partager la même touche.
class ShortcutSettings : public QObject
{
    Q_OBJECT
    // Liste pour l'aide et le dialogue de réglage : { key, label, sequence, defaultSequence, display }.
    Q_PROPERTY(QVariantList actions READ actions NOTIFY changed)
    // Touches par action, pour les éléments Shortcut de l'interface.
    Q_PROPERTY(QVariantMap sequences READ sequences NOTIFY changed)
    // Les mêmes, telles qu'on les lit sur le clavier (« → », « Espace ») : pour les afficher.
    Q_PROPERTY(QVariantMap labels READ labels NOTIFY changed)

public:
    explicit ShortcutSettings(Library *library, QObject *parent = nullptr);

    // À appeler une fois la bibliothèque ouverte.
    void load();

    QVariantList actions() const;
    QVariantMap sequences() const;
    QVariantMap labels() const;
    QString sequence(const QString &key) const;

    // Renvoie un message d'erreur, ou une chaîne vide si le raccourci est accepté.
    Q_INVOKABLE QString setSequence(const QString &key, const QString &text);
    Q_INVOKABLE void reset();

signals:
    void changed();

private:
    struct Action {
        QString key;
        QString label;
        QString defaultSequence;
        QString sequence;
    };

    void save();
    static QString displayText(const QString &sequence);

    Library *m_library = nullptr;
    QList<Action> m_actions;
};

} // namespace lyne
