#pragma once

#include <QString>

// Ce que Lyne demande au système pour l'alimentation des écrans. Une
// implémentation par plateforme ; ailleurs que sur macOS, rien n'est écrit :
// les fonctions disent qu'elles ne savent pas faire, sans prétendre.

namespace lyne::native {

bool displaySleepInhibitionSupported();

// Demande au système de ne pas mettre les écrans en veille pour inactivité.
// Renvoie un identifiant non nul à rendre à releaseDisplaySleep(), ou 0 si le
// système a refusé ou si la plateforme n'a pas d'implémentation.
quint32 inhibitDisplaySleep(const QString &reason);
void releaseDisplaySleep(quint32 assertion);

// Rallume les écrans s'ils sont en veille, comme le ferait un geste de
// l'utilisateur. Constat du 10 décembre 2026 : empêcher la veille ne rallume
// pas un écran déjà éteint. Renvoie false si le système a refusé ou si la
// plateforme n'a pas d'implémentation. Ne déverrouille rien.
bool wakeDisplays(const QString &reason);

// Secondes écoulées depuis le dernier geste de l'utilisateur (clavier,
// souris, pavé tactile), ou une valeur négative si le système ne le dit pas.
// Sert au diagnostic : c'est cette inactivité qui déclenche la veille.
double secondsSinceUserInput();

} // namespace lyne::native
