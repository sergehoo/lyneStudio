// Alimentation des écrans sur macOS : assertions de IOKit.

#include "core/PowerAssertion.h"

#import <ApplicationServices/ApplicationServices.h>
#import <Foundation/Foundation.h>
#import <IOKit/pwr_mgt/IOPMLib.h>

namespace lyne::native {

bool displaySleepInhibitionSupported()
{
    return true;
}

quint32 inhibitDisplaySleep(const QString &reason)
{
    IOPMAssertionID assertion = kIOPMNullAssertionID;
    // « PreventUserIdleDisplaySleep » : l'écran ne s'éteint pas pour inactivité, ce qui
    // empêche aussi la mise en veille du poste pour la même raison. L'utilisateur garde
    // la main : fermer le capot ou demander la veille reste possible.
    const IOReturn status = IOPMAssertionCreateWithName(kIOPMAssertionTypePreventUserIdleDisplaySleep, kIOPMAssertionLevelOn,
                                                        (__bridge CFStringRef)reason.toNSString(), &assertion);
    return status == kIOReturnSuccess ? quint32(assertion) : 0;
}

void releaseDisplaySleep(quint32 assertion)
{
    if (assertion != 0)
        IOPMAssertionRelease(IOPMAssertionID(assertion));
}

bool wakeDisplays(const QString &reason)
{
    IOPMAssertionID activity = kIOPMNullAssertionID;
    const IOReturn status = IOPMAssertionDeclareUserActivity((__bridge CFStringRef)reason.toNSString(), kIOPMUserActiveLocal, &activity);
    if (status != kIOReturnSuccess)
        return false;
    // Le rallumage est demandé ; c'est la demande de maintien qui garde ensuite les écrans allumés.
    IOPMAssertionRelease(activity);
    return true;
}

double secondsSinceUserInput()
{
    return CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateCombinedSessionState, kCGAnyInputEventType);
}

} // namespace lyne::native
