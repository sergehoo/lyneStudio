#include "core/DisplayAwake.h"

#include "core/Journal.h"
#include "core/PowerAssertion.h"

namespace lyne {

namespace {
const QString kCategory = QStringLiteral("écrans");
}

QString DisplayAwake::assertionName()
{
    // ASCII seulement : ce texte est relu tel quel dans la sortie de « pmset ».
    return QStringLiteral("Lyne Studio : sortie ouverte ou service a l'antenne");
}

DisplayAwake::DisplayAwake(QObject *parent)
    : QObject(parent)
{
}

DisplayAwake::~DisplayAwake()
{
    native::releaseDisplaySleep(m_assertion);
}

bool DisplayAwake::isSupported() const
{
    return native::displaySleepInhibitionSupported();
}

QString DisplayAwake::statusText() const
{
    if (!m_needed)
        return {};
    if (isActive())
        return tr("Veille des écrans empêchée");
    return isSupported()
        ? tr("Le système a refusé de garder les écrans allumés : réglez la veille de l'écran sur « Jamais » le temps du direct.")
        : tr("Lyne ne sait pas empêcher la veille des écrans sur cette plateforme : réglez-la sur « Jamais » le temps du direct.");
}

void DisplayAwake::setNeeded(bool needed)
{
    if (needed == m_needed)
        return;
    m_needed = needed;
    if (needed) {
        m_assertion = native::inhibitDisplaySleep(assertionName());
        // Un écran déjà en veille ne se rallume pas tout seul : on le demande (direct lancé depuis une télécommande, par exemple).
        native::wakeDisplays(assertionName());
        if (isActive())
            logInfo(kCategory, tr("Veille des écrans empêchée : une sortie est ouverte ou un service est à l'antenne."));
        else
            logWarning(kCategory, statusText());
    } else {
        if (isActive())
            logInfo(kCategory, tr("Veille des écrans de nouveau permise : plus de sortie ouverte ni de service à l'antenne."));
        native::releaseDisplaySleep(m_assertion);
        m_assertion = 0;
    }
    emit changed();
}

} // namespace lyne
