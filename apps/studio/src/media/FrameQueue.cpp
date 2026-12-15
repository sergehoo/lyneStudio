#include "media/FrameQueue.h"

#include <algorithm>

namespace lyne {

FrameQueue::FrameQueue(qint64 delayMs, int maxFrames)
    : m_delayMs(delayMs)
    , m_maxFrames(qMax(1, maxFrames))
{
}

void FrameQueue::reset()
{
    m_entries.clear();
    m_based = false;
    m_shown = false;
}

void FrameQueue::push(qint64 pts, int id, qint64 now)
{
    // Horodatage qui recule (source redémarrée) : nouvelle base de temps.
    if (m_based && m_shown && pts < m_lastShownPts - 1000)
        reset();
    if (m_shown && pts <= m_lastShownPts) {
        ++m_dropped;   // plus ancienne que ce qui est déjà montré : jamais
        return;
    }
    if (!m_based) {
        m_based = true;
        m_basePts = pts;
        m_baseNow = now;
    }
    // Une image qui arrive après son heure décale la base : le retard constant reste celui du réglage.
    if (now > showAt(pts))
        m_baseNow = now - m_delayMs - (pts - m_basePts);
    const auto at = std::upper_bound(m_entries.begin(), m_entries.end(), pts, [](qint64 value, const Entry &entry) { return value < entry.pts; });
    m_entries.insert(at, { pts, id });
    while (m_entries.size() > m_maxFrames) {
        m_entries.removeFirst();   // rafale ou dérive : on rattrape en sautant les plus anciennes
        ++m_dropped;
    }
    // Le retard ne doit jamais s'accumuler : si la plus récente partirait plus d'une image après le retard réglé, la
    // base avance (la gigue ordinaire, de l'ordre de la durée d'une image, ne la déplace pas).
    const qint64 excess = showAt(m_entries.constLast().pts) - (now + m_delayMs);
    if (excess > 40)
        m_baseNow -= excess;
}

std::optional<FrameQueue::Entry> FrameQueue::take(qint64 now)
{
    std::optional<Entry> due;
    while (!m_entries.isEmpty() && showAt(m_entries.constFirst().pts) <= now) {
        if (due)
            ++m_dropped;   // une plus récente est déjà due : celle-ci est sautée
        due = m_entries.takeFirst();
    }
    if (due) {
        m_lastShownPts = due->pts;
        m_shown = true;
    }
    return due;
}

} // namespace lyne
