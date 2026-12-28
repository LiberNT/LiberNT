/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Displays change one layout after the other, and a display that returns takes its remembered layout
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ntifs.h>
#include "subsystems/win/win32k/user/ntuser/display.c"
#include <hostrt.h>
#include "win32k_displays.h"

BOOLEAN gbConsoleSession = TRUE;
static LONG SecondResult;
static BOOL SecondStartedLate;

NTSTATUS NTAPI D3dkmtQueryDisplayDeviceSource(PCWSTR DeviceName, PLUID AdapterLuid, PULONG VidPnSourceId)
{
    AdapterLuid->LowPart = 7;
    AdapterLuid->HighPart = 0;
    *VidPnSourceId = DeviceName[wcslen(DeviceName) - 1] - L'0';
    return STATUS_SUCCESS;
}

static VOID Store(STORED_DISPLAY *Stored, ULONG Index, LONG x, LONG y, ULONG Width, ULONG Height)
{
    RtlZeroMemory(Stored, sizeof(*Stored));
    Stored->pGraphicsDevice = &Devices[Index];
    Stored->bAttach = TRUE;
    Stored->dm.dmSize = sizeof(Stored->dm);
    Stored->dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_POSITION;
    Stored->dm.dmPelsWidth = Width;
    Stored->dm.dmPelsHeight = Height;
    Stored->dm.dmPosition.x = x;
    Stored->dm.dmPosition.y = y;
}

static VOID SecondChange(VOID)
{
    STORED_DISPLAY Stored[2];

    Unlocked = NULL;
    SecondStartedLate = gpmdev->cDev == 2 && DesktopDisplay(0)->pdmwDev->dmPelsWidth == 1024;
    Store(&Stored[0], 0, 0, 0, 1280, 800);
    Store(&Stored[1], 1, 1280, 0, 1024, 768);
    SecondResult = UserApplyDisplaySettings(Stored, 2, 0, NULL);
}

static VOID TestChangeOrder(VOID)
{
    STORED_DISPLAY Stored[2];

    StartDesktop(1);
    Store(&Stored[0], 0, 0, 0, 1024, 768);
    Store(&Stored[1], 1, 1024, 0, 1024, 768);
    HOST_CHECK(UserApplyDisplaySettings(Stored, 2, 0, NULL) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(gpmdev->cDev == 2);
    HOST_CHECK_MSG(Broadcasts == 1, "a display joins and another changes with %u WM_DISPLAYCHANGE, not one", Broadcasts);
    CheckNothingHeld();

    StartDesktop(1);
    SecondResult = DISP_CHANGE_FAILED;
    Unlocked = SecondChange;
    HOST_CHECK(UserApplyDisplaySettings(Stored, 2, 0, NULL) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(Unlocked == NULL);
    HOST_CHECK(SecondResult == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK_MSG(SecondStartedLate, "the second change started before the first one had changed all its displays");
    HOST_CHECK_MSG(Broadcasts == 2, "two changes sent WM_DISPLAYCHANGE %u times", Broadcasts);
    HOST_CHECK(DesktopDisplay(0)->pdmwDev->dmPelsWidth == 1280 && DesktopDisplay(1)->pdmwDev->dmPosition.x == 1280);
    CheckNothingHeld();
}

static LONG SupplyLayout(ULONG Width, ULONG Height)
{
    DISPLAYCONFIG_PATH_INFO Paths[2] = { 0 };
    DISPLAYCONFIG_MODE_INFO ModeInfos[2] = { 0 };
    ULONG i;

    for (i = 0; i < 2; i++)
    {
        Paths[i].flags = DISPLAYCONFIG_PATH_ACTIVE;
        Paths[i].sourceInfo.adapterId.LowPart = 7;
        Paths[i].sourceInfo.id = i;
        Paths[i].sourceInfo.modeInfoIdx = i;
        ModeInfos[i].infoType = DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE;
        ModeInfos[i].sourceMode.width = i == 0 ? Width : 1024;
        ModeInfos[i].sourceMode.height = i == 0 ? Height : 768;
        ModeInfos[i].sourceMode.position.x = i == 0 ? 0 : (LONG)Width;
        ModeInfos[i].sourceMode.pixelFormat = DISPLAYCONFIG_PIXELFORMAT_32BPP;
    }
    return UserSetSuppliedDisplayConfig(2, Paths, 2, ModeInfos, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
}

static VOID TestSuppliedLayout(VOID)
{
    StartDesktop(2);
    HOST_CHECK(SupplyLayout(1024, 768) == ERROR_SUCCESS);
    HOST_CHECK(DesktopDisplay(0)->pdmwDev->dmPelsWidth == 1024 && DesktopDisplay(1)->pdmwDev->dmPosition.x == 1024);
    HOST_CHECK_MSG(SupplyLayout(999, 777) == ERROR_BAD_CONFIGURATION, "a layout with a mode no display lists");
    FailSwitch = TRUE;
    HOST_CHECK_MSG(SupplyLayout(1280, 800) == ERROR_GEN_FAILURE, "a layout whose switch failed");
    FailSwitch = FALSE;
    HOST_CHECK(DesktopDisplay(0)->pdmwDev->dmPelsWidth == 1024);
    CheckNothingHeld();
}

static VOID TestRecall(ULONG Width, ULONG Height, BOOL Recalled)
{
    STORED_DISPLAY Stored[2];
    PUSER_DISPLAY_LAYOUT Layout = ExAllocatePoolZero(PagedPool, sizeof(*Layout), USERTAG_DISPLAYINFO);
    PGRAPHICS_DEVICE Main;

    StartDesktop(1);
    Layout->cDisplays = 2;
    Layout->iMain = 1;
    wcscpy(Layout->aDisplay[0].szWinDeviceName, Devices[0].szWinDeviceName);
    wcscpy(Layout->aDisplay[1].szWinDeviceName, Devices[1].szWinDeviceName);
    Store(&Stored[0], 0, -1280, 40, 1280, 800);
    Layout->aDisplay[0].dm = Stored[0].dm;
    Store(&Stored[1], 1, 0, 0, Width, Height);
    Layout->aDisplay[1].dm = Stored[1].dm;
    gapDisplayLayouts[3] = Layout;

    Store(&Stored[0], 0, 0, 0, 1280, 800);
    Store(&Stored[1], 1, 1280, 0, 1024, 768);
    UserBeginDisplayJoin(0);
    Main = UserRecallDisplayLayout(Stored, 2);
    UserEndDisplayJoin();
    gapDisplayLayouts[3] = NULL;
    ExFreePoolWithTag(Layout, USERTAG_DISPLAYINFO);
    if (Recalled)
    {
        HOST_CHECK_MSG(Main == &Devices[1], "the display that was the main one is main again");
        HOST_CHECK(Stored[1].dm.dmPelsWidth == Width && Stored[1].dm.dmPelsHeight == Height);
        HOST_CHECK(Stored[0].dm.dmPosition.x == -1280 && Stored[0].dm.dmPosition.y == 40);
    }
    else
    {
        HOST_CHECK_MSG(Main == NULL, "a monitor without the mode gets no remembered layout");
        HOST_CHECK(Stored[1].dm.dmPelsWidth == 1024 && Stored[1].dm.dmPelsHeight == 768);
        HOST_CHECK(Stored[0].dm.dmPosition.x == 0 && Stored[0].dm.dmPosition.y == 0);
    }
    CheckNothingHeld();
}

int main(void)
{
    AddMode(0, 1280, 800);
    AddMode(0, 1024, 768);
    AddMode(1, 1024, 768);
    AddMode(1, 1152, 864);

    TestChangeOrder();
    TestSuppliedLayout();
    TestRecall(1152, 864, TRUE);
    TestRecall(800, 600, FALSE);
    return HOST_CHECK_DONE();
}
