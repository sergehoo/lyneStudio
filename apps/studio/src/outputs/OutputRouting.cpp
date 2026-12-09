#include "outputs/OutputRouting.h"

namespace lyne {

OutputRouting::Action OutputRouting::requestOpen(const QString &screenId, const QStringList &availableIds)
{
    if (screenId.isEmpty() || !availableIds.contains(screenId))
        return Action::None;  // écran inconnu : l'état précédent est conservé

    m_targetId = screenId;
    m_state = State::Active;
    return Action::Show;
}

OutputRouting::Action OutputRouting::requestClose()
{
    const State previous = m_state;
    m_state = State::Idle;
    m_targetId.clear();
    return previous == State::Active ? Action::Hide : Action::None;
}

OutputRouting::Action OutputRouting::screenRemoved(const QString &screenId)
{
    if (m_state != State::Active || screenId != m_targetId)
        return Action::None;

    m_state = State::TargetLost;
    return Action::Hide;
}

OutputRouting::Action OutputRouting::screenAdded(const QString &screenId)
{
    if (m_state != State::TargetLost || screenId != m_targetId)
        return Action::None;

    m_state = State::Active;
    return Action::Restore;
}

} // namespace lyne
