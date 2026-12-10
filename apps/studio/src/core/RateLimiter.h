#pragma once

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QString>

namespace lyne {

// Limite le nombre d'événements par clé (une adresse source, par exemple)
// sur une fenêtre glissante. Sert à freiner les essais de jumelage et
// d'authentification répétés.
class RateLimiter
{
public:
    RateLimiter(int maxEvents, int windowSeconds)
        : m_maxEvents(maxEvents)
        , m_windowMs(qint64(windowSeconds) * 1000)
    {
    }

    // Vrai si un événement de plus est permis maintenant ; il est alors compté.
    bool allow(const QString &key, const QDateTime &now = QDateTime::currentDateTimeUtc())
    {
        const qint64 time = now.toMSecsSinceEpoch();
        QList<qint64> &events = m_events[key];
        while (!events.isEmpty() && events.constFirst() <= time - m_windowMs)
            events.removeFirst();
        if (events.size() >= m_maxEvents)
            return false;
        events.append(time);
        if (m_events.size() > 4096)
            prune(time);
        return true;
    }

    // Vrai si la clé a épuisé son quota, sans rien compter.
    bool isBlocked(const QString &key, const QDateTime &now = QDateTime::currentDateTimeUtc()) const
    {
        const auto it = m_events.constFind(key);
        if (it == m_events.constEnd())
            return false;
        const qint64 limit = now.toMSecsSinceEpoch() - m_windowMs;
        int recent = 0;
        for (const qint64 time : it.value())
            recent += time > limit ? 1 : 0;
        return recent >= m_maxEvents;
    }

    void clear() { m_events.clear(); }

private:
    void prune(qint64 time)
    {
        for (auto it = m_events.begin(); it != m_events.end();) {
            if (it.value().isEmpty() || it.value().constLast() <= time - m_windowMs)
                it = m_events.erase(it);
            else
                ++it;
        }
    }

    int m_maxEvents;
    qint64 m_windowMs;
    QHash<QString, QList<qint64>> m_events;
};

} // namespace lyne
