#pragma once

#include <QList>
#include <QString>

namespace lyne {

// La vie d'une source réseau (un téléphone en SRT), réglée sur une horloge donnée : pure, sans fil ni réseau, pour
// être essayée. Le récepteur lui dit ce qui arrive (écoute ouverte, image reçue, connexion perdue, erreur) ; elle dit
// dans quel état est la source, ce que les sorties montrent, et quand rouvrir l'écoute.
class SourceState
{
public:
    enum class State { Stopped, Waiting, Live, Stalled, Lost, Reconnecting, Error };
    struct Thresholds {
        qint64 stallMs = 500;                            // plus d'image depuis : figée (la dernière image reste)
        qint64 lostMs = 3000;                            // plus d'image depuis : perdue (les sorties ne la montrent plus)
        QList<qint64> backoffMs { 500, 1000, 2000, 4000, 5000 };   // attentes avant de rouvrir l'écoute
    };

    SourceState();
    explicit SourceState(const Thresholds &thresholds);

    void start(qint64 now);                              // écoute ouverte : en attente du téléphone
    void frame(qint64 now);                              // une image décodée : en direct
    void tick(qint64 now);                               // le temps passe : figée, puis perdue
    void disconnected(qint64 now);                       // connexion coupée : on rouvrira l'écoute après une attente
    void failed(qint64 now, const QString &reason, bool fatal);   // fatale (port pris, mot de passe) : arrêt, raison dite
    bool retryDue(qint64 now) const;
    void retrying(qint64 now);                           // écoute rouverte : en attente, une tentative de plus
    void stop();

    State state() const { return m_state; }
    QString name() const;                                // « waiting », « live »… (interface, journal)
    QString label() const;                               // en clair, en français
    QString reason() const { return m_reason; }
    int attempts() const { return m_attempts; }
    int frames() const { return m_frames; }
    qint64 nextRetryAt() const { return m_nextRetryAt; }
    qint64 lastFrameAt() const { return m_lastFrameAt; }
    // Les sorties montrent la dernière image tant qu'elle n'est pas perdue (coupure brève : image figée, pas de noir).
    bool visibleAt(qint64 now) const;

private:
    Thresholds m_thresholds;
    State m_state = State::Stopped;
    QString m_reason;
    int m_attempts = 0;
    int m_frames = 0;
    qint64 m_lastFrameAt = -1;
    qint64 m_nextRetryAt = -1;
};

} // namespace lyne
