/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The display passes from the boot screen to the desktop when the first window is shown
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "composep.h"
#include <ndk/inbvfuncs.h>

VOID
NTAPI
InbvNotifyDisplayOwnershipChange(
    _In_ BOOLEAN DisplayOwned);

typedef struct _W32K_BOOT_DISPLAY_SESSION
{
    BOOLEAN Released;
} W32K_BOOT_DISPLAY_SESSION, *PW32K_BOOT_DISPLAY_SESSION;

W32K_DEFINE_SESSION_PART(W32kBootDisplaySession, W32K_BOOT_DISPLAY_SESSION, NULL);

#define W32kBootDisplayOf() W32K_FULL_SESSION(W32kBootDisplaySession, W32K_BOOT_DISPLAY_SESSION)

BOOLEAN
W32kBootScreenShown(VOID)
{
    return InbvCheckDisplayOwnership();
}

VOID
W32kReleaseBootDisplay(VOID)
{
    PW32K_BOOT_DISPLAY_SESSION State = W32kBootDisplayOf();
    PW32K_DESKTOP Desktop;
    PW32K_WINDOW Window;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (State->Released)
        return;
    State->Released = TRUE;

    if (InbvCheckDisplayOwnership())
        InbvNotifyDisplayOwnershipChange(FALSE);
    W32kKeepBootScreenWallpaper();

    Desktop = W32kGetInputDesktop();
    Window = (Desktop != NULL) ? W32kGetDesktopWindow(Desktop) : NULL;
    if (Window != NULL)
        W32kRedrawWindow(Window, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    W32kRefreshScreenPointer(TRUE);
}

/* The first top-level window a user can see ends the boot screen; the compositor's own windows show nothing */
VOID
W32kReleaseBootDisplayToWindow(
    _In_ PW32K_WINDOW Window)
{
    PW32K_DESKTOP Input = W32kGetInputDesktop();

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window->Style & WS_VISIBLE);

    if ((Window->Style & WS_MINIMIZE) || Window->Parent == NULL || !(Window->Parent->Flags & W32K_WINDOW_DESKTOP))
        return;
    if (Input == NULL || Window->Desktop == NULL || Window->Desktop->WindowStation != Input->WindowStation)
        return;
    if (Window->Thread != NULL && Window->Thread->Process->Process == W32kComposeState()->Compositor)
        return;
    W32kReleaseBootDisplay();
}
