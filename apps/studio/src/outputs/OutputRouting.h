#pragma once

#include <QString>
#include <QStringList>

namespace lyne {

// Machine à états pure (sans dépendance graphique) qui décide quoi faire de la
// sortie quand l'opérateur l'ouvre ou la ferme et quand l'écran cible disparaît
// puis revient. Elle ne perd jamais la cible tant que l'opérateur ne ferme pas
// lui-même la sortie.
class OutputRouting
{
public:
    enum class State {
        Idle,        // aucune sortie demandée
        Active,      // sortie affichée sur l'écran cible
        TargetLost,  // sortie demandée, écran cible absent : en attente de retour
    };

    enum class Action {
        None,
        Show,     // afficher la sortie sur la cible
        Hide,     // retirer la sortie (écran perdu ou fermeture demandée)
        Restore,  // la cible est revenue : rétablir la sortie
    };

    State state() const { return m_state; }
    const QString &targetId() const { return m_targetId; }

    Action requestOpen(const QString &screenId, const QStringList &availableIds);
    Action requestClose();
    Action screenRemoved(const QString &screenId);
    Action screenAdded(const QString &screenId);

private:
    State m_state = State::Idle;
    QString m_targetId;
};

} // namespace lyne
