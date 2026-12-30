/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A display whose monitor went away leaves the desktop before the others take the mode their driver set
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ntifs.h>
#include "subsystems/win/win32k/user/ntuser/display.c"
#include <hostrt.h>
#include "win32k_displays.h"

PPDEVOBJ gppdevDetached;
BOOLEAN gbConsoleSession = TRUE;
BOOLEAN EngpIsDisconnectedGraphicsDevice(PGRAPHICS_DEVICE pGraphicsDevice) { return FALSE; }
VOID NTAPI EngpReleaseDisconnectedGraphicsDevice(VOID) { }

static VOID ForgetLayouts(VOID)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(gapDisplayLayouts); i++)
    {
        if (gapDisplayLayouts[i] != NULL)
            ExFreePoolWithTag(gapDisplayLayouts[i], USERTAG_DISPLAYINFO);
        gapDisplayLayouts[i] = NULL;
    }
    giNextDisplayLayout = 0;
}

static VOID Run(const char *Case, ULONG Displays, ULONG LostMask, ULONG NewWidth)
{
    ULONG i, Staying = 0;

    ForgetLayouts();
    StartDesktop(Displays);
    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        Lost[i] = (LostMask >> i) & 1;
        Staying += i < Displays && !Lost[i];
    }
    DriverModes[0].VisScreenWidth = NewWidth;
    gUserDisplayConfigurationPending = 1;
    co_UserProcessDisplayConfigurationUpdate();

    HOST_CHECK_MSG(FailedModeSets == 0, "%s: %u mode changes failed", Case, FailedModeSets);
    HOST_CHECK_MSG((ModeSets != 0) == (NewWidth != 1360), "%s: %u mode changes", Case, ModeSets);
    HOST_CHECK_MSG(gpmdev->cDev == Staying, "%s: %u displays on the desktop", Case, gpmdev->cDev);
    HOST_CHECK_MSG(DesktopDisplay(0) != NULL && DesktopDisplay(0)->pdmwDev->dmPelsWidth == NewWidth, "%s: the first display has its new mode", Case);
    if (LostMask != 0)
    {
        HOST_CHECK_MSG(gapDisplayLayouts[0] != NULL && gapDisplayLayouts[0]->cDisplays == Displays &&
                       gapDisplayLayouts[0]->aDisplay[0].dm.dmPelsWidth == 1360, "%s: the layout before the change is remembered", Case);
    }
    else
    {
        HOST_CHECK_MSG(gapDisplayLayouts[0] == NULL, "%s: no layout is remembered", Case);
    }
    HOST_CHECK(gUserDisplayConfigurationPending == 0);
    CheckNothingHeld();
}

/* A device about to be removed leaves the desktop even when no other display has a monitor */
static VOID RunRemoval(const char *Case, ULONG Displays, ULONG LostMask, ULONG RemovedMask, ULONG StayMask)
{
    ULONG i, Staying = 0;

    ForgetLayouts();
    StartDesktop(Displays);
    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        Lost[i] = (LostMask >> i) & 1;
        Removed[i] = (RemovedMask >> i) & 1;
        Staying += (StayMask >> i) & 1;
    }
    HOST_CHECK_MSG(UserDetachDisplaysRearranged(NULL) == (Staying != Displays), "%s: a display left", Case);
    HOST_CHECK_MSG(gpmdev->cDev == Staying, "%s: %u displays on the desktop", Case, gpmdev->cDev);
    for (i = 0; i < Displays; i++)
        HOST_CHECK_MSG((DesktopDisplay(i) != NULL) == ((StayMask >> i) & 1), "%s: display %u", Case, i);
    CheckNothingHeld();
}

int main(void)
{
    ULONG i;

    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        AddMode(i, 1360, 765);
        AddMode(i, 1024, 765);
    }
    Run("no monitor leaves", 2, 0, 1360);
    Run("a new mode", 2, 0, 1024);
    Run("the second monitor leaves", 2, 2, 1360);
    Run("the second monitor leaves, the first has a new mode", 2, 2, 1024);
    Run("the third monitor leaves, the first has a new mode", 3, 4, 1024);
    Run("two monitors leave, the first has a new mode", 3, 6, 1024);
    RunRemoval("the second device goes, the first has no monitor", 2, 1, 2, 1);
    RunRemoval("the first device goes, the second has no monitor", 2, 2, 1, 2);
    RunRemoval("the third device goes, the others have no monitor", 3, 3, 4, 1);
    RunRemoval("the second device goes, the first has a monitor", 2, 0, 2, 1);
    RunRemoval("no monitor is left and no device goes", 2, 3, 0, 3);
    RunRemoval("every device goes", 2, 0, 3, 3);
    CancelRemovalAfterRead = TRUE;
    RunRemoval("the second removal is cancelled after it was observed", 2, 1, 2, 1);
    HOST_CHECK(!Removed[1]);
    CancelRemovalAfterRead = FALSE;
    ForgetLayouts();
    return HOST_CHECK_DONE();
}
