#pragma once

#include <QList>
#include <QtGlobal>

#include <optional>

namespace lyne {

// File de lecture d'une source réseau : les images arrivent par à-coups (Wi-Fi) ; elles sont montrées au rythme de
// leur horodatage, avec un petit retard constant qui absorbe la gigue. Si le retard s'accumule (rafale, dérive
// d'horloge), les plus anciennes sont sautées pour rattraper ; une image n'est jamais montrée après une plus récente.
// Pure : horodatages et horloge en millisecondes, fournis par l'appelant.
class FrameQueue
{
public:
    struct Entry {
        qint64 pts = 0;   // horloge de la source
        int id = 0;       // l'image elle-même est gardée par l'appelant
    };

    explicit FrameQueue(qint64 delayMs = 80, int maxFrames = 4);

    void push(qint64 pts, int id, qint64 now);
    // L'image à montrer maintenant : la plus récente dont l'heure est venue (les plus anciennes sont sautées).
    std::optional<Entry> take(qint64 now);
    void reset();                         // après une coupure : nouvelle base de temps

    int size() const { return int(m_entries.size()); }
    int dropped() const { return m_dropped; }
    qint64 showAt(qint64 pts) const { return m_baseNow + m_delayMs + (pts - m_basePts); }

private:
    qint64 m_delayMs;
    int m_maxFrames;
    QList<Entry> m_entries;               // rangées par horodatage
    bool m_based = false;
    qint64 m_basePts = 0;
    qint64 m_baseNow = 0;
    qint64 m_lastShownPts = 0;
    bool m_shown = false;
    int m_dropped = 0;
};

} // namespace lyne
