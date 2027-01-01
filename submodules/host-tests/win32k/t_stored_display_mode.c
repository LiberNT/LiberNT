/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ChangeDisplaySettings without a mode brings the stored one back after a program changed the resolution
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#define PDEVOBJ_vRefreshModeList RefreshModeList
#define EngpIsDisplayAttached IsStoredOn
#include "subsystems/win/win32k/user/ntuser/display.c"
#undef PDEVOBJ_vRefreshModeList
#undef EngpIsDisplayAttached
#include <hostrt.h>
#include "win32k_displays.h"

PPDEVOBJ gppdevDetached;
BOOLEAN gbConsoleSession = TRUE;
BOOLEAN EngpIsDisconnectedGraphicsDevice(PGRAPHICS_DEVICE pGraphicsDevice) { return FALSE; }
VOID NTAPI EngpReleaseDisconnectedGraphicsDevice(VOID) { }

static struct { ULONG Width, Height, Frequency; } Stored[DISPLAY_COUNT];
static BOOL Placed, SizeMissing;

BOOL IsStoredOn(PGRAPHICS_DEVICE pGraphicsDevice) { return DesktopDisplay(IndexOfDevice(pGraphicsDevice)) != NULL && !TakenOff[IndexOfDevice(pGraphicsDevice)]; }

VOID NTAPI RefreshModeList(PPDEVOBJ ppdev)
{
    ULONG Index = IndexOfDevice(ppdev->pGraphicsDevice);

    const ULONG Gone = ppdev->pdmwDev->dmDisplayFrequency != 74;

    Devices[Index].pDevModeList = Entries[Index] + Gone;
    Devices[Index].cDevModes = ModeCounts[Index] - Gone;
}

NTSTATUS NTAPI RegOpenKey(LPCWSTR Name, PHKEY Key) { *Key = (HKEY)&Stored; return STATUS_SUCCESS; }
NTSTATUS NTAPI ZwClose(HANDLE Key) { return STATUS_SUCCESS; }
VOID NTAPI RegWriteDWORD(HKEY Key, PCWSTR Name, DWORD Value) { HOST_CHECK_MSG(FALSE, "a change that is not saved was stored"); }

NTSTATUS NTAPI RegQueryValue(HKEY Key, PCWSTR Name, ULONG Type, PVOID Data, PULONG Size)
{
    HOST_CHECK(Key == (HKEY)&Stored && *Size >= (wcslen(Name) + 1) * sizeof(WCHAR));
    wcscpy(Data, Name);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    ULONG i;

    for (i = 0; i < DISPLAY_COUNT && wcscmp(Attributes->ObjectName->Buffer, Devices[i].szNtDeviceName) != 0; i++);
    HOST_CHECK(i < DISPLAY_COUNT);
    *Key = &Stored[i];
    return STATUS_SUCCESS;
}

BOOL NTAPI RegReadDWORD(HKEY Key, PCWSTR Name, PDWORD Value)
{
    ULONG Index;

    for (Index = 0; Index < DISPLAY_COUNT && Key != (HKEY)&Stored[Index]; Index++);
    HOST_CHECK(Index < DISPLAY_COUNT);
    if (SizeMissing && (wcscmp(Name, L"DefaultSettings.XResolution") == 0 || wcscmp(Name, L"DefaultSettings.YResolution") == 0))
        return FALSE;
    *Value = wcscmp(Name, L"DefaultSettings.XResolution") == 0 ? Stored[Index].Width
             : wcscmp(Name, L"DefaultSettings.YResolution") == 0 ? Stored[Index].Height
             : wcscmp(Name, L"DefaultSettings.VRefresh") == 0 ? Stored[Index].Frequency
             : wcscmp(Name, L"DefaultSettings.BitsPerPel") == 0 ? 32
             : wcscmp(Name, L"Attach.RelativeX") == 0 && Placed ? Index * 1280
             : wcscmp(Name, L"Attach.RelativeY") == 0 && Placed ? Index * 100 : 0;
    return TRUE;
}

static VOID Store(ULONG Index, ULONG Width, ULONG Height, ULONG Frequency)
{
    Stored[Index].Width = Width;
    Stored[Index].Height = Height;
    Stored[Index].Frequency = Frequency;
}

static VOID Check(const char *Case, ULONG Index, ULONG Width, ULONG Height, ULONG Frequency)
{
    PPDEVOBJ ppdev = DesktopDisplay(Index);
    const DEVMODEW *Mode;

    HOST_CHECK_MSG(ppdev != NULL, "%s: display %u went off", Case, Index + 1);
    if (ppdev == NULL)
        return;
    Mode = ppdev->pdmwDev;
    HOST_CHECK_MSG(Mode->dmPelsWidth == Width && Mode->dmPelsHeight == Height && Mode->dmDisplayFrequency == Frequency,
                   "%s: display %u is %ux%u at %u Hz", Case, Index + 1, (ULONG)Mode->dmPelsWidth, (ULONG)Mode->dmPelsHeight,
                   (ULONG)Mode->dmDisplayFrequency);
}

/* The stored place is used only together with a stored size */
static VOID CheckPlace(const char *Case, ULONG Index, LONG Top)
{
    PPDEVOBJ ppdev = DesktopDisplay(Index);

    HOST_CHECK_MSG(ppdev != NULL && ppdev->pdmwDev->dmPosition.y == Top, "%s: display %u is not at %d", Case, Index + 1, (int)Top);
}

static VOID Run(const char *Case, ULONG Displays, ULONG Index, BOOL ByName, LONG Expected, const ULONG *Rates)
{
    UNICODE_STRING Name;
    DEVMODEW Mode;
    LONG Result;
    ULONG i;

    for (i = 0; i < Displays; i++)
        Seeded[i] = !Placed;
    StartDesktop(Displays);
    RtlZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
    Mode.dmPelsWidth = 1024;
    Mode.dmPelsHeight = 768;
    RtlInitUnicodeString(&Name, Devices[Index].szWinDeviceName);
    HOST_CHECK(UserChangeDisplaySettings(&Name, &Mode, 0, NULL) == DISP_CHANGE_SUCCESSFUL);
    Check(Case, Index, 1024, 768, 60);
    Result = UserChangeDisplaySettings(ByName ? &Name : NULL, NULL, 0, NULL);
    HOST_CHECK_MSG(Result == Expected, "%s: the return gave %d", Case, (int)Result);
    for (i = 0; Expected == DISP_CHANGE_SUCCESSFUL && i < Displays; i++)
        Check(Case, i, 1280, 800, Rates[i]);
    CheckNothingHeld();
}

/* The user stored the second display off the desktop. The display is still on, or it left before */
static VOID RunTakenOff(const char *Case, BOOL Applied, BOOL ByName)
{
    UNICODE_STRING Name;
    LONG Result;

    StartDesktop(2);
    RtlInitUnicodeString(&Name, Devices[1].szWinDeviceName);
    TakenOff[1] = TRUE;
    if (Applied)
        HOST_CHECK(UserChangeDisplaySettings(NULL, NULL, 0, NULL) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK((DesktopDisplay(1) == NULL) == Applied);
    Result = UserChangeDisplaySettings(ByName ? &Name : NULL, NULL, 0, NULL);
    HOST_CHECK_MSG(Result == DISP_CHANGE_SUCCESSFUL, "%s: the return gave %d", Case, (int)Result);
    HOST_CHECK_MSG(DesktopDisplay(1) == NULL, "%s: the display is on", Case);
    Check(Case, 0, 1280, 800, 74);
    TakenOff[1] = FALSE;
    CheckNothingHeld();
}

/* The last display cannot leave. Stored off, it gets no mode of its own either, unlike one that only lacks a stored size */
static VOID RunLastTakenOff(VOID)
{
    UNICODE_STRING Name;
    DEVMODEW Mode;

    StartDesktop(1);
    TakenOff[0] = TRUE;
    RtlZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
    Mode.dmPelsWidth = 1024;
    Mode.dmPelsHeight = 768;
    RtlInitUnicodeString(&Name, Devices[0].szWinDeviceName);
    HOST_CHECK(UserChangeDisplaySettings(&Name, &Mode, 0, NULL) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(UserChangeDisplaySettings(&Name, NULL, 0, NULL) == DISP_CHANGE_BADPARAM);
    Check("the last display, stored off", 0, 1024, 768, 60);
    TakenOff[0] = FALSE;
    CheckNothingHeld();
}

int main(void)
{
    static const ULONG First[] = { 75, 74 }, Second[] = { 74, 75 }, Listed[] = { 60 }, Lower[] = { 60 }, Higher[] = { 90 };
    ULONG i;

    for (i = 0; i < 2; i++)
    {
        AddMode(i, 1280, 800);
        AddMode(i, 1280, 800);
        AddMode(i, 1280, 800);
        AddMode(i, 1024, 768);
        Modes[i][0].dmDisplayFrequency = 74;
        Modes[i][1].dmDisplayFrequency = 75;
    }

    Store(0, 1280, 800, 74);
    Store(1, 0, 0, 60);
    Run("the only display", 1, 0, FALSE, DISP_CHANGE_SUCCESSFUL, First);
    Run("the only display, by name", 1, 0, TRUE, DISP_CHANGE_SUCCESSFUL, First);
    Run("the first of two", 2, 0, FALSE, DISP_CHANGE_SUCCESSFUL, First);
    Run("the first of two, by name", 2, 0, TRUE, DISP_CHANGE_SUCCESSFUL, First);
    Run("the second of two", 2, 1, FALSE, DISP_CHANGE_SUCCESSFUL, Second);

    Store(0, 0, 0, 60);
    Run("no stored size", 1, 0, FALSE, DISP_CHANGE_SUCCESSFUL, First);
    Run("no stored size, by name", 1, 0, TRUE, DISP_CHANGE_SUCCESSFUL, First);
    Placed = TRUE;
    Run("a stored position without a size", 1, 0, FALSE, DISP_CHANGE_SUCCESSFUL, First);
    Run("a stored position without a size, by name", 1, 0, TRUE, DISP_CHANGE_SUCCESSFUL, First);
    Run("a stored position without a size, the first of two", 2, 0, FALSE, DISP_CHANGE_SUCCESSFUL, First);
    Run("a stored position without a size, the second of two, by name", 2, 1, TRUE, DISP_CHANGE_SUCCESSFUL, Second);
    CheckPlace("a stored position without a size", 1, 0);
    Store(1, 1280, 800, 74);
    Run("a stored position with a size, the second of two, by name", 2, 1, TRUE, DISP_CHANGE_SUCCESSFUL, Second);
    CheckPlace("a stored position with a size", 1, 100);
    Store(1, 0, 0, 60);
    RunTakenOff("a display stored off", FALSE, FALSE);
    RunTakenOff("a display stored off, by name", FALSE, TRUE);
    RunTakenOff("a display that is off", TRUE, FALSE);
    RunTakenOff("a display that is off, by name", TRUE, TRUE);
    RunLastTakenOff();
    SizeMissing = TRUE;
    Run("a stored position alone", 1, 0, FALSE, DISP_CHANGE_SUCCESSFUL, First);
    Run("a stored position alone, by name", 1, 0, TRUE, DISP_CHANGE_SUCCESSFUL, First);
    Placed = FALSE;
    Run("no size value", 1, 0, FALSE, DISP_CHANGE_SUCCESSFUL, First);
    Run("no size value, by name", 1, 0, TRUE, DISP_CHANGE_SUCCESSFUL, First);
    SizeMissing = FALSE;

    /* The stored rate is not listed, and two listed ones are as close to it */
    Modes[0][1].dmDisplayFrequency = 60;
    Modes[0][2].dmDisplayFrequency = 90;
    for (i = 0; i < 2; i++)
    {
        Store(0, 1280, 800, 74);
        Run("closer to the lower rate", 1, 0, FALSE, DISP_CHANGE_SUCCESSFUL, Lower);
        Store(0, 1280, 800, 75);
        Run("as close to both rates", 1, 0, FALSE, DISP_CHANGE_SUCCESSFUL, Higher);
        Run("as close to both rates, by name", 1, 0, TRUE, DISP_CHANGE_SUCCESSFUL, Higher);
        Modes[0][1].dmDisplayFrequency = 90;
        Modes[0][2].dmDisplayFrequency = 60;
    }
    Modes[0][1].dmDisplayFrequency = 75;

    Store(0, 1280, 800, 60);
    Run("a stored rate", 1, 0, FALSE, DISP_CHANGE_SUCCESSFUL, Listed);
    Store(0, 1600, 900, 60);
    Run("a size the monitor lacks", 1, 0, FALSE, DISP_CHANGE_BADMODE, Listed);
    return HOST_CHECK_DONE();
}
