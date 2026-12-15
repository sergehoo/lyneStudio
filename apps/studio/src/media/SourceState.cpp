#include "media/SourceState.h"

#include <QCoreApplication>

namespace lyne {

namespace {
QString tr(const char *text)
{
    return QCoreApplication::translate("lyne::SourceState", text);
}
}

SourceState::SourceState()
    : SourceState(Thresholds {})
{
}

SourceState::SourceState(const Thresholds &thresholds)
    : m_thresholds(thresholds)
{
    if (m_thresholds.backoffMs.isEmpty())
        m_thresholds.backoffMs = { 1000 };
}

void SourceState::start(qint64)
{
    m_state = State::Waiting;
    m_reason.clear();
    m_nextRetryAt = -1;
}

void SourceState::frame(qint64 now)
{
    if (m_state == State::Stopped || m_state == State::Error)
        return;
    m_state = State::Live;
    m_lastFrameAt = now;
    m_attempts = 0;          // une image : les attentes repartent de la plus courte
    m_nextRetryAt = -1;
    m_reason.clear();
    ++m_frames;
}

void SourceState::tick(qint64 now)
{
    if (m_state != State::Live && m_state != State::Stalled)
        return;
    const qint64 silent = now - m_lastFrameAt;
    if (silent >= m_thresholds.lostMs)
        m_state = State::Lost;
    else if (silent >= m_thresholds.stallMs)
        m_state = State::Stalled;
}

void SourceState::disconnected(qint64 now)
{
    if (m_state == State::Stopped || m_state == State::Error)
        return;
    m_state = State::Reconnecting;
    const qint64 wait = m_thresholds.backoffMs.at(qMin(m_attempts, int(m_thresholds.backoffMs.size()) - 1));
    m_nextRetryAt = now + wait;
}

void SourceState::failed(qint64 now, const QString &reason, bool fatal)
{
    if (m_state == State::Stopped)
        return;
    m_reason = reason;
    if (fatal) {
        m_state = State::Error;
        m_nextRetryAt = -1;
        return;
    }
    const QString kept = m_reason;
    disconnected(now);
    m_reason = kept;
}

bool SourceState::retryDue(qint64 now) const
{
    return m_state == State::Reconnecting && m_nextRetryAt >= 0 && now >= m_nextRetryAt;
}

void SourceState::retrying(qint64)
{
    if (m_state != State::Reconnecting)
        return;
    ++m_attempts;
    m_state = State::Waiting;
    m_nextRetryAt = -1;
}

void SourceState::stop()
{
    m_state = State::Stopped;
    m_nextRetryAt = -1;
}

bool SourceState::visibleAt(qint64 now) const
{
    if (m_lastFrameAt < 0 || m_state == State::Stopped || m_state == State::Error || m_state == State::Lost)
        return false;
    return now - m_lastFrameAt < m_thresholds.lostMs;
}

QString SourceState::name() const
{
    switch (m_state) {
    case State::Stopped: return QStringLiteral("stopped");
    case State::Waiting: return QStringLiteral("waiting");
    case State::Live: return QStringLiteral("live");
    case State::Stalled: return QStringLiteral("stalled");
    case State::Lost: return QStringLiteral("lost");
    case State::Reconnecting: return QStringLiteral("reconnecting");
    case State::Error: return QStringLiteral("error");
    }
    return {};
}

QString SourceState::label() const
{
    switch (m_state) {
    case State::Stopped: return tr("Arrêtée");
    case State::Waiting: return m_attempts > 0 ? tr("En attente du téléphone (reconnexion %1)").arg(m_attempts) : tr("En attente du téléphone");
    case State::Live: return tr("En direct");
    case State::Stalled: return tr("Image figée");
    case State::Lost: return tr("Signal perdu");
    case State::Reconnecting: return m_reason.isEmpty() ? tr("Signal perdu — reconnexion") : tr("Reconnexion : %1").arg(m_reason);
    case State::Error: return tr("Erreur : %1").arg(m_reason);
    }
    return {};
}

} // namespace lyne
