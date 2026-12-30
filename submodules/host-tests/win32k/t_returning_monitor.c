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
#include <pthread.h>

static ULONG ScaledModes;

BOOL NTAPI LDEVOBJ_bCaptureScaledMode(PGRAPHICS_DEVICE pGraphicsDevice, const DEVMODEW *Requested, PDEVMODEW *Selected)
{
    ScaledModes++;
    *Selected = CopyMode(Requested);
    return TRUE;
}

PPDEVOBJ gppdevDetached;
BOOLEAN gbConsoleSession = TRUE;
ULONG gulRemoteSessionId = MAXULONG;
BOOLEAN EngpIsDisconnectedGraphicsDevice(PGRAPHICS_DEVICE pGraphicsDevice) { return FALSE; }
VOID NTAPI EngpReleaseDisconnectedGraphicsDevice(VOID) { }
ULONG NTAPI PsGetCurrentProcessSessionId(VOID) { return 1; }

/* The size, the place and the depth saved for the second display */
static ULONG SecondSaved, SecondHeight, SecondDepth = 32;
static LONG SecondLeft;
static BOOL MainSaved, MainPlaceSaved;
static LONG SeededX;
static BOOL SeededEmpty;
/* 1 leaves only the width of a seeded display empty, 2 only the height */
static ULONG SeededHalf;

/* Only the main display can have settings in the registry */
/* With a writable registry every display has a key; only the main display has settings in it */
static BOOL Writable;
static ULONG KeyDevice, StoredAttach[DISPLAY_COUNT], Stores[DISPLAY_COUNT];

NTSTATUS NTAPI RegOpenKey(LPCWSTR Name, PHKEY Key)
{
    if (!MainSaved && !Writable && !Seeded[1] && SecondSaved == 0)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    *Key = (HKEY)&MainSaved;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RegQueryValue(HKEY Key, PCWSTR Name, ULONG Type, PVOID Data, PULONG Size)
{
    WCHAR DeviceKey[2] = L"0";
    ULONG i;

    HOST_CHECK(Key == (HKEY)&MainSaved && Type == REG_SZ);
    for (i = 0; i < DISPLAY_COUNT && wcscmp(Name, Devices[i].szNtDeviceName) != 0; i++);
    if (i == DISPLAY_COUNT || (i == 0 ? !MainSaved && (!Writable || Seeded[1]) : !Writable && !Seeded[i] && !(i == 1 && SecondSaved != 0)))
        return STATUS_OBJECT_NAME_NOT_FOUND;
    DeviceKey[0] = (WCHAR)(L'0' + i);
    RtlCopyMemory(Data, DeviceKey, sizeof(DeviceKey));
    return STATUS_SUCCESS;
}

BOOL NTAPI RegReadDWORD(HKEY Key, PCWSTR Name, PDWORD Value)
{
    BOOL Width = wcscmp(Name, L"DefaultSettings.XResolution") == 0;

    HOST_CHECK(Key == (HKEY)&MainSaved);
    if (KeyDevice == 1 && SecondSaved != 0)
    {
        if (Width)
            *Value = SecondSaved;
        else if (wcscmp(Name, L"DefaultSettings.YResolution") == 0)
            *Value = SecondHeight;
        else if (wcscmp(Name, L"DefaultSettings.BitsPerPel") == 0)
            *Value = SecondDepth;
        else if (wcscmp(Name, L"Attach.RelativeX") == 0)
            *Value = (DWORD)SecondLeft;
        else
            return FALSE;
        return TRUE;
    }
    if (Seeded[KeyDevice] && (SeededEmpty || (SeededHalf != 0 && wcscmp(Name, SeededHalf == 1 ? L"DefaultSettings.XResolution" : L"DefaultSettings.YResolution") == 0)))
    {
        *Value = 0;
        return TRUE;
    }
    if (Seeded[KeyDevice])
    {
        *Value = Width ? 1360 : wcscmp(Name, L"DefaultSettings.YResolution") == 0 ? 765 : wcscmp(Name, L"Attach.RelativeX") == 0 ? SeededX : 0;
        return Width || *Value != 0 || wcsncmp(Name, L"Attach.Relative", 15) == 0;
    }
    if (MainPlaceSaved && KeyDevice == 0 && (wcscmp(Name, L"Attach.RelativeX") == 0 || wcscmp(Name, L"Attach.RelativeY") == 0))
    {
        *Value = 0;
        return TRUE;
    }
    if (!MainSaved || KeyDevice != 0 || (!Width && wcscmp(Name, L"DefaultSettings.YResolution") != 0))
        return FALSE;
    *Value = Width ? 1360 : 765;
    return TRUE;
}

VOID NTAPI RegWriteDWORD(HKEY Key, PCWSTR Name, DWORD Value)
{
    HOST_CHECK(Writable && Key == (HKEY)&MainSaved);
    if (wcscmp(Name, L"Attach.ToDesktop") == 0)
    {
        StoredAttach[KeyDevice] = Value;
        Stores[KeyDevice]++;
    }
}

NTSTATUS NTAPI ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    KeyDevice = Attributes->ObjectName->Buffer[0] - L'0';
    HOST_CHECK(KeyDevice < DISPLAY_COUNT && (Writable || (MainSaved && KeyDevice == 0) || Seeded[KeyDevice] || (SecondSaved != 0 && KeyDevice == 1)));
    *Key = &MainSaved;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Key) { HOST_CHECK(Key == &MainSaved); return STATUS_SUCCESS; }

BOOL NTAPI MDEVOBJ_bNewDisplayMode(PMDEVOBJ pmdev, PGRAPHICS_DEVICE pGraphicsDevice, PDEVMODEW pdm)
{
    ULONG i;

    HOST_CHECK(pdm->dmSize == sizeof(*pdm) && pdm->dmDriverExtra == 0);
    pdm->dmPosition.x = pdm->dmPosition.y = 0;
    for (i = 0; i < pmdev->cDev; i++)
        pdm->dmPosition.x += (LONG)pmdev->dev[i].ppdev->pdmwDev->dmPelsWidth;
    pdm->dmFields |= DM_POSITION;
    return TRUE;
}

NTSTATUS NTAPI D3dkmtQueryDisplayDeviceSource(PCWSTR Name, PLUID Luid, PULONG Source)
{
    Luid->LowPart = 1;
    Luid->HighPart = 0;
    *Source = Name[wcslen(Name) - 1] - L'0';
    return STATUS_SUCCESS;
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

/* A monitor that does not list the mode saved for its display still shows the desktop */
static VOID TestSavedMode(ULONG Saved, ULONG Height, ULONG Depth, ULONG Expected)
{
    BOOL Listed = Saved == Expected && Height == 765 && Depth == 32;

    SecondHeight = Height;
    SecondDepth = Depth;
    SecondLeft = 1360;
    Start(2);
    SetLost(2);
    CheckDesktop("a saved mode", 1);
    ForgetLayouts();
    SecondSaved = Saved;
    SetLost(0);
    HOST_CHECK_MSG(DesktopDisplay(1) != NULL, "%u saved: the display is off the desktop", Saved);
    if (DesktopDisplay(1) != NULL)
    {
        HOST_CHECK_MSG(DesktopDisplay(1)->pdmwDev->dmPelsWidth == Expected && DesktopDisplay(1)->pdmwDev->dmPosition.x == 1360 &&
                       DesktopDisplay(1)->pdmwDev->dmPelsHeight == 765 && DesktopDisplay(1)->pdmwDev->dmBitsPerPel == 32,
                       "%u saved: the display is %u wide at %d", Saved, (ULONG)DesktopDisplay(1)->pdmwDev->dmPelsWidth,
                       (int)DesktopDisplay(1)->pdmwDev->dmPosition.x);
    }
    HOST_CHECK(SourceOn[1]);
    CheckNothingHeld();

    /* A program that applies the saved modes itself gets the error */
    SetLost(2);
    Lost[1] = FALSE;
    HOST_CHECK(UserApplyStoredDisplaySettings(0, FALSE) == (Listed ? DISP_CHANGE_SUCCESSFUL : DISP_CHANGE_BADMODE));
    HOST_CHECK((DesktopDisplay(1) != NULL) == Listed);
    SecondSaved = 0;
}

/* A display that duplicates the main one shows its size scaled, also when its monitor does not list that size */
static VOID TestSavedDuplicate(VOID)
{
    Start(2);
    SetLost(2);
    ForgetLayouts();
    Modes[1][0].dmPelsWidth = 1280;
    SecondSaved = 1360;
    SecondHeight = 765;
    SecondDepth = 32;
    SecondLeft = 0;
    ScaledModes = 0;
    SetLost(0);
    HOST_CHECK(DesktopDisplay(1) != NULL && DesktopDisplay(1)->pdmwDev->dmPelsWidth == 1360 && ScaledModes != 0);
    HOST_CHECK(DesktopDisplay(1) != NULL && DesktopDisplay(1)->pdmwDev->dmPosition.x == 0);
    Modes[1][0].dmPelsWidth = 1360;
    SecondSaved = 0;
}

/* A display that comes back takes the mode it had, not the first one its monitor lists */
static VOID TestRememberedMode(VOID)
{
    Start(2);
    SetMode(&Pdevs[1], &Modes[1][1]);
    Pdevs[1].pdmwDev->dmPosition.x = 1360;
    SetLost(2);
    CheckDesktop("a remembered mode", 1);
    SetLost(0);
    HOST_CHECK(DesktopDisplay(1) != NULL && DesktopDisplay(1)->pdmwDev->dmPelsWidth == 1024 &&
               DesktopDisplay(1)->pdmwDev->dmPosition.x == 1360);
}

/* The monitor lists the size the display had, but not with its frequency */
static VOID TestOtherFrequency(VOID)
{
    Start(2);
    SetLost(2);
    CheckDesktop("another frequency", 1);
    Modes[1][0].dmDisplayFrequency = 75;
    SetLost(0);
    CheckDesktop("another frequency", 3);
    HOST_CHECK(DesktopDisplay(1) != NULL && DesktopDisplay(1)->pdmwDev->dmDisplayFrequency == 75);
    Modes[1][0].dmDisplayFrequency = 60;
}

static VOID TestSavedNoModes(VOID)
{
    ULONG Count = ModeCounts[1];

    Start(2);
    SetLost(2);
    SecondSaved = 1920;
    ModeCounts[1] = 0;
    SetLost(0);
    CheckDesktop("a saved mode and a monitor without modes", 1);
    HOST_CHECK(!SourceOn[1]);
    ModeCounts[1] = Count;
    SecondSaved = 0;
}

static VOID TestFailedAttach(VOID)
{
    Start(2);
    SetLost(2);
    FailAttach = TRUE;
    SetLost(0);
    CheckDesktop("the display cannot join", 1);
    HOST_CHECK_MSG(!SourceOn[1], "the display cannot join: its source is on");
    FailAttach = FALSE;
    Update();
    CheckDesktop("the display joins with the next update", 3);
}

static VOID TestNoModes(VOID)
{
    ULONG Count = ModeCounts[1];

    Start(2);
    SetLost(2);
    ModeCounts[1] = 0;
    SetLost(0);
    CheckDesktop("the monitor lists no modes", 1);
    HOST_CHECK_MSG(!SourceOn[1], "the monitor lists no modes: its source is on");
    ModeCounts[1] = Count;
    Update();
    CheckDesktop("the monitor lists its modes with the next update", 3);
}

/* One display joins while the other cannot */
static VOID TestOneOfTwoJoins(VOID)
{
    ULONG Count = ModeCounts[2];

    Start(3);
    SetLost(6);
    ModeCounts[2] = 0;
    SetLost(0);
    CheckDesktop("one of two joins", 3);
    HOST_CHECK_MSG(!SourceOn[2], "one of two joins: the source of the other is on");
    ModeCounts[2] = Count;
    Update();
    CheckDesktop("the other joins with the next update", 7);
}

/* A source that was on before the display tried to join is not switched off */
static VOID TestSourceAlreadyOn(VOID)
{
    Start(2);
    SetLost(2);
    UserSetDisplayOnDesktop(&Devices[1], TRUE);
    FailAttach = TRUE;
    SetLost(0);
    CheckDesktop("the source was on", 1);
    HOST_CHECK_MSG(SourceOn[1], "the source was on: it is off after the display could not join");
}

/* The changes that switching a source announces are no reason to try the same display again */
static VOID TestAnnouncedSwitches(ULONG Announced)
{
    ULONG Updates, Switches;

    Start(2);
    SetLost(2);
    AnnounceSwitches = TRUE;
    AnnouncedDevice = Announced;
    FailAttach = TRUE;
    Lost[1] = FALSE;
    Switches = SourceSwitches[1];
    UserQueueDisplayConfigurationUpdate();
    for (Updates = 0; gUserDisplayConfigurationPending != 0 && Updates < 20; Updates++)
        co_UserProcessDisplayConfigurationUpdate();
    HOST_CHECK_MSG(gUserDisplayConfigurationPending == 0, "display %u announced: updates go on without end", Announced);
    HOST_CHECK_MSG(SourceSwitches[1] - Switches <= 2, "display %u announced: the source was switched %u times",
                   Announced, SourceSwitches[1] - Switches);
    CheckDesktop("announced switches", 1);
    HOST_CHECK_MSG(!SourceOn[1], "display %u announced: the source is on", Announced);
    FailAttach = FALSE;
    UserQueueDisplayConfigurationUpdate();
    for (Updates = 0; gUserDisplayConfigurationPending != 0 && Updates < 20; Updates++)
        co_UserProcessDisplayConfigurationUpdate();
    HOST_CHECK_MSG(gUserDisplayConfigurationPending == 0, "display %u announced: updates go on after the display joined", Announced);
    CheckDesktop("a new event after announced switches", 3);
}

static LONG ChangeSecond(DWORD Flags, ULONG Width)
{
    UNICODE_STRING Name;
    DEVMODEW Mode;

    RtlZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_POSITION;
    Mode.dmPelsWidth = Width;
    Mode.dmPelsHeight = 765;
    Mode.dmPosition.x = 1360;
    RtlInitUnicodeString(&Name, Devices[1].szWinDeviceName);
    return IntChangeDisplaySettings(&Name, &Mode, Flags, FALSE);
}

static LONG ApplySecond(DWORD Flags)
{
    STORED_DISPLAY Stored;

    RtlZeroMemory(&Stored, sizeof(Stored));
    Stored.pGraphicsDevice = &Devices[1];
    Stored.bAttach = TRUE;
    Stored.dm = Modes[1][0];
    Stored.dm.dmFields |= DM_POSITION;
    Stored.dm.dmPosition.x = 1360;
    return UserApplyDisplaySettings(&Stored, 1, Flags, NULL);
}

/* A program asks for a display that is off the desktop */
static VOID TestRequested(BOOL Announce)
{
    ULONG Changes, Updates;

    Start(2);
    SetLost(2);
    Lost[1] = FALSE;
    AnnounceSwitches = Announce;
    AnnouncedDevice = 1;

    Changes = SourceChanges[1];
    HOST_CHECK(ChangeSecond(CDS_TEST, 1360) != DISP_CHANGE_RESTART);
    HOST_CHECK(ApplySecond(CDS_TEST) != DISP_CHANGE_RESTART);
    HOST_CHECK_MSG(SourceChanges[1] == Changes, "a trial switches the source");

    HOST_CHECK(ChangeSecond(0, 1111) == DISP_CHANGE_BADMODE);
    CheckDesktop("a mode the monitor does not list", 1);
    HOST_CHECK_MSG(!SourceOn[1], "a mode the monitor does not list: the source is on");

    FailAttach = TRUE;
    HOST_CHECK(ChangeSecond(0, 1360) == DISP_CHANGE_RESTART);
    CheckDesktop("the requested display cannot join", 1);
    HOST_CHECK_MSG(!SourceOn[1], "the requested display cannot join: its source is on");
    HOST_CHECK(ApplySecond(0) == DISP_CHANGE_RESTART);
    CheckDesktop("the configured display cannot join", 1);
    HOST_CHECK_MSG(!SourceOn[1], "the configured display cannot join: its source is on");

    HOST_CHECK(ChangeSecond(CDS_NORESET, 1360) == DISP_CHANGE_SUCCESSFUL);
    CheckDesktop("the change applies later", 1);
    HOST_CHECK_MSG(!SourceOn[1], "the change applies later: the source is on");

    UserSetDisplayOnDesktop(&Devices[1], TRUE);
    HOST_CHECK(ChangeSecond(0, 1360) == DISP_CHANGE_RESTART);
    HOST_CHECK_MSG(SourceOn[1], "the source was on before the request: it is off");
    UserSetDisplayOnDesktop(&Devices[1], FALSE);

    for (Updates = 0; gUserDisplayConfigurationPending != 0 && Updates < 20; Updates++)
        co_UserProcessDisplayConfigurationUpdate();
    HOST_CHECK_MSG(gUserDisplayConfigurationPending == 0, "updates go on without end after a failed request");

    FailAttach = FALSE;
    HOST_CHECK(ChangeSecond(0, 1360) == DISP_CHANGE_SUCCESSFUL);
    CheckDesktop("the requested display joins", 3);
    AnnounceSwitches = FALSE;
    SetLost(2);
    Lost[1] = FALSE;
    HOST_CHECK(ApplySecond(0) == DISP_CHANGE_SUCCESSFUL);
    CheckDesktop("the configured display joins", 3);
    gUserDisplayConfigurationPending = 0;
}

static VOID CheckNoOperation(VOID)
{
    ULONG i;

    HOST_CHECK(gDisplayBatch == DisplayBatchNone);
    HOST_CHECK_MSG(gpDisplayJoinThread == NULL, "a join is still open while the user lock is free");
    for (i = 0; i < DISPLAY_COUNT; i++)
        HOST_CHECK_MSG(!Devices[i].bSourceOnToJoin, "source %u still waits for the end of its join", i);
}

/* Two displays that nobody arranged get a monitor at once, and no layout of them is known */
static VOID TestTwoNewDisplays(BOOL KeepSessionDetach)
{
    Start(3);
    SetLost(6);
    ForgetLayouts();
    MainSaved = TRUE;
    Lost[1] = Lost[2] = FALSE;
    if (KeepSessionDetach)
        Update();
    else
        HOST_CHECK(UserChangeDisplaySettings(NULL, NULL, 0, NULL) == DISP_CHANGE_SUCCESSFUL);
    CheckDesktop("two displays join at once", 7);
    MainSaved = FALSE;
}

/* The desktop is on the display Only alone; the sources of the others are off, though their monitors are connected */
static VOID StartOnly(ULONG Displays, ULONG Only)
{
    Start(Displays);
    if (Displays == 2)
    {
        Lost[2] = TRUE;
        SourceOn[2] = FALSE;
    }
    /* Of three displays, only winlogon gets the second one alone */
    LogonProcess = TRUE;
    HOST_CHECK(UserSetDisplayTopology(Only == 0 ? SDC_TOPOLOGY_INTERNAL : SDC_TOPOLOGY_EXTERNAL, TRUE, FALSE) == ERROR_SUCCESS);
    LogonProcess = FALSE;
    HOST_CHECK(gpmdev->cDev == 1 && DesktopDisplay(Only) != NULL && SourceOn[Only]);
    HOST_CHECK(!SourceOn[1 - Only] && (Displays < 3 || !SourceOn[2]));
    AnnounceSwitches = TRUE;
    AnnouncedDevice = 1 - Only;
}

static VOID FinishUpdates(const char *Case)
{
    ULONG Updates;

    for (Updates = 0; gUserDisplayConfigurationPending != 0 && Updates < 20; Updates++)
        co_UserProcessDisplayConfigurationUpdate();
    HOST_CHECK_MSG(Updates < 20, "%s: updates go on without end", Case);
}

static VOID CheckOnly(const char *Case, ULONG Only)
{
    ULONG i;

    FinishUpdates(Case);
    HOST_CHECK_MSG(gpmdev->cDev == 1 && DesktopDisplay(Only) != NULL, "%s: display %u is not the only one", Case, Only);
    HOST_CHECK_MSG(Devices[Only].StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE, "%s: display %u is not the main one", Case, Only);
    for (i = 0; i < DISPLAY_COUNT; i++)
        HOST_CHECK_MSG(SourceOn[i] == (i == Only), "%s: source %u is %s", Case, i, SourceOn[i] ? "on" : "off");
    CheckNoOperation();
    CheckNothingHeld();
}

/* A topology finds a display that is connected although its source is off */
static VOID TestTopology(VOID)
{
    ULONG Changes, i;

    StartOnly(2, 1);
    HOST_CHECK(UserSetDisplayTopology(SDC_TOPOLOGY_INTERNAL, TRUE, FALSE) == ERROR_SUCCESS);
    CheckOnly("back to the first display", 0);

    StartOnly(3, 1);
    Changes = SourceChanges[2];
    HOST_CHECK(UserSetDisplayTopology(SDC_TOPOLOGY_INTERNAL, TRUE, FALSE) == ERROR_SUCCESS);
    CheckOnly("back to the first display of three", 0);
    HOST_CHECK_MSG(SourceSwitches[2] == 1, "a display the topology does not use was switched %u times", SourceSwitches[2]);
    HOST_CHECK(SourceChanges[2] == Changes);

    StartOnly(2, 0);
    HOST_CHECK(UserSetDisplayTopology(SDC_TOPOLOGY_EXTERNAL, TRUE, FALSE) == ERROR_SUCCESS);
    CheckOnly("to the second display", 1);

    /* A topology that is already set switches no output, which a monitor would show as a flicker */
    for (i = 0; i < 4; i++)
    {
        StartOnly(2 + i / 2, i % 2);
        Changes = SourceSwitches[1 - i % 2];
        LogonProcess = TRUE;
        HOST_CHECK(UserSetDisplayTopology(i % 2 == 0 ? SDC_TOPOLOGY_INTERNAL : SDC_TOPOLOGY_EXTERNAL, TRUE, FALSE) == ERROR_SUCCESS);
        CheckOnly("the topology that is set already", i % 2);
        HOST_CHECK_MSG(SourceSwitches[1 - i % 2] == Changes, "display %u of %u stays alone: the other source was switched %u times",
                       i % 2, 2 + i / 2, SourceSwitches[1 - i % 2] - Changes);
        HOST_CHECK(UserSetDisplayTopology(i % 2 == 0 ? SDC_TOPOLOGY_INTERNAL : SDC_TOPOLOGY_EXTERNAL, FALSE, FALSE) == ERROR_SUCCESS);
        CheckOnly("a trial of the topology that is set already", i % 2);
        LogonProcess = FALSE;
    }

    /* The second connected display is the external one, also when the first two are both off */
    StartOnly(3, 1);
    Lost[0] = TRUE;
    HOST_CHECK(UserSetDisplayTopology(SDC_TOPOLOGY_EXTERNAL, TRUE, FALSE) == ERROR_SUCCESS);
    CheckOnly("the third is the external one", 2);
    Lost[0] = FALSE;
    Changes = SourceSwitches[0];
    HOST_CHECK(UserSetDisplayTopology(SDC_TOPOLOGY_EXTERNAL, TRUE, FALSE) == ERROR_SUCCESS);
    FinishUpdates("the second is an external one again");
    HOST_CHECK(gpmdev->cDev == 2 && DesktopDisplay(0) == NULL && DesktopDisplay(1) != NULL && DesktopDisplay(2) != NULL);
    HOST_CHECK(DesktopDisplay(1) == NULL || (Devices[1].StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE));
    HOST_CHECK(SourceSwitches[0] == Changes);

    for (i = 0; i < 2; i++)
    {
        StartOnly(2, i);
        HOST_CHECK(UserSetDisplayTopology(SDC_TOPOLOGY_EXTEND, TRUE, FALSE) == ERROR_SUCCESS);
        FinishUpdates("extend");
        CheckDesktop("extend", 3);
        CheckNoOperation();

        StartOnly(2, i);
        HOST_CHECK(UserSetDisplayTopology(SDC_TOPOLOGY_CLONE, TRUE, FALSE) == ERROR_SUCCESS);
        FinishUpdates("duplicate");
        HOST_CHECK(gpmdev->cDev == 2 && SourceOn[0] && SourceOn[1]);
        HOST_CHECK(UserIsDuplicateOf(DesktopDisplay(0), DesktopDisplay(1)));
        CheckNoOperation();
        CheckNothingHeld();

        /* The display cannot join, so its source goes off again */
        StartOnly(2, i);
        FailAttach = TRUE;
        HOST_CHECK(UserSetDisplayTopology(SDC_TOPOLOGY_EXTEND, TRUE, FALSE) == ERROR_GEN_FAILURE);
        CheckOnly("extend fails", i);
        FailAttach = TRUE;
        HOST_CHECK(UserSetDisplayTopology(i == 0 ? SDC_TOPOLOGY_EXTERNAL : SDC_TOPOLOGY_INTERNAL, TRUE, FALSE) == ERROR_GEN_FAILURE);
        CheckOnly("the change to the other display fails", i);

        /* A trial switches nothing, and neither does a display without a monitor stay on */
        StartOnly(2, i);
        Changes = SourceChanges[1 - i];
        (VOID)UserSetDisplayTopology(SDC_TOPOLOGY_EXTEND, FALSE, FALSE);
        CheckOnly("a trial", i);
        HOST_CHECK(SourceChanges[1 - i] == Changes);
        Lost[1 - i] = TRUE;
        HOST_CHECK(UserSetDisplayTopology(SDC_TOPOLOGY_EXTEND, TRUE, FALSE) == ERROR_GEN_FAILURE);
        CheckOnly("no other monitor", i);
        HOST_CHECK_MSG(SourceChanges[1 - i] == Changes, "a source without a monitor was switched");
    }
}

/* A stored topology keeps every display it does not use off at the next start, and leaves one without a monitor alone */
static VOID TestStoredTopology(ULONG Only, BOOL ThirdSourceOn, BOOL ThirdLost)
{
    const BOOL Third = Only == 1 && !ThirdLost;
    ULONG Switches, i;

    StartOnly(3, 1 - Only);
    AnnounceSwitches = FALSE;
    SourceOn[2] = ThirdSourceOn;
    Devices[2].bSourceOff = !ThirdSourceOn;
    Lost[2] = ThirdLost;
    Switches = SourceSwitches[2];
    for (i = 0; i < DISPLAY_COUNT; i++)
        StoredAttach[i] = MAXULONG;
    Writable = TRUE;
    HOST_CHECK(UserSetDisplayTopology(Only == 0 ? SDC_TOPOLOGY_INTERNAL : SDC_TOPOLOGY_EXTERNAL, TRUE, TRUE) == ERROR_SUCCESS);
    Writable = FALSE;
    FinishUpdates("a stored topology");
    HOST_CHECK(gpmdev->cDev == (Third ? 2 : 1) && DesktopDisplay(Only) != NULL && (DesktopDisplay(2) != NULL) == Third);
    HOST_CHECK_MSG(StoredAttach[Only] == 1 && StoredAttach[1 - Only] == 0, "display %u only: stored %u and %u", Only,
                   StoredAttach[0], StoredAttach[1]);
    HOST_CHECK_MSG(StoredAttach[2] == (ThirdLost ? MAXULONG : (ULONG)Third), "display %u only: the third is stored as %u", Only, StoredAttach[2]);
    HOST_CHECK_MSG(SourceSwitches[2] == Switches + (Third && !ThirdSourceOn), "display %u only: the source of the third was switched", Only);
    CheckNoOperation();
    CheckNothingHeld();
}

/* The paths a program supplies name a display whose source is off */
static VOID TestSuppliedConfig(VOID)
{
    DISPLAYCONFIG_PATH_INFO Paths[2];
    ULONG Changes, i;

    RtlZeroMemory(Paths, sizeof(Paths));
    for (i = 0; i < 2; i++)
    {
        Paths[i].flags = DISPLAYCONFIG_PATH_ACTIVE;
        Paths[i].sourceInfo.adapterId.LowPart = 1;
        Paths[i].sourceInfo.id = i;
        Paths[i].sourceInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
    }
    StartOnly(2, 0);
    Changes = SourceChanges[1];
    (VOID)UserSetSuppliedDisplayConfig(2, Paths, 0, NULL, SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_VALIDATE);
    CheckOnly("a trial of a configuration", 0);
    HOST_CHECK(SourceChanges[1] == Changes);

    FailAttach = TRUE;
    HOST_CHECK(UserSetSuppliedDisplayConfig(2, Paths, 0, NULL, SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_APPLY) == ERROR_GEN_FAILURE);
    CheckOnly("a configuration that fails", 0);
    FailAttach = FALSE;

    /* The second path has a mode that does not exist, after the first one switched a source on */
    StartOnly(3, 0);
    Paths[0].sourceInfo.id = 1;
    Paths[1].sourceInfo.id = 2;
    Paths[1].sourceInfo.modeInfoIdx = 0;
    HOST_CHECK(UserSetSuppliedDisplayConfig(2, Paths, 0, NULL, SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_APPLY) == ERROR_INVALID_PARAMETER);
    CheckOnly("a configuration with a bad mode", 0);

    StartOnly(2, 0);
    Paths[0].sourceInfo.id = 0;
    Paths[1].sourceInfo.id = 1;
    Paths[1].sourceInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
    HOST_CHECK(UserSetSuppliedDisplayConfig(2, Paths, 0, NULL, SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_APPLY) == ERROR_SUCCESS);
    FinishUpdates("a configuration");
    CheckDesktop("a configuration", 3);
    CheckNoOperation();

    /* The same with a mode of its own for the display that is off */
    for (i = 0; i < 2; i++)
    {
        DISPLAYCONFIG_MODE_INFO Mode;

        RtlZeroMemory(&Mode, sizeof(Mode));
        Mode.infoType = DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE;
        Mode.sourceMode.width = i == 0 ? Modes[1][0].dmPelsWidth : 999;
        Mode.sourceMode.height = i == 0 ? Modes[1][0].dmPelsHeight : 777;
        Mode.sourceMode.position.x = 1360;
        Mode.sourceMode.pixelFormat = DISPLAYCONFIG_PIXELFORMAT_32BPP;
        Paths[1].sourceInfo.modeInfoIdx = 0;
        StartOnly(2, 0);
        if (i == 0)
        {
            HOST_CHECK(UserSetSuppliedDisplayConfig(2, Paths, 1, &Mode, SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_APPLY) == ERROR_SUCCESS);
            FinishUpdates("a configuration with a mode");
            CheckDesktop("a configuration with a mode", 3);
        }
        else
        {
            HOST_CHECK(UserSetSuppliedDisplayConfig(2, Paths, 1, &Mode, SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_APPLY) == ERROR_BAD_CONFIGURATION);
            CheckOnly("a configuration with a mode the display lacks", 0);
        }
        CheckNoOperation();
    }
}

typedef enum { ApplyStored, ChangeByName, ProcessUpdate, OtherChanges } OTHER_CHANGE;

static OTHER_CHANGE OtherChange;
static ULONG Unlocks;

/* A display that joined asks for another update when its source announced a change */
static VOID ProcessEvent(VOID)
{
    InterlockedOr(&gUserDisplayConfigurationPending, DISPLAY_UPDATE_EVENT);
    co_UserProcessDisplayConfigurationUpdate();
}

static VOID ChangeDisplays(VOID)
{
    if (OtherChange == ApplyStored)
        HOST_CHECK(UserChangeDisplaySettings(NULL, NULL, 0, NULL) == DISP_CHANGE_SUCCESSFUL);
    else if (OtherChange == ChangeByName)
        HOST_CHECK(ChangeSecond(0, 1024) == DISP_CHANGE_SUCCESSFUL);
    else
        ProcessEvent();
}

static void *OtherThread(void *Context)
{
    ChangeDisplays();
    /* An event of this thread belongs to no join of the other one */
    HOST_CHECK(gpDisplayJoinThread == NULL);
    return NULL;
}

static VOID ChangeOnOtherThread(VOID)
{
    pthread_t Thread;
    int Created, Joined;

    Unlocked = NULL;
    Unlocks++;
    CheckNoOperation();
    Created = pthread_create(&Thread, NULL, OtherThread, NULL);
    Joined = Created == 0 ? pthread_join(Thread, NULL) : 0;
    HOST_CHECK(Created == 0 && Joined == 0);
    CheckNoOperation();
}

static VOID ChangeOnSameThread(VOID)
{
    Unlocked = NULL;
    Unlocks++;
    CheckNoOperation();
    ChangeDisplays();
    CheckNoOperation();
}

/* While a change shows the new desktop it gives up the user lock, and another change starts and ends */
static VOID TestChangeMeanwhile(VOID (*Meanwhile)(VOID), OTHER_CHANGE Change, ULONG First, BOOL Announce)
{
    ULONG Updates;

    Start(2);
    MainSaved = TRUE;
    SetLost(2);
    Lost[1] = FALSE;
    AnnounceSwitches = Announce;
    AnnouncedDevice = 1;
    OtherChange = Change;
    Unlocks = 0;
    Unlocked = Meanwhile;
    if (First == 0)
        ProcessEvent();
    else if (First == 1)
        HOST_CHECK(ChangeSecond(0, 1360) == DISP_CHANGE_SUCCESSFUL);
    else
        HOST_CHECK(ApplySecond(0) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK_MSG(Unlocks == 1, "change %u during %u: the lock was given up %u times", Change, First, Unlocks);
    Unlocked = NULL;
    CheckNoOperation();
    HOST_CHECK(gpmdev->cDev == 2 && DesktopDisplay(1) != NULL && SourceOn[1]);
    CheckNothingHeld();
    for (Updates = 0; gUserDisplayConfigurationPending != 0 && Updates < 20; Updates++)
        co_UserProcessDisplayConfigurationUpdate();
    HOST_CHECK(gUserDisplayConfigurationPending == 0);
    MainSaved = FALSE;
}

/* One display joins and shows the desktop, the other cannot and is off before anyone else can change the displays */
static VOID SecondLeftOffMeanwhile(VOID)
{
    HOST_CHECK_MSG(!SourceOn[2], "the source of the display that could not join is on while the lock is free");
    ChangeOnOtherThread();
}

static VOID TestFailedJoinMeanwhile(VOID)
{
    ULONG Count = ModeCounts[2];

    Start(3);
    MainSaved = TRUE;
    SetLost(6);
    ModeCounts[2] = 0;
    OtherChange = ApplyStored;
    Unlocks = 0;
    Unlocked = SecondLeftOffMeanwhile;
    SetLost(0);
    HOST_CHECK(Unlocks == 1);
    Unlocked = NULL;
    CheckNoOperation();
    CheckDesktop("one of two joins with another change meanwhile", 3);
    HOST_CHECK(!SourceOn[2]);
    ModeCounts[2] = Count;
    Update();
    CheckDesktop("the other joins later", 7);
    MainSaved = FALSE;
}

/* The device of a display that is not in use goes while the lock is free, and its memory gets another use */
static ULONG FreedDevice, ReusedAs;

static VOID DeviceFreedMeanwhile(VOID)
{
    Unlocked = NULL;
    Unlocks++;
    RtlCopyMemory(Devices[FreedDevice].szWinDeviceName, Devices[ReusedAs].szWinDeviceName, sizeof(Devices[FreedDevice].szWinDeviceName));
}

static VOID TestOffDisplayFreed(VOID)
{
    Start(3);
    HOST_CHECK(UserSetDisplayTopology(SDC_TOPOLOGY_INTERNAL, TRUE, FALSE) == ERROR_SUCCESS);
    CheckDesktop("internal only before", 1);
    Writable = TRUE;
    StoredAttach[1] = 2;
    Unlocks = 0;
    FreedDevice = 2;
    ReusedAs = 1;
    Unlocked = DeviceFreedMeanwhile;
    HOST_CHECK(UserSetDisplayTopology(SDC_TOPOLOGY_EXTERNAL, TRUE, TRUE) == ERROR_SUCCESS);
    HOST_CHECK(Unlocks == 1 && DesktopDisplay(1) != NULL);
    HOST_CHECK_MSG(StoredAttach[1] == 1, "the display that shows the desktop is stored as %u, through a freed device", StoredAttach[1]);
    Writable = FALSE;
}

static VOID TestDuplicateFreed(VOID)
{
    UNICODE_STRING Name;
    DEVMODEW Mode;

    StartOnly(3, 0);
    HOST_CHECK(UserSetDisplayTopology(SDC_TOPOLOGY_CLONE, TRUE, FALSE) == ERROR_SUCCESS);
    FinishUpdates("duplicate");
    HOST_CHECK(gpmdev->cDev == 3 && UserIsDuplicateOf(DesktopDisplay(0), DesktopDisplay(1)) &&
               UserIsDuplicateOf(DesktopDisplay(0), DesktopDisplay(2)));
    Mode = Modes[0][DesktopDisplay(0)->pdmwDev->dmPelsWidth == 1360 ? 1 : 0];
    Mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
    Writable = TRUE;
    RtlZeroMemory(Stores, sizeof(Stores));
    Unlocks = 0;
    FreedDevice = 2;
    ReusedAs = 1;
    Unlocked = DeviceFreedMeanwhile;
    RtlInitUnicodeString(&Name, Devices[0].szWinDeviceName);
    HOST_CHECK(UserChangeDisplaySettings(&Name, &Mode, CDS_UPDATEREGISTRY, NULL) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK_MSG(Unlocks == 1, "the lock was given up %u times", Unlocks);
    HOST_CHECK_MSG(Stores[1] == 1, "the second display is stored %u times, also through a freed device", Stores[1]);
    Writable = FALSE;
}

static VOID TestKeptOff(VOID)
{
    ULONG Changes;

    Start(2);
    SetLost(6);
    Devices[1].bLeftThisSession = TRUE;
    Changes = SourceChanges[1];
    SetLost(4);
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

static VOID SetPlace(ULONG Index, LONG x, LONG y)
{
    Pdevs[Index].pdmwDev->dmFields |= DM_POSITION;
    Pdevs[Index].pdmwDev->dmPosition.x = x;
    Pdevs[Index].pdmwDev->dmPosition.y = y;
}

/* Three displays, two of them at the same place: they duplicate each other, unless a move failed */
static VOID TestSharedPlace(VOID)
{
    STORED_DISPLAY aStored[MULTI_LAYOUT_MAX_DISPLAYS] = { 0 };
    ULONG cStored, i;

    StartDesktop(3);
    for (i = 0; i < 2; i++)
    {
        SetPlace(0, 0, 0);
        SetPlace(1, 1360, 0);
        SetPlace(2, 1360, 0);
        gbDisplayMoveFailed = i != 0;
        cStored = UserStoreUnarrangedDisplays(aStored, 0);
        HOST_CHECK(cStored == 3 && aStored[0].dm.dmPosition.x == 0 && aStored[1].dm.dmPosition.x == 1360);
        HOST_CHECK_MSG(aStored[2].dm.dmPosition.x == (i ? 2720 : 1360) && aStored[2].dm.dmPosition.y == 0 && (aStored[2].dm.dmFields & DM_POSITION),
                       "the third display goes to %d, move failed %u", (int)aStored[2].dm.dmPosition.x, i);
    }

    /* Below each other is another place */
    SetPlace(2, 1360, 765);
    HOST_CHECK(UserStoreUnarrangedDisplays(aStored, 0) == 3);
    HOST_CHECK(aStored[2].dm.dmPosition.x == 1360 && aStored[2].dm.dmPosition.y == 765);

    SetPlace(2, -1360, 0);
    HOST_CHECK(UserStoreUnarrangedDisplays(aStored, 0) == 3);
    HOST_CHECK(aStored[2].dm.dmPosition.x == -1360 && aStored[2].dm.dmPosition.y == 0);

    /* The place of a display that leaves is free, and one without a place takes none */
    for (i = 0; i < 2; i++)
    {
        RtlZeroMemory(aStored, sizeof(aStored));
        aStored[0].pGraphicsDevice = &Devices[0];
        aStored[0].bAttach = i != 0;
        aStored[0].dm.dmFields = i ? 0 : DM_POSITION;
        aStored[0].dm.dmPosition.y = 765;
        SetPlace(1, 0, 0);
        SetPlace(2, 0, 765);
        HOST_CHECK(UserStoreUnarrangedDisplays(aStored, 1) == 3);
        HOST_CHECK_MSG(aStored[1].dm.dmPosition.y == 0 && aStored[2].dm.dmPosition.x == 0 && aStored[2].dm.dmPosition.y == 765,
                       "case %u: a free place is not taken", i);
    }

    /* With one display left there is no layout to arrange */
    HOST_CHECK(UserDetachDisplay(&Pdevs[2]) && gbDisplayMoveFailed);
    HOST_CHECK(UserDetachDisplay(&Pdevs[1]) && !gbDisplayMoveFailed);
    gbDisplayMoveFailed = FALSE;
}

/* The main display has settings, and another one that shows the same has none */
static VOID TestSharedMainPlace(BOOL Failed)
{
    StartDesktop(2);
    SetPlace(0, 0, 0);
    SetPlace(1, 0, 0);
    MainSaved = MainPlaceSaved = TRUE;
    gbDisplayMoveFailed = Failed;
    HOST_CHECK(UserApplyStoredDisplaySettings(0, TRUE) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK_MSG(Pdevs[1].pdmwDev->dmPosition.x == (Failed ? 1360 : 0), "the other display is at %d, move failed %u",
                   (int)Pdevs[1].pdmwDev->dmPosition.x, Failed);
    HOST_CHECK(Pdevs[0].pdmwDev->dmPosition.x == 0 && !gbDisplayMoveFailed);
    MainSaved = MainPlaceSaved = FALSE;
    CheckNothingHeld();
}

/* The main display goes back to its saved size, and the one that shows the same follows it */
static VOID TestDuplicateFollows(VOID)
{
    ULONG i;

    StartDesktop(2);
    for (i = 0; i < 2; i++)
    {
        SetMode(&Pdevs[i], &Modes[i][1]);
        SetPlace(i, 0, 0);
    }
    MainSaved = MainPlaceSaved = TRUE;
    HOST_CHECK(UserApplyStoredDisplaySettings(0, TRUE) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK_MSG(Pdevs[0].pdmwDev->dmPelsWidth == 1360 && Pdevs[1].pdmwDev->dmPelsWidth == 1360 && Pdevs[1].pdmwDev->dmPosition.x == 0,
                   "the main display is %u wide, the other %u at %d", Pdevs[0].pdmwDev->dmPelsWidth, Pdevs[1].pdmwDev->dmPelsWidth,
                   (int)Pdevs[1].pdmwDev->dmPosition.x);
    MainSaved = MainPlaceSaved = FALSE;
    CheckNothingHeld();
}

/* No display is at the origin, and the main one is not the nearest: it stays the main one */
static VOID TestMainAwayFromOrigin(VOID)
{
    StartDesktop(3);
    SetPlace(0, 2720, 0);
    SetPlace(1, 1360, 0);
    SetPlace(2, 4080, 0);
    UserDisplayChangeDone(NULL);
    HOST_CHECK_MSG((Devices[0].StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) && !(Devices[1].StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE),
                   "the main display changed");
    Pdevs[1].pGraphicsDevice = NULL;
    UserDisplayChangeDone(NULL);
    HOST_CHECK(Devices[0].StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE);
    Pdevs[1].pGraphicsDevice = &Devices[1];

    /* The main display is the last one, after one without a device */
    Devices[0].StateFlags &= ~DISPLAY_DEVICE_PRIMARY_DEVICE;
    Devices[2].StateFlags |= DISPLAY_DEVICE_PRIMARY_DEVICE;
    Pdevs[0].pGraphicsDevice = NULL;
    UserDisplayChangeDone(NULL);
    HOST_CHECK((Devices[2].StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) && !(Devices[1].StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE));
    Pdevs[0].pGraphicsDevice = &Devices[0];
}

/* The windows kept their pictures, but a desktop with another color depth is painted again as a whole */
static VOID TestColorDepth(VOID)
{
    static const ULONG Depths[] = { 16, 16, 32 };
    static const ULONG ExpectedRedraws[] = { 1, 0, 1 };
    ULONG i;

    StartDesktop(2);
    PicturesKept = TRUE;
    for (i = 0; i < 3; i++)
    {
        GlobalPdev.gdiinfo.cBitsPixel = Depths[i];
        Redraws = PictureRedraws = 0;
        UserDisplayChangeDone(NULL);
        HOST_CHECK_MSG(PictureRedraws == 1, "%u: the lost pictures were painted %u times", i, PictureRedraws);
        HOST_CHECK_MSG(Redraws == ExpectedRedraws[i], "%u: the desktop was painted %u times", i, Redraws);
        HOST_CHECK_MSG(BroadcastDepth == Depths[i], "%u: the windows were told %u bits", i, BroadcastDepth);
        HOST_CHECK(ServerInfo.BitCount == Depths[i] && ServerInfo.BitsPixel == Depths[i] && ServerInfo.Planes == 1);
    }
    PicturesKept = FALSE;
    CheckNothingHeld();
}

/* A change that is refused before anything moved leaves the layout as arranged as it was, and a try repairs nothing */
static VOID TestNothingMoved(VOID)
{
    static const DWORD Flags[] = { CDS_TEST, CDS_NORESET, 0 };
    STORED_DISPLAY aStored[2];
    ULONG i;

    for (i = 0; i < 3; i++)
    {
        StartDesktop(2);
        gbDisplayMoveFailed = FALSE;
        RtlZeroMemory(aStored, sizeof(aStored));
        HOST_CHECK(UserStoreUnarrangedDisplays(aStored, 0) == 2);
        aStored[1].dm.dmPelsWidth = 77;
        HOST_CHECK(UserApplyDisplaySettings(aStored, 2, Flags[i], NULL) != DISP_CHANGE_SUCCESSFUL);
        HOST_CHECK_MSG(!gbDisplayMoveFailed, "flags %#x count as a failed move", Flags[i]);

        RtlZeroMemory(aStored, sizeof(aStored));
        HOST_CHECK(UserStoreUnarrangedDisplays(aStored, 0) == 2);
        gbDisplayMoveFailed = TRUE;
        HOST_CHECK(UserApplyDisplaySettings(aStored, 2, Flags[i], NULL) == DISP_CHANGE_SUCCESSFUL);
        HOST_CHECK_MSG(gbDisplayMoveFailed == (Flags[i] != 0), "flags %#x: move failed %d afterwards", Flags[i], gbDisplayMoveFailed);
        gbDisplayMoveFailed = FALSE;
    }
}

/* The driver stores a mode at the origin for a display that nobody placed: going back to it moves the display nowhere */
static VOID TestSeededPlace(BOOL AllDisplays, BOOL Changed)
{
    UNICODE_STRING Name;
    DEVMODEW Mode;
    LONG Result;

    StartDesktop(2);
    Unarranged[1] = TRUE;
    RtlInitUnicodeString(&Name, Devices[1].szWinDeviceName);
    if (Changed)
    {
        Mode = Modes[1][1];
        Result = IntChangeDisplaySettings(&Name, &Mode, CDS_FULLSCREEN, FALSE);
        HOST_CHECK(Result == DISP_CHANGE_SUCCESSFUL && Pdevs[1].pdmwDev->dmPelsWidth == 1024);
    }
    Seeded[1] = MainSaved = MainPlaceSaved = TRUE;
    Result = IntChangeDisplaySettings(AllDisplays ? NULL : &Name, NULL, 0, FALSE);
    HOST_CHECK_MSG(Result == DISP_CHANGE_SUCCESSFUL, "all %u, changed %u: returned %d", AllDisplays, Changed, (int)Result);
    HOST_CHECK_MSG(gpmdev->cDev == 2 && Pdevs[1].pdmwDev->dmPosition.x == 1360 && Pdevs[1].pdmwDev->dmPosition.y == 0 &&
                   Pdevs[1].pdmwDev->dmPelsWidth == 1360, "all %u, changed %u: %u displays, the second is %u wide at %d,%d",
                   AllDisplays, Changed, gpmdev->cDev, Pdevs[1].pdmwDev->dmPelsWidth, (int)Pdevs[1].pdmwDev->dmPosition.x,
                   (int)Pdevs[1].pdmwDev->dmPosition.y);

    CheckNothingHeld();

    /* One that is off the desktop joins it beside the others */
    StartDesktop(1);
    Devices[1].cDevModes = ModeCounts[1];
    Result = IntChangeDisplaySettings(AllDisplays ? NULL : &Name, NULL, 0, FALSE);
    HOST_CHECK_MSG(Result == DISP_CHANGE_SUCCESSFUL && gpmdev->cDev == 2 && Pdevs[1].pdmwDev->dmPosition.x == 1360,
                   "all %u: returned %d, %u displays, the second joined at %d", AllDisplays, (int)Result, gpmdev->cDev,
                   gpmdev->cDev == 2 ? (int)Pdevs[1].pdmwDev->dmPosition.x : -1);
    Seeded[1] = MainSaved = MainPlaceSaved = Unarranged[1] = FALSE;
    CheckNothingHeld();
}

/* The driver stores no size for an output that was never on: going back to that is going back to the mode it starts with */
static VOID TestNoStoredSize(VOID)
{
    UNICODE_STRING Name;
    DEVMODEW Mode;
    ULONG Case, Wide, Modes1;
    LONG Result;

    RtlInitUnicodeString(&Name, Devices[1].szWinDeviceName);
    /* As wide as the mode it starts with, which the height tells apart */
    AddMode(1, 1360, 600);
    for (Case = 0; Case < 4; Case++)
    {
        StartDesktop(2);
        Unarranged[1] = TRUE;
        Mode = Modes[1][1];
        HOST_CHECK(IntChangeDisplaySettings(&Name, &Mode, CDS_FULLSCREEN, FALSE) == DISP_CHANGE_SUCCESSFUL);
        HOST_CHECK(Pdevs[1].pdmwDev->dmPelsWidth == 1024);
        Seeded[1] = SeededEmpty = MainSaved = MainPlaceSaved = TRUE;
        Modes1 = Devices[1].cDevModes;
        /* Case 2 is a monitor event, which keeps the mode of the session; in case 3 the monitor lists nothing */
        Wide = Case < 2 ? 1360 : 1024;
        if (Case == 3)
            Devices[1].cDevModes = 0;
        if (Case == 2)
        {
            Result = UserApplyStoredDisplaySettings(0, TRUE);
        }
        else
        {
            Result = IntChangeDisplaySettings(Case == 1 ? NULL : &Name, NULL, CDS_TEST, FALSE);
            HOST_CHECK(Case == 3 || Result == DISP_CHANGE_SUCCESSFUL);
            HOST_CHECK_MSG(gpmdev->cDev == 2 && Pdevs[1].pdmwDev->dmPelsWidth == 1024, "case %u: a trial changed the display", Case);
            Result = IntChangeDisplaySettings(Case == 1 ? NULL : &Name, NULL, 0, FALSE);
        }
        Devices[1].cDevModes = Modes1;
        HOST_CHECK_MSG(Case == 3 || Result == DISP_CHANGE_SUCCESSFUL, "case %u: returned %d", Case, (int)Result);
        HOST_CHECK_MSG(gpmdev->cDev == 2, "case %u: the display went off", Case);
        HOST_CHECK_MSG(Pdevs[1].pdmwDev->dmPelsWidth == Wide && Pdevs[1].pdmwDev->dmPelsHeight == 765 &&
                       Pdevs[1].pdmwDev->dmPosition.x == 1360 && Pdevs[1].pdmwDev->dmPosition.y == 0,
                       "case %u: the display is %ux%u at %d,%d", Case, Pdevs[1].pdmwDev->dmPelsWidth, Pdevs[1].pdmwDev->dmPelsHeight,
                       (int)Pdevs[1].pdmwDev->dmPosition.x, (int)Pdevs[1].pdmwDev->dmPosition.y);
        Seeded[1] = SeededEmpty = MainSaved = MainPlaceSaved = Unarranged[1] = FALSE;
        CheckNothingHeld();
    }

    /* One that the user took off, with no size either, goes off */
    StartDesktop(2);
    Seeded[1] = SeededEmpty = MainSaved = MainPlaceSaved = Chosen[1] = TRUE;
    HOST_CHECK(IntChangeDisplaySettings(&Name, NULL, 0, FALSE) == DISP_CHANGE_SUCCESSFUL && gpmdev->cDev == 1);
    Seeded[1] = SeededEmpty = MainSaved = MainPlaceSaved = Chosen[1] = FALSE;
    CheckNothingHeld();
    Devices[1].cDevModes = --ModeCounts[1];
}

/* What the display goes back to is the mode it joined in, not the one it shows and not the first one of its list */
static VOID TestStartMode(VOID)
{
    UNICODE_STRING Name;
    DEVMODEW Mode, Listed = Modes[1][1];
    ULONG Case;

    RtlInitUnicodeString(&Name, Devices[1].szWinDeviceName);
    /* The second mode differs from the first one in the size, then only in the frequency */
    for (Case = 0; Case < 8; Case++)
    {
        const BOOL Joined = Case & 1, Stored = Case & 2, Frequency = Case & 4;

        if (Frequency)
        {
            Modes[1][1] = Modes[1][0];
            Modes[1][1].dmDisplayFrequency = 75;
        }
        StartDesktop(Joined ? 1 : 2);
        Unarranged[1] = TRUE;
        if (Joined)
        {
            Devices[1].cDevModes = ModeCounts[1];
            SourceOn[1] = TRUE;
            Mode = Modes[1][1];
            Mode.dmPosition.x = 1360;
            HOST_CHECK(UserAttachDisplay(&Devices[1], &Mode) && gpmdev->cDev == 2);
        }
        Mode = Modes[1][Joined ? 0 : 1];
        Mode.dmPosition.x = 1360;
        Mode.dmFields |= DM_POSITION;
        SetMode(&Pdevs[1], &Mode);
        Seeded[1] = MainSaved = MainPlaceSaved = TRUE;
        SeededEmpty = !Stored;
        HOST_CHECK(UserEnumArrangedDisplaySettings(&Devices[1], &Pdevs[1], TRUE, &Mode) == STATUS_SUCCESS);
        HOST_CHECK_MSG(Mode.dmPelsWidth == (Stored || !Joined || Frequency ? 1360 : 1024), "case %u: goes back to %u", Case, Mode.dmPelsWidth);
        HOST_CHECK_MSG(Stored || Mode.dmDisplayFrequency == (Joined && Frequency ? 75 : 60), "case %u: goes back to %u Hz", Case, Mode.dmDisplayFrequency);
        HOST_CHECK((Mode.dmFields & DM_POSITION) && Mode.dmPosition.x == 1360);
        Modes[1][1] = Listed;
        Seeded[1] = SeededEmpty = MainSaved = MainPlaceSaved = Unarranged[1] = FALSE;
    }

    /* A stored size that lacks one side is none, and the mode shown now stands in when the monitor lists nothing */
    for (Case = 1; Case <= 2; Case++)
    {
        StartDesktop(2);
        Unarranged[1] = Seeded[1] = MainSaved = MainPlaceSaved = TRUE;
        SeededHalf = Case;
        HOST_CHECK(UserEnumArrangedDisplaySettings(&Devices[1], &Pdevs[1], TRUE, &Mode) == STATUS_SUCCESS);
        HOST_CHECK_MSG(Mode.dmPelsWidth == 1360 && Mode.dmPelsHeight == 765, "without size %u: %ux%u", Case, Mode.dmPelsWidth, Mode.dmPelsHeight);
        Devices[1].cDevModes = 0;
        Pdevs[1].pdmwDev->dmSize = FIELD_OFFSET(DEVMODEW, dmICMMethod);
        Pdevs[1].pdmwDev->dmDriverExtra = 16;
        HOST_CHECK(UserEnumArrangedDisplaySettings(&Devices[1], &Pdevs[1], TRUE, &Mode) == STATUS_SUCCESS);
        HOST_CHECK(Mode.dmPelsWidth == 1360 && Mode.dmPelsHeight == 765 && Mode.dmSize == sizeof(Mode) && Mode.dmDriverExtra == 0);
        SeededHalf = 0;
        Seeded[1] = MainSaved = MainPlaceSaved = Unarranged[1] = FALSE;
    }

    /* Without a key there are no settings to go back to, and a display that was arranged is not a new one */
    StartDesktop(2);
    HOST_CHECK(!NT_SUCCESS(UserEnumArrangedDisplaySettings(&Devices[1], &Pdevs[1], TRUE, &Mode)));
    HOST_CHECK(IntChangeDisplaySettings(&Name, NULL, 0, FALSE) != DISP_CHANGE_SUCCESSFUL && gpmdev->cDev == 2);
    HOST_CHECK(!UserNewDisplayMode(&Devices[1], &Mode));
    CheckNothingHeld();
}

/* A program that takes the display off and turns it on in another mode does not choose the mode that it goes back to */
static VOID TestStartModeAfterRejoin(VOID)
{
    UNICODE_STRING Name;
    DEVMODEW Mode;
    ULONG Case;

    RtlInitUnicodeString(&Name, Devices[1].szWinDeviceName);
    /* In case 1 the display was off at first and joined as a new one, in case 2 in the place of one that had another mode */
    for (Case = 0; Case < 3; Case++)
    {
        Seeded[1] = SeededEmpty = MainSaved = MainPlaceSaved = Unarranged[1] = TRUE;
        StartDesktop(Case == 0 ? 2 : 1);
        if (Case == 2)
            EngpRememberStartMode(&Devices[1], &Modes[1][1]);
        if (Case != 0)
        {
            HOST_CHECK(IntChangeDisplaySettings(NULL, NULL, 0, FALSE) == DISP_CHANGE_SUCCESSFUL);
            HOST_CHECK_MSG(gpmdev->cDev == 2 && Pdevs[1].pdmwDev->dmPelsWidth == 1360, "%u displays after the join", gpmdev->cDev);
        }
        RtlZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        Mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_POSITION;
        HOST_CHECK(IntChangeDisplaySettings(&Name, &Mode, 0, FALSE) == DISP_CHANGE_SUCCESSFUL && gpmdev->cDev == 1);
        Mode = Modes[1][1];
        Mode.dmFields |= DM_POSITION;
        Mode.dmPosition.x = 1360;
        HOST_CHECK(IntChangeDisplaySettings(&Name, &Mode, 0, FALSE) == DISP_CHANGE_SUCCESSFUL);
        HOST_CHECK(gpmdev->cDev == 2 && Pdevs[1].pdmwDev->dmPelsWidth == 1024);
        HOST_CHECK(IntChangeDisplaySettings(&Name, NULL, 0, FALSE) == DISP_CHANGE_SUCCESSFUL && gpmdev->cDev == 2);
        HOST_CHECK_MSG(Pdevs[1].pdmwDev->dmPelsWidth == 1360 && Pdevs[1].pdmwDev->dmPosition.x == 1360, "case %u: went back to %u at %d",
                       Case, Pdevs[1].pdmwDev->dmPelsWidth, (int)Pdevs[1].pdmwDev->dmPosition.x);
        Seeded[1] = SeededEmpty = MainSaved = MainPlaceSaved = Unarranged[1] = FALSE;
        CheckNothingHeld();
    }
}

/* Three displays: the second and the third have the same stored values */
static VOID TestStoredPlaces(VOID)
{
    UNICODE_STRING Name;
    ULONG Case, i;

    MainSaved = MainPlaceSaved = TRUE;
    Seeded[1] = Seeded[2] = Unarranged[1] = Unarranged[2] = TRUE;

    /* Two that nobody placed join side by side; two that the user placed together stay together */
    for (Case = 0; Case < 2; Case++)
    {
        Chosen[1] = Chosen[2] = Case != 0;
        SeededX = Case ? 1360 : 0;
        StartDesktop(1);
        for (i = 1; i < 3; i++)
            Devices[i].cDevModes = ModeCounts[i];
        HOST_CHECK(IntChangeDisplaySettings(NULL, NULL, 0, FALSE) == DISP_CHANGE_SUCCESSFUL && gpmdev->cDev == 3);
        HOST_CHECK_MSG(Pdevs[1].pdmwDev->dmPosition.x == 1360 && Pdevs[2].pdmwDev->dmPosition.x == (Case ? 1360 : 2720),
                       "case %u: the displays joined at %d and %d", Case, (int)Pdevs[1].pdmwDev->dmPosition.x,
                       (int)Pdevs[2].pdmwDev->dmPosition.x);
        CheckNothingHeld();
    }

    /* Two on the desktop that show the same for this session go on doing so */
    Chosen[1] = Chosen[2] = FALSE;
    SeededX = 0;
    StartDesktop(3);
    SetPlace(2, 1360, 0);
    HOST_CHECK(IntChangeDisplaySettings(NULL, NULL, 0, FALSE) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(gpmdev->cDev == 3 && Pdevs[1].pdmwDev->dmPosition.x == 1360 && Pdevs[2].pdmwDev->dmPosition.x == 1360);

    /* The origin that the user chose is a place like any other */
    Chosen[1] = Chosen[2] = TRUE;
    StartDesktop(2);
    RtlInitUnicodeString(&Name, Devices[1].szWinDeviceName);
    HOST_CHECK(IntChangeDisplaySettings(&Name, NULL, 0, FALSE) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK_MSG(Pdevs[1].pdmwDev->dmPosition.x == 0, "the display went to %d instead of its stored place",
                   (int)Pdevs[1].pdmwDev->dmPosition.x);

    MainSaved = MainPlaceSaved = FALSE;
    for (i = 1; i < 3; i++)
        Seeded[i] = Unarranged[i] = Chosen[i] = FALSE;
    CheckNothingHeld();
}

/* Settings that are only stored need the output of the display just when its device lists nothing without it */
static VOID TestStoreOnly(VOID)
{
    ULONG Changes, Lists;
    LONG Held;

    for (Lists = 0; Lists < 2; Lists++)
    {
        ListsWhileOff = Lists != 0;
        Start(2);
        SetLost(2);
        Lost[1] = FALSE;
        Changes = ListRefreshes[1];
        HOST_CHECK(ChangeSecond(CDS_NORESET | CDS_TEST, 1360) == (Lists ? DISP_CHANGE_SUCCESSFUL : DISP_CHANGE_BADMODE));
        HOST_CHECK_MSG(ListRefreshes[1] == Changes, "a test of the settings reads the modes again");
        Changes = SourceChanges[1];
        Held = HostPoolAllocations - HostPoolFrees;
        HOST_CHECK(ChangeSecond(CDS_NORESET, 1360) == DISP_CHANGE_SUCCESSFUL);
        HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Held, "store only, lists while off %u: a mode is not freed", Lists);
        CheckDesktop("settings that are only stored", 1);
        HOST_CHECK_MSG(SourceChanges[1] - Changes == (Lists ? 0 : 2) && !SourceOn[1], "store only, lists while off %u: the source was set %u times",
                       Lists, SourceChanges[1] - Changes);
        HOST_CHECK(ChangeSecond(CDS_NORESET, 1111) == DISP_CHANGE_BADMODE);
        Changes = SourceChanges[1];
        HOST_CHECK(ChangeSecond(0, 1360) == DISP_CHANGE_SUCCESSFUL);
        CheckDesktop("after the settings were stored", 3);
        HOST_CHECK_MSG(SourceOn[1] && SourceChanges[1] != Changes, "a change that applies leaves the source off");
        Changes = ListRefreshes[1];
        HOST_CHECK(ChangeSecond(CDS_NORESET, 1360) == DISP_CHANGE_SUCCESSFUL);
        HOST_CHECK_MSG(ListRefreshes[1] == Changes, "the modes of a display that is on are read again");
    }
    ListsWhileOff = FALSE;
}

NTSTATUS NTAPI EngpCaptureListedMode(PGRAPHICS_DEVICE pGraphicsDevice, ULONG iModeNum, BOOL bAllOrientations, DWORD dmOrientation, PDEVMODEW *ppdm)
{
    return iModeNum < pGraphicsDevice->cDevModes ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER_2;
}

/* A program that lists the modes of a display that is off gets the ones it has now, and one list from its start to its end */
static VOID TestListModes(VOID)
{
    const ULONG Count = ModeCounts[1];
    UNICODE_STRING Name;
    PDEVMODEW Mode;

    ListsWhileOff = TRUE;
    Start(2);
    SetLost(2);
    Lost[1] = FALSE;
    RtlInitUnicodeString(&Name, Devices[1].szWinDeviceName);
    ModeCounts[1] = 1;
    HOST_CHECK(UserEnumDisplaySettings(&Name, 0, &Mode, 0) == STATUS_SUCCESS);
    HOST_CHECK(UserEnumDisplaySettings(&Name, 1, &Mode, 0) == STATUS_INVALID_PARAMETER_2);
    ModeCounts[1] = 2;
    HOST_CHECK(UserEnumDisplaySettings(&Name, 1, &Mode, 0) == STATUS_INVALID_PARAMETER_2);
    HOST_CHECK(UserEnumDisplaySettings(&Name, 0, &Mode, 0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(UserEnumDisplaySettings(&Name, 1, &Mode, 0) == STATUS_SUCCESS, "the list from before is still used");
    ModeCounts[1] = Count;
    ListsWhileOff = FALSE;
}

int main(void)
{
    ULONG i, Change, First;

    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        AddMode(i, 1360, 765);
        AddMode(i, 1024, 765);
    }
    TestReturn("the second of two", 2, 2);
    TestReturn("the third of three", 3, 4);
    TestReturn("the second and the third", 3, 6);
    TestOtherMonitor();
    TestSavedMode(1360, 765, 32, 1360);
    TestSavedMode(1024, 765, 32, 1024);
    TestSavedMode(1920, 1080, 32, 1360);
    TestSavedMode(1360, 1080, 32, 1360);
    TestSavedMode(1360, 765, 16, 1360);
    TestSavedDuplicate();
    TestRememberedMode();
    TestSavedNoModes();
    TestOtherFrequency();
    TestFailedAttach();
    TestNoModes();
    TestOneOfTwoJoins();
    TestSourceAlreadyOn();
    TestAnnouncedSwitches(0);
    TestAnnouncedSwitches(1);
    TestRequested(FALSE);
    TestRequested(TRUE);
    for (Change = ApplyStored; Change < OtherChanges; Change++)
    {
        for (First = 0; First < 3; First++)
        {
            for (i = 0; i < 2; i++)
            {
                TestChangeMeanwhile(ChangeOnOtherThread, (OTHER_CHANGE)Change, First, i);
                TestChangeMeanwhile(ChangeOnSameThread, (OTHER_CHANGE)Change, First, i);
            }
        }
    }
    TestFailedJoinMeanwhile();
    TestTwoNewDisplays(TRUE);
    TestTwoNewDisplays(FALSE);
    TestTopology();
    for (ULONG Case = 0; Case < 8; Case++)
        TestStoredTopology(Case & 1, (Case & 2) != 0, (Case & 4) != 0);
    TestSuppliedConfig();
    TestOffDisplayFreed();
    TestDuplicateFreed();
    TestKeptOff();
    TestTrial();
    TestStoreOnly();
    TestListModes();
    ForgetLayouts();
    TestSharedPlace();
    TestSharedMainPlace(FALSE);
    TestSharedMainPlace(TRUE);
    TestDuplicateFollows();
    TestMainAwayFromOrigin();
    TestColorDepth();
    TestNothingMoved();
    for (i = 0; i < 4; i++)
        TestSeededPlace((i & 1) != 0, (i & 2) != 0);
    TestStoredPlaces();
    TestNoStoredSize();
    TestStartMode();
    TestStartModeAfterRejoin();
    return HOST_CHECK_DONE();
}
