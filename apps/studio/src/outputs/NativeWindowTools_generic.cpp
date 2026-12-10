#include "outputs/NativeWindowTools.h"

// Implémentation neutre (Windows, Linux) : Qt::WindowStaysOnTopHint et la
// fenêtre sans bordure aux dimensions de l'écran suffisent comme point de
// départ. À valider sur Windows avant d'annoncer la prise en charge.

namespace lyne::native {

bool elevateToPresentationLevel(QWindow *)
{
    return false;
}

long windowLevel(QWindow *)
{
    return -1;
}

bool isMainDisplayAsleep()
{
    return false;
}

} // namespace lyne::native
