#include "presentation/MotionGuard.h"

#include "core/Journal.h"
#include "data/Library.h"

namespace lyne {

MotionGuard::MotionGuard(Library *library, QObject *parent)
    : QObject(parent)
    , m_library(library)
{
    if (m_library && m_library->isOpen())
        m_enabled = m_library->setting(QStringLiteral("motion.enabled"), QStringLiteral("1")) != QLatin1String("0");
}

void MotionGuard::setEnabled(bool enabled)
{
    if (enabled == m_enabled)
        return;
    m_enabled = enabled;
    if (m_library && m_library->isOpen())
        m_library->setSetting(QStringLiteral("motion.enabled"), enabled ? QStringLiteral("1") : QStringLiteral("0"));
    if (enabled) {
        // Rallumées par l'opérateur : on repart d'une mesure neuve.
        m_degraded = false;
        m_recent.clear();
    }
    logInfo(QStringLiteral("animations"), enabled ? tr("Animations des titres activées.")
                                                  : tr("Animations des titres désactivées : les titres s'affichent immobiles."));
    emit changed();
}

QString MotionGuard::statusText() const
{
    if (!m_enabled)
        return tr("Animations désactivées : les titres s'affichent immobiles.");
    if (m_degraded)
        return tr("Secours statique : la sortie ralentissait pendant une animation, les titres s'affichent immobiles.");
    return tr("Animations actives.");
}

void MotionGuard::animationStarted()
{
    ++m_running;
    if (m_running == 1) {
        m_recent.clear();   // chaque animation est jugée sur ses propres images
        emit animatingChanged();
    }
}

void MotionGuard::animationFinished()
{
    if (m_running == 0)
        return;
    --m_running;
    if (m_running == 0)
        emit animatingChanged();
}

void MotionGuard::reportFrame(double seconds)
{
    if (!isActive() || m_running == 0 || seconds <= 0.0)
        return;
    m_recent.append(seconds > kSlowFrameSeconds);
    while (m_recent.size() > kWindow)
        m_recent.removeFirst();
    if (m_recent.count(true) < kSlowFramesToDegrade)
        return;

    m_degraded = true;
    m_recent.clear();
    logWarning(QStringLiteral("animations"),
               tr("La sortie ralentissait pendant une animation : les animations sont suspendues, les titres s'affichent immobiles."));
    emit changed();
    emit notice(QStringLiteral("warning"),
                tr("Animations suspendues : la sortie ralentissait. Les titres s'affichent immobiles ; « Animations » permet de réessayer."));
}

void MotionGuard::restore()
{
    if (!m_degraded)
        return;
    m_degraded = false;
    m_recent.clear();
    logInfo(QStringLiteral("animations"), tr("Animations réessayées à la demande de l'opérateur."));
    emit changed();
}

} // namespace lyne
