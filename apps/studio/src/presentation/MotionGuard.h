#pragma once

#include <QList>
#include <QObject>
#include <QString>

namespace lyne {

class Library;

// Garde-fou des animations de titres. Une animation ne vaut jamais une sortie qui
// saccade : pendant qu'un titre s'anime, la sortie de l'Assemblée dit combien de
// temps a pris chaque image ; si elles sont durablement trop lentes, les
// animations sont suspendues et les titres s'affichent d'un coup, immobiles — le
// secours statique. L'opérateur en est averti, peut réessayer, ou couper lui-même
// les animations pour tout le service.
class MotionGuard : public QObject
{
    Q_OBJECT
    // Choix de l'opérateur, gardé sur le poste.
    Q_PROPERTY(bool enabled READ isEnabled WRITE setEnabled NOTIFY changed)
    // Secours statique enclenché par la mesure : la sortie ralentissait.
    Q_PROPERTY(bool degraded READ isDegraded NOTIFY changed)
    // Les animations se jouent-elles ? (voulues, et pas suspendues)
    Q_PROPERTY(bool active READ isActive NOTIFY changed)
    // Une animation est en cours sur la sortie : c'est le moment de mesurer.
    Q_PROPERTY(bool animating READ isAnimating NOTIFY animatingChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)

public:
    explicit MotionGuard(Library *library = nullptr, QObject *parent = nullptr);

    bool isEnabled() const { return m_enabled; }
    void setEnabled(bool enabled);
    bool isDegraded() const { return m_degraded; }
    bool isActive() const { return m_enabled && !m_degraded; }
    bool isAnimating() const { return m_running > 0; }
    QString statusText() const;

    // Une animation commence ou finit sur la sortie de l'Assemblée.
    Q_INVOKABLE void animationStarted();
    Q_INVOKABLE void animationFinished();
    // Durée, en secondes, de l'image que la sortie vient de dessiner.
    Q_INVOKABLE void reportFrame(double seconds);
    // Lève le secours statique : les animations sont réessayées.
    Q_INVOKABLE void restore();

    // Une image est lente au-delà de 50 ms (moins de 20 images par seconde). Le secours s'enclenche
    // quand 12 des 30 dernières images l'ont été : un à-coup isolé ne suffit pas.
    static constexpr double kSlowFrameSeconds = 0.050;
    static constexpr int kWindow = 30;
    static constexpr int kSlowFramesToDegrade = 12;

signals:
    void changed();
    void animatingChanged();
    void notice(const QString &level, const QString &text);

private:
    Library *m_library = nullptr;
    bool m_enabled = true;
    bool m_degraded = false;
    int m_running = 0;
    QList<bool> m_recent;   // les dernières images : lentes ou non
};

} // namespace lyne
