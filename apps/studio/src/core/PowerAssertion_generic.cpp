#include "core/PowerAssertion.h"

// Aucune implémentation hors macOS pour l'instant (sous Windows, ce serait
// SetThreadExecutionState). Lyne le dit à l'opérateur plutôt que de laisser
// croire que la veille est empêchée.

namespace lyne::native {

bool displaySleepInhibitionSupported()
{
    return false;
}

quint32 inhibitDisplaySleep(const QString &)
{
    return 0;
}

void releaseDisplaySleep(quint32)
{
}

bool wakeDisplays(const QString &)
{
    return false;
}

double secondsSinceUserInput()
{
    return -1.0;
}

} // namespace lyne::native
