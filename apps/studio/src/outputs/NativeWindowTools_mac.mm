#include "outputs/NativeWindowTools.h"

#include <QWindow>

#import <AppKit/AppKit.h>

namespace lyne::native {

namespace {
NSWindow *nativeWindow(QWindow *window)
{
    if (!window || !window->handle())
        return nil;
    NSView *view = (__bridge NSView *)reinterpret_cast<void *>(window->winId());
    return view.window;
}
} // namespace

bool elevateToPresentationLevel(QWindow *window)
{
    NSWindow *nsWindow = nativeWindow(window);
    if (!nsWindow)
        return false;

    // Niveau « économiseur d'écran » : au-dessus de la barre de menus et du
    // Dock, pour qu'aucun élément du système ne recouvre la sortie publique.
    nsWindow.level = NSScreenSaverWindowLevel;
    nsWindow.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces
        | NSWindowCollectionBehaviorStationary
        | NSWindowCollectionBehaviorFullScreenAuxiliary
        | NSWindowCollectionBehaviorIgnoresCycle;
    nsWindow.hidesOnDeactivate = NO;
    nsWindow.hasShadow = NO;
    [nsWindow orderFrontRegardless];
    return true;
}

long windowLevel(QWindow *window)
{
    NSWindow *nsWindow = nativeWindow(window);
    return nsWindow ? long(nsWindow.level) : -1;
}

bool isMainDisplayAsleep()
{
    return CGDisplayIsAsleep(CGMainDisplayID());
}

} // namespace lyne::native
