/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A display whose monitor went away leaves the desktop before the others take the mode their driver set
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ntifs.h>
#include "subsystems/win/win32k/user/ntuser/display.c"
#include "subsystems/win/win32k/gdi/eng/displayattach.h"
#include <hostrt.h>
#include "win32k_displays.h"

BOOLEAN gbConsoleSession;
PPDEVOBJ gppdevDetached;

VOID NTAPI UserWakeDesktopThread(PUSER_SESSION Session) { }
NTSTATUS NTAPI RegOpenKey(LPCWSTR Name, PHKEY Key) { return STATUS_OBJECT_NAME_NOT_FOUND; }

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
    HOST_CHECK_MSG(ReleasesBeforeList != 0, "%s: a new device was looked for while a removed one had its name", Case);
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

static VOID RunOnlyDisplay(const char *Case, ULONG Gone, ULONG Others, ULONG NewDisplay)
{
    ULONG i;

    ForgetLayouts();
    StartDesktop(1);
    GlobalPdev.pGraphicsDevice = &Devices[Gone];
    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        SourceOn[i] = i == Gone || ((Others >> i) & 1);
        Devices[i].StateFlags = i == Gone ? DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE : 0;
        if (!SourceOn[i])
            Devices[i].szWinDeviceName[0] = 0;
    }
    Removed[Gone] = TRUE;
    gbConsoleSession = TRUE;
    gUserDisplayDetachPending = 1;
    co_UserProcessDisplayConfigurationUpdate();
    HOST_CHECK(gUserDisplayDetachPending == 0);
    HOST_CHECK_MSG(gpmdev->cDev == 1, "%s: %u displays on the desktop", Case, gpmdev->cDev);
    HOST_CHECK_MSG(DesktopDisplay(NewDisplay) != NULL, "%s: the desktop is not on display %u", Case, NewDisplay);
    HOST_CHECK_MSG(((Devices[Gone].StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) != 0) == (NewDisplay == Gone), "%s: flags %#x", Case, (ULONG)Devices[Gone].StateFlags);
    CheckNothingHeld();
}

static VOID RunDisabledDisplay(VOID)
{
    UNICODE_STRING Name;
    DEVMODEW Mode;

    ForgetLayouts();
    StartDesktop(1);
    GlobalPdev.pGraphicsDevice = &Devices[0];
    RtlInitUnicodeString(&Name, Devices[0].szWinDeviceName);
    Mode = Modes[0][1];
    gUserDisplayConfigurationPending = 0;
    FailSwitch = TRUE;
    HOST_CHECK(IntChangeDisplaySettings(&Name, &Mode, CDS_RESET, FALSE) == DISP_CHANGE_FAILED);
    HOST_CHECK(GlobalPdev.flFlags & PDEV_DISABLED);
    HOST_CHECK_MSG(gUserDisplayConfigurationPending == 1 && Devices[0].lMonitorEvent != 0, "nothing brings the display back");

    FailSwitch = FALSE;
    co_UserProcessDisplayConfigurationUpdate();
    HOST_CHECK_MSG(!(GlobalPdev.flFlags & PDEV_DISABLED), "the display stays without a mode");
    HOST_CHECK(gUserDisplayConfigurationPending == 0 && Devices[0].lMonitorEvent == 0);
    CheckNothingHeld();

    FailSwitch = TRUE;
    HOST_CHECK(IntChangeDisplaySettings(&Name, &Mode, CDS_RESET, FALSE) == DISP_CHANGE_FAILED);
    co_UserProcessDisplayConfigurationUpdate();
    co_UserProcessDisplayConfigurationUpdate();
    HOST_CHECK_MSG(gUserDisplayConfigurationPending == 0, "a display that never works is tried without end");
    FailSwitch = FALSE;
    Devices[0].lMonitorEvent = 0;
    CheckNothingHeld();
}

static VOID CheckRemovalActions(VOID)
{
    HOST_CHECK(!EngpRemovalMovesDesktop(FALSE, 1) && !EngpRemovalDetachesDisplay(FALSE, 2));
    HOST_CHECK(EngpRemovalMovesDesktop(TRUE, 1) && !EngpRemovalDetachesDisplay(TRUE, 1));
    HOST_CHECK(!EngpRemovalMovesDesktop(TRUE, 2) && EngpRemovalDetachesDisplay(TRUE, 2));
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
    RunOnlyDisplay("the first display goes and the second stays", 0, 2, 1);
    RunOnlyDisplay("the second display goes and the first stays", 1, 1, 0);
    RunOnlyDisplay("the first display goes and two stay", 0, 6, 1);
    RunOnlyDisplay("the last display goes and nothing stays", 0, 0, 0);
    RunDisabledDisplay();
    CheckRemovalActions();
    ForgetLayouts();
    return HOST_CHECK_DONE();
}
