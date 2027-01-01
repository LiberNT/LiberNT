/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Displays that are turned, beside others and as duplicates of each other
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ntifs.h>
#include "subsystems/win/win32k/user/ntuser/display.c"
#define DbgDefaultChannel ModeListChannel
#include "subsystems/win/win32k/gdi/eng/ldevobj.c"
#undef DbgDefaultChannel
#include <hostrt.h>
#define LDEVOBJ_bProbeAndCaptureDevmode UnusedCaptureMode
#include "win32k_displays.h"
#undef LDEVOBJ_bProbeAndCaptureDevmode

PPDEVOBJ gppdevDetached;
BOOLEAN gbConsoleSession = TRUE;
ULONG gulRemoteSessionId = MAXULONG;
static DEVMODEINFO ListRead;
static DEVMODEW Stored[DISPLAY_COUNT];

NTSTATUS EngpGetDisplayDriverParameters(PGRAPHICS_DEVICE pGraphicsDevice, PDEVMODEW pdm)
{
    *pdm = Stored[IndexOfDevice(pGraphicsDevice)];
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RegOpenKey(LPCWSTR Name, PHKEY Key) { return STATUS_OBJECT_NAME_NOT_FOUND; }
BOOL NTAPI MDEVOBJ_bNewDisplayMode(PMDEVOBJ pmdev, PGRAPHICS_DEVICE pGraphicsDevice, PDEVMODEW pdm) { return FALSE; }

NTSTATUS NTAPI D3dkmtQueryDisplayDeviceSource(PCWSTR Name, PLUID Luid, PULONG Source)
{
    ULONG i;

    for (i = 0; i < DISPLAY_COUNT && wcscmp(Name, Devices[i].szNtDeviceName) != 0; i++);
    Luid->LowPart = 1;
    Luid->HighPart = 0;
    *Source = i;
    return STATUS_SUCCESS;
}

enum { Long = 1920, Short = 1080 };

static VOID Start(ULONG Displays, ULONG Turnable)
{
    ULONG i, Turn;

    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        ModeCounts[i] = 0;
        for (Turn = DMDO_DEFAULT; Turn <= (Turnable & (1u << i) ? DMDO_270 : DMDO_DEFAULT); Turn++)
        {
            AddMode(i, Turn % 2 ? Short : Long, Turn % 2 ? Long : Short);
            Modes[i][Turn].dmFields |= DM_DISPLAYORIENTATION;
            Modes[i][Turn].dmDisplayOrientation = Turn;
        }
        Devices[i].pdevmodeInfo = &ListRead;
        Stored[i] = Modes[i][0];
    }
    StartDesktop(Displays);
}

static VOID Duplicate(ULONG Index)
{
    Pdevs[Index].pdmwDev->dmPosition = Pdevs[0].pdmwDev->dmPosition;
}

static LONG Turn(ULONG Index, ULONG Orientation)
{
    UNICODE_STRING Name;
    DEVMODEW Mode;

    RtlZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYORIENTATION;
    Mode.dmPelsWidth = Orientation % 2 ? Short : Long;
    Mode.dmPelsHeight = Orientation % 2 ? Long : Short;
    Mode.dmDisplayOrientation = Orientation;
    RtlInitUnicodeString(&Name, Devices[Index].szWinDeviceName);
    return UserChangeDisplaySettings(&Name, &Mode, 0, NULL);
}

static VOID Check(const char *Case, ULONG Index, ULONG Orientation, LONG Left)
{
    const PPDEVOBJ ppdev = DesktopDisplay(Index);
    const DEVMODEW *Mode = ppdev ? ppdev->pdmwDev : NULL;

    HOST_CHECK_MSG(Mode != NULL, "%s: display %u left the desktop", Case, Index);
    if (Mode == NULL)
        return;
    HOST_CHECK_MSG(Mode->dmDisplayOrientation == Orientation && Mode->dmPelsWidth == (Orientation % 2 ? Short : Long) &&
                   Mode->dmPelsHeight == (Orientation % 2 ? Long : Short) && Mode->dmPosition.x == Left && Mode->dmPosition.y == 0,
                   "%s: display %u is %ux%u in orientation %u at %d,%d, not in orientation %u at %d,0", Case, Index, (ULONG)Mode->dmPelsWidth,
                   (ULONG)Mode->dmPelsHeight, (ULONG)Mode->dmDisplayOrientation, (int)Mode->dmPosition.x, (int)Mode->dmPosition.y,
                   Orientation, (int)Left);
}

/* Nothing of this is stored, so what the settings say does not help a display that is only moved */
static VOID TestBeside(VOID)
{
    ULONG First, Second, Again;
    LONG Result;

    for (First = DMDO_DEFAULT; First <= DMDO_270; First++)
    {
        for (Second = DMDO_DEFAULT; Second <= DMDO_270; Second++)
        {
            Start(2, 3);
            Result = Turn(1, Second);
            HOST_CHECK_MSG(Result == DISP_CHANGE_SUCCESSFUL, "second display to %u: %d", Second, (int)Result);
            Check("second display", 0, DMDO_DEFAULT, 0);
            Check("second display", 1, Second, Long);
            Result = Turn(0, First);
            HOST_CHECK_MSG(Result == DISP_CHANGE_SUCCESSFUL, "main display to %u: %d", First, (int)Result);
            Check("main display", 0, First, 0);
            Check("main display", 1, Second, First % 2 ? Short : Long);
            for (Again = 0; Again < 2; Again++)
            {
                Result = Turn(Again, DMDO_DEFAULT);
                HOST_CHECK_MSG(Result == DISP_CHANGE_SUCCESSFUL, "display %u back from %u: %d", Again, Again ? Second : First, (int)Result);
            }
            Check("back", 0, DMDO_DEFAULT, 0);
            Check("back", 1, DMDO_DEFAULT, Long);
            CheckNothingHeld();
        }
    }
}

/* A third display lies beside the two that show the same */
static VOID TestDuplicate(ULONG Displays, ULONG Turnable)
{
    ULONG To, Follows;
    LONG Result;

    for (To = DMDO_90; To <= DMDO_270; To++)
    {
        Start(Displays, Turnable);
        Duplicate(1);
        if (Displays > 2)
            Pdevs[2].pdmwDev->dmPosition.x = Long;
        Result = Turn(0, To);
        HOST_CHECK_MSG(Result == DISP_CHANGE_SUCCESSFUL, "duplicated display to %u: %d", To, (int)Result);
        Check("duplicated display", 0, To, 0);
        Follows = Turnable & 2 ? To : DMDO_DEFAULT;
        HOST_CHECK_MSG(Pdevs[1].pdmwDev->dmDisplayOrientation == Follows, "%u displays, duplicate %s: orientation %u for %u", Displays,
                       Turnable & 2 ? "turns" : "cannot turn", (ULONG)Pdevs[1].pdmwDev->dmDisplayOrientation, To);
        HOST_CHECK_MSG(Pdevs[1].pdmwDev->dmPelsWidth == Pdevs[0].pdmwDev->dmPelsWidth && Pdevs[1].pdmwDev->dmPosition.x == 0,
                       "%u displays: the duplicate of a display turned to %u shows %u columns", Displays, To, (ULONG)Pdevs[1].pdmwDev->dmPelsWidth);
        if (Displays > 2)
            Check("beside duplicates", 2, DMDO_DEFAULT, To % 2 ? Short : Long);
        CheckNothingHeld();
    }
}

/* A supplied configuration names the orientation in its path, and its source mode keeps the unrotated size, as on Windows 11 */
static VOID TestSupplied(VOID)
{
    DISPLAYCONFIG_PATH_INFO Paths[2];
    DISPLAYCONFIG_MODE_INFO Shown[2];
    ULONG First, Second, i;
    LONG Result;

    for (First = DMDO_DEFAULT; First <= DMDO_270; First++)
    {
        for (Second = DMDO_DEFAULT; Second <= DMDO_270; Second++)
        {
            Start(2, 3);
            RtlZeroMemory(Paths, sizeof(Paths));
            RtlZeroMemory(Shown, sizeof(Shown));
            for (i = 0; i < 2; i++)
            {
                const ULONG Orientation = i ? Second : First;

                Paths[i].flags = DISPLAYCONFIG_PATH_ACTIVE;
                Paths[i].sourceInfo.adapterId.LowPart = 1;
                Paths[i].sourceInfo.id = i;
                Paths[i].sourceInfo.modeInfoIdx = i;
                Paths[i].targetInfo.rotation = (DISPLAYCONFIG_ROTATION)(DISPLAYCONFIG_ROTATION_IDENTITY + Orientation);
                Shown[i].infoType = DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE;
                Shown[i].id = i;
                Shown[i].adapterId.LowPart = 1;
                Shown[i].sourceMode.width = Long;
                Shown[i].sourceMode.height = Short;
                Shown[i].sourceMode.pixelFormat = DISPLAYCONFIG_PIXELFORMAT_32BPP;
                Shown[i].sourceMode.position.x = i ? (First % 2 ? Short : Long) : 0;
            }
            Result = UserSetSuppliedDisplayConfig(2, Paths, 2, Shown, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
            HOST_CHECK_MSG(Result == ERROR_SUCCESS, "configuration %u and %u: %d", First, Second, (int)Result);
            Check("configuration", 0, First, 0);
            Check("configuration", 1, Second, First % 2 ? Short : Long);
            /* A path without a mode leaves its display as it is */
            Paths[0].sourceInfo.modeInfoIdx = Paths[1].sourceInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
            Result = UserSetSuppliedDisplayConfig(2, Paths, 0, NULL, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
            HOST_CHECK_MSG(Result == ERROR_SUCCESS, "configuration without modes: %d", (int)Result);
            Check("configuration without modes", 0, First, 0);
            Check("configuration without modes", 1, Second, First % 2 ? Short : Long);
            CheckNothingHeld();
        }
    }
}

/* The stored orientation comes back at the next start, unless the monitor lacks it */
static VOID TestStored(VOID)
{
    DEVMODEW Asked, *Selected;
    ULONG Orientation, Turnable;

    for (Turnable = 0; Turnable < 2; Turnable++)
    {
        for (Orientation = DMDO_DEFAULT; Orientation <= DMDO_270; Orientation++)
        {
            const ULONG Expected = Turnable ? Orientation : DMDO_DEFAULT;

            Start(1, Turnable);
            Stored[0].dmDisplayOrientation = Orientation;
            Stored[0].dmPelsWidth = Orientation % 2 ? Short : Long;
            Stored[0].dmPelsHeight = Orientation % 2 ? Long : Short;
            RtlZeroMemory(&Asked, sizeof(Asked));
            Asked.dmSize = sizeof(Asked);
            Selected = NULL;
            HOST_CHECK(LDEVOBJ_bProbeAndCaptureDevmode(&Devices[0], &Asked, &Selected, TRUE));
            HOST_CHECK_MSG(Selected && Selected->dmDisplayOrientation == Expected, "start: stored %u, monitor %s", Orientation,
                           Turnable ? "turns" : "cannot turn");
            if (Selected)
                ExFreePoolWithTag(Selected, GDITAG_DEVMODE);
            Selected = NULL;
            HOST_CHECK_MSG(LDEVOBJ_bProbeAndCaptureDevmode(&Devices[0], &Stored[0], &Selected, TRUE), "closest to orientation %u, monitor %s",
                           Orientation, Turnable ? "turns" : "cannot turn");
            HOST_CHECK(Selected == NULL || Selected->dmDisplayOrientation == Expected);
            if (Selected)
                ExFreePoolWithTag(Selected, GDITAG_DEVMODE);
        }
    }
}

/* A change that names neither a size nor an orientation keeps both */
static VOID TestPartial(VOID)
{
    UNICODE_STRING Name;
    DEVMODEW Mode;
    ULONG To;
    LONG Result;

    for (To = DMDO_DEFAULT; To <= DMDO_270; To++)
    {
        Start(2, 3);
        HOST_CHECK(Turn(1, To) == DISP_CHANGE_SUCCESSFUL);
        RtlInitUnicodeString(&Name, Devices[1].szWinDeviceName);
        RtlZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        Mode.dmFields = DM_DISPLAYFREQUENCY;
        Mode.dmDisplayFrequency = 60;
        Result = UserChangeDisplaySettings(&Name, &Mode, 0, NULL);
        HOST_CHECK_MSG(Result == DISP_CHANGE_SUCCESSFUL, "refresh rate at orientation %u: %d", To, (int)Result);
        Check("refresh rate", 1, To, Long);
        Mode.dmFields = DM_POSITION;
        Mode.dmPosition.x = -(To % 2 ? Short : Long);
        Result = UserChangeDisplaySettings(&Name, &Mode, 0, NULL);
        HOST_CHECK_MSG(Result == DISP_CHANGE_SUCCESSFUL, "position at orientation %u: %d", To, (int)Result);
        Check("position", 1, To, -(To % 2 ? Short : Long));
        CheckNothingHeld();
    }
}

int main(void)
{
    TestBeside();
    TestDuplicate(2, 3);
    TestDuplicate(2, 1);
    TestDuplicate(3, 7);
    TestDuplicate(3, 5);
    TestSupplied();
    TestStored();
    TestPartial();
    return HOST_CHECK_DONE();
}
