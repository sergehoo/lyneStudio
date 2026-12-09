#pragma once

class QWindow;

namespace lyne::native {

// Place une fenêtre de sortie au-dessus de la barre de menus, du Dock et des
// autres fenêtres de l'écran visé, et l'empêche de disparaître quand
// l'application perd le focus. Sur les plateformes sans implémentation
// dédiée, la fonction ne fait rien et renvoie false : la fenêtre garde alors
// le comportement standard de Qt (Qt::WindowStaysOnTopHint).
bool elevateToPresentationLevel(QWindow *window);

// Niveau natif de la fenêtre (NSWindow.level sur macOS), ou -1 si inconnu.
// Sert au diagnostic et aux autotests.
long windowLevel(QWindow *window);

} // namespace lyne::native
