/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A display without saved settings joins the desktop again when its monitor comes back
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ntifs.h>
#include "subsystems/win/win32k/user/ntuser/display.c"
#include <hostrt.h>
#include "win32k_displays.h"

/* No display has settings in the registry */
NTSTATUS NTAPI RegOpenKey(LPCWSTR Name, PHKEY Key) { return STATUS_OBJECT_NAME_NOT_FOUND; }

BOOL NTAPI MDEVOBJ_bNewDisplayMode(PMDEVOBJ pmdev, PGRAPHICS_DEVICE pGraphicsDevice, PDEVMODEW pdm)
{
    ULONG i;

    pdm->dmPosition.x = pdm->dmPosition.y = 0;
    for (i = 0; i < pmdev->cDev; i++)
        pdm->dmPosition.x += (LONG)pmdev->dev[i].ppdev->pdmwDev->dmPelsWidth;
    pdm->dmFields |= DM_POSITION;
    return TRUE;
}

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

static VOID Update(VOID)
{
    gUserDisplayConfigurationPending = 1;
    co_UserProcessDisplayConfigurationUpdate();
    HOST_CHECK(gUserDisplayConfigurationPending == 0);
}

static VOID SetLost(ULONG LostMask)
{
    ULONG i;

    for (i = 0; i < DISPLAY_COUNT; i++)
        Lost[i] = (LostMask >> i) & 1;
    Update();
}

static VOID CheckDesktop(const char *Case, ULONG DisplayMask)
{
    ULONG i;

    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        PPDEVOBJ ppdev = DesktopDisplay(i);
        BOOL Expected = (DisplayMask >> i) & 1;

        HOST_CHECK_MSG((ppdev != NULL) == Expected, "%s: display %u is %s the desktop", Case, i, ppdev ? "on" : "off");
        if (ppdev == NULL || !Expected)
            continue;
        HOST_CHECK_MSG(ppdev->pdmwDev->dmPosition.x == (LONG)(i * 1360) && ppdev->pdmwDev->dmPelsWidth == 1360,
                       "%s: display %u is %u wide at %d", Case, i, (ULONG)ppdev->pdmwDev->dmPelsWidth, (int)ppdev->pdmwDev->dmPosition.x);
        HOST_CHECK_MSG(SourceOn[i], "%s: the source of display %u is on", Case, i);
    }
    HOST_CHECK_MSG(Devices[0].StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE, "%s: the first display is the main one", Case);
    HOST_CHECK_MSG(FailedModeSets == 0, "%s: %u mode changes failed", Case, FailedModeSets);
    CheckNothingHeld();
}

static VOID Start(ULONG Displays)
{
    ULONG i;

    for (i = 0; i < DISPLAY_COUNT; i++)
        Unarranged[i] = i != 0 && i < Displays;
    ForgetLayouts();
    StartDesktop(Displays);
}

static VOID TestReturn(const char *Case, ULONG Displays, ULONG LostMask)
{
    ULONG All = (1 << Displays) - 1, Round, i;

    Start(Displays);
    for (Round = 0; Round < 2; Round++)
    {
        SetLost(LostMask);
        CheckDesktop(Case, All & ~LostMask);
        for (i = 0; i < Displays; i++)
            HOST_CHECK_MSG(SourceOn[i] == !((LostMask >> i) & 1), "%s: source %u is %s", Case, i, SourceOn[i] ? "on" : "off");
        SetLost(0);
        CheckDesktop(Case, All);
    }
    for (i = 0; i < Displays; i++)
        HOST_CHECK_MSG(((LostMask >> i) & 1) || SourceChanges[i] == 0, "%s: source %u was switched %u times", Case, i, SourceChanges[i]);
}

/* The output a display drives after the return can lead to another monitor */
static VOID TestOtherMonitor(VOID)
{
    Start(2);
    SetLost(2);
    CheckDesktop("another monitor", 1);
    Modes[1][0].dmPelsWidth = 1920;
    SetLost(0);
    HOST_CHECK_MSG(DesktopDisplay(1) != NULL && DesktopDisplay(1)->pdmwDev->dmPelsWidth == 1920 &&
                   DesktopDisplay(1)->pdmwDev->dmPosition.x == 1360, "another monitor: the display takes a mode of it");
    CheckNothingHeld();
    Modes[1][0].dmPelsWidth = 1360;
}

static VOID TestFailedAttach(VOID)
{
    Start(2);
    SetLost(2);
    FailAttach = TRUE;
    SetLost(0);
    CheckDesktop("the display cannot join", 1);
    FailAttach = FALSE;
    Update();
    CheckDesktop("the display joins with the next update", 3);
}

static VOID TestKeptOff(VOID)
{
    ULONG Changes;

    Start(2);
    SetLost(2);
    Devices[1].bLeftThisSession = TRUE;
    Changes = SourceChanges[1];
    SetLost(0);
    CheckDesktop("taken off for the session", 1);
    HOST_CHECK_MSG(SourceChanges[1] == Changes && !SourceOn[1], "a display taken off for the session stays off");
}

/* A trial changes nothing, neither on the desktop nor on the outputs */
static VOID TestTrial(VOID)
{
    ULONG Changes;

    Start(2);
    SetLost(2);
    Lost[1] = FALSE;
    Changes = SourceChanges[1];
    HOST_CHECK(UserApplyStoredDisplaySettings(CDS_TEST, FALSE) == DISP_CHANGE_SUCCESSFUL);
    CheckDesktop("a trial", 1);
    HOST_CHECK_MSG(SourceChanges[1] == Changes && !SourceOn[1], "a trial switches the source on");
    HOST_CHECK(UserApplyStoredDisplaySettings(0, FALSE) == DISP_CHANGE_SUCCESSFUL);
    CheckDesktop("after the trial", 3);
}

int main(void)
{
    ULONG i;

    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        AddMode(i, 1360, 765);
        AddMode(i, 1024, 765);
    }
    TestReturn("the second of two", 2, 2);
    TestReturn("the third of three", 3, 4);
    TestReturn("the second and the third", 3, 6);
    TestOtherMonitor();
    TestFailedAttach();
    TestKeptOff();
    TestTrial();
    ForgetLayouts();
    return HOST_CHECK_DONE();
}
