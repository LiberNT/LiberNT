/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A desktop shown on some displays only moves when their monitors are unplugged, and returns with them
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ntifs.h>
#include "subsystems/win/win32k/user/ntuser/display.c"
#include <hostrt.h>

/* The last one is the disconnected display, which has no device */
#define DISPLAY_COUNT 5
#define DISCONNECTED 4
#define EngDeviceIoControl DriverIoControl
#define EngpIsDisplayAttached NeverAttached
#define EngpIsNewDisplay NeverNew
#define EngpIsKeptOffForSession KeptOff
#define EngpIsSavedOffDesktop NeverSavedOff
#define EngpFindGraphicsDevice FindDevice
#define EngpReleaseRemovedGraphicsDevices ReleaseNothing
#define UserGetInputDesktopWindow NoDesktopWindow
#define IntSetTimer NoTimer
#include "win32k_displays.h"
#undef EngDeviceIoControl
#undef EngpIsDisplayAttached
#undef EngpIsNewDisplay
#undef EngpIsKeptOffForSession
#undef EngpIsSavedOffDesktop
#undef EngpFindGraphicsDevice
#undef EngpReleaseRemovedGraphicsDevices
#undef UserGetInputDesktopWindow
#undef IntSetTimer
#include <pthread.h>

#define NOT_SAVED MAXULONG

static ULONG SavedAttach[DISPLAY_COUNT], KeyDevice, Moves, NextName;
/* How many displays the machine has */
static ULONG Present;
static BOOL FailMove, Gone[DISPLAY_COUNT];
/* The driver stored no size for this display */
static BOOL NoStoredSize[DISPLAY_COUNT];
static PDEVOBJ ParkedPdev;
static ULONG RegistryKey;
/* Where win32k saved each display */
static BOOL SavedPlace[DISPLAY_COUNT];
static DWORD SavedLeft[DISPLAY_COUNT], SavedTop[DISPLAY_COUNT];
/* The settings of this display cannot be opened for writing */
static ULONG LockedKey = DISPLAY_COUNT;

/* One window on each display */
static BOOL HasWindows;
static WND DesktopWindow, Windows[DISCONNECTED];
static HWND WindowHandles[DISCONNECTED + 1] = { (HWND)1, (HWND)2, (HWND)3, (HWND)4 };
static MONITOR WindowMonitor[DISCONNECTED];

ULONG gulRemoteSessionId = MAXULONG;
PPDEVOBJ gppdevDetached;
BOOLEAN gbConsoleSession = TRUE;

NTSTATUS NTAPI RegOpenKey(LPCWSTR Name, PHKEY Key)
{
    *Key = (HKEY)&RegistryKey;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RegQueryValue(HKEY Key, PCWSTR Name, ULONG Type, PVOID Data, PULONG Size)
{
    WCHAR DeviceKey[2] = L"0";
    ULONG i;

    for (i = 0; i < DISPLAY_COUNT && wcscmp(Name, Devices[i].szNtDeviceName) != 0; i++);
    if (i == DISPLAY_COUNT)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    DeviceKey[0] = (WCHAR)(L'0' + i);
    RtlCopyMemory(Data, DeviceKey, sizeof(DeviceKey));
    return STATUS_SUCCESS;
}

/* A saved display has its first mode in the registry */
BOOL NTAPI RegReadDWORD(HKEY Key, PCWSTR Name, PDWORD Value)
{
    if (SavedAttach[KeyDevice] == NOT_SAVED)
        return FALSE;
    if (wcscmp(Name, L"DefaultSettings.XResolution") == 0)
        *Value = NoStoredSize[KeyDevice] ? 0 : 1360;
    else if (wcscmp(Name, L"DefaultSettings.YResolution") == 0)
        *Value = NoStoredSize[KeyDevice] ? 0 : 765;
    else if (SavedPlace[KeyDevice] && wcscmp(Name, L"Attach.RelativeX") == 0)
        *Value = SavedLeft[KeyDevice];
    else if (SavedPlace[KeyDevice] && wcscmp(Name, L"Attach.RelativeY") == 0)
        *Value = SavedTop[KeyDevice];
    else
        return FALSE;
    return TRUE;
}

VOID NTAPI RegWriteDWORD(HKEY Key, PCWSTR Name, DWORD Value)
{
    if (wcscmp(Name, L"Attach.ToDesktop") == 0)
        SavedAttach[KeyDevice] = Value;
    else if (wcscmp(Name, L"DefaultSettings.XResolution") == 0 && Value != 0)
        NoStoredSize[KeyDevice] = FALSE;
    else if (wcscmp(Name, L"Attach.RelativeX") == 0)
    {
        SavedPlace[KeyDevice] = TRUE;
        SavedLeft[KeyDevice] = Value;
    }
    else if (wcscmp(Name, L"Attach.RelativeY") == 0)
        SavedTop[KeyDevice] = Value;
}

NTSTATUS NTAPI ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    KeyDevice = Attributes->ObjectName->Buffer[0] - L'0';
    HOST_CHECK(KeyDevice < DISPLAY_COUNT);
    if (KeyDevice == LockedKey)
        return STATUS_ACCESS_DENIED;
    *Key = &RegistryKey;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Key) { return STATUS_SUCCESS; }

PGRAPHICS_DEVICE NTAPI EngpFindGraphicsDevice(PUNICODE_STRING Name, ULONG Index)
{
    ULONG i;

    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        if (Gone[i] || (i >= Present && i != DISCONNECTED) || (Name != NULL && wcscmp(Devices[i].szWinDeviceName, Name->Buffer) != 0))
            continue;
        if (Name != NULL || Index-- == 0)
            return &Devices[i];
    }
    return NULL;
}

/* These follow device.c */
BOOL EngpIsNewDisplay(PGRAPHICS_DEVICE pGraphicsDevice)
{
    ULONG Index = IndexOfDevice(pGraphicsDevice);

    return Index != DISCONNECTED && SavedAttach[Index] == NOT_SAVED && !Lost[Index] &&
           (!NoMonitorAnswer[Index] || pGraphicsDevice->dwMonCnt != 0) && !(pGraphicsDevice->StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE);
}

BOOL EngpIsDisplayAttached(PGRAPHICS_DEVICE pGraphicsDevice)
{
    ULONG Index = IndexOfDevice(pGraphicsDevice);

    if (pGraphicsDevice->StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE)
        return TRUE;
    if (Index == DISCONNECTED)
        return FALSE;
    if (SavedAttach[Index] != NOT_SAVED)
        return EngpSavedDisplayJoinsDesktop(SavedAttach[Index], Lost[Index]);
    return EngpIsNewDisplay(pGraphicsDevice);
}

BOOL EngpIsKeptOffForSession(PGRAPHICS_DEVICE pGraphicsDevice)
{
    if (!EngpSessionDetachHolds(pGraphicsDevice->bLeftThisSession, Lost[IndexOfDevice(pGraphicsDevice)]))
        pGraphicsDevice->bLeftThisSession = FALSE;
    return pGraphicsDevice->bLeftThisSession;
}

BOOL EngpIsSavedOffDesktop(PGRAPHICS_DEVICE pGraphicsDevice) { return SavedAttach[IndexOfDevice(pGraphicsDevice)] == 0; }

DWORD APIENTRY EngDeviceIoControl(HANDLE Device, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize, LPDWORD Returned)
{
    BOOL WasOn;
    DWORD Error;

    *Returned = 0;
    if (Device == NULL)
        return ERROR_INVALID_HANDLE;
    if (Code == IOCTL_VIDEO_QUERY_CURRENT_MODE && DesktopDisplay(IndexOfDevice(Device)) != NULL)
    {
        DriverModes[IndexOfDevice(Device)].VisScreenWidth = DesktopDisplay(IndexOfDevice(Device))->pdmwDev->dmPelsWidth;
        DriverModes[IndexOfDevice(Device)].VisScreenHeight = DesktopDisplay(IndexOfDevice(Device))->pdmwDev->dmPelsHeight;
    }
    WasOn = SourceOn[IndexOfDevice(Device)];
    Error = DriverIoControl(Device, Code, In, InSize, Out, OutSize, Returned);
    if (WasOn != SourceOn[IndexOfDevice(Device)])
    {
        InterlockedExchange(&((PGRAPHICS_DEVICE)Device)->lMonitorEvent, 1);
        UserQueueDisplayConfigurationUpdate();
    }
    return Error;
}

BOOLEAN EngpIsDisconnectedGraphicsDevice(PGRAPHICS_DEVICE pGraphicsDevice) { return pGraphicsDevice->DeviceObject == NULL; }

PGRAPHICS_DEVICE NTAPI EngpGetDisconnectedGraphicsDevice(VOID)
{
    Gone[DISCONNECTED] = FALSE;
    SourceOn[DISCONNECTED] = TRUE;
    return &Devices[DISCONNECTED];
}

VOID NTAPI EngpReleaseDisconnectedGraphicsDevice(VOID)
{
    if (DesktopDisplay(DISCONNECTED) != NULL)
        return;
    Gone[DISCONNECTED] = TRUE;
    ForgetPrimary(DISCONNECTED);
}

VOID NTAPI EngpReleaseRemovedGraphicsDevices(VOID)
{
    ULONG i;

    for (i = 0; i < DISCONNECTED; i++)
    {
        if (Removed[i] && DesktopDisplay(i) == NULL && (gppdevDetached == NULL || gppdevDetached->pGraphicsDevice != &Devices[i]))
        {
            Gone[i] = TRUE;
            ForgetPrimary(i);
        }
    }
}

BOOL LDEVOBJ_bCaptureScaledMode(PGRAPHICS_DEVICE pGraphicsDevice, const DEVMODEW *Requested, PDEVMODEW *Selected)
{
    *Selected = CopyMode(Requested);
    return TRUE;
}

PWND FASTCALL UserGetInputDesktopWindow(VOID) { return HasWindows ? &DesktopWindow : NULL; }

HWND *FASTCALL IntWinListChildren(PWND Window)
{
    HWND *List = ExAllocatePoolWithTag(PagedPool, sizeof(WindowHandles), USERTAG_WINDOWLIST);

    RtlCopyMemory(List, WindowHandles, sizeof(WindowHandles));
    return List;
}

PWND FASTCALL UserGetWindowObject(HWND hwnd)
{
    PWND Window = &Windows[(ULONG_PTR)hwnd - 1];

    Window->head.h = hwnd;
    Window->style = WS_VISIBLE;
    Window->rcWindow.left = (LONG)(ULONG_PTR)hwnd - 1;
    return Window;
}

PMONITOR NTAPI UserMonitorFromRect(PRECTL Rect, DWORD Flags)
{
    return Rect->left < DISCONNECTED && WindowMonitor[Rect->left].hDev != NULL ? &WindowMonitor[Rect->left] : NULL;
}

BOOL FASTCALL IntIsJobUiLimited(ULONG Limit) { return FALSE; }
ULONG NTAPI PsGetCurrentProcessSessionId(VOID) { return 0; }
VOID NTAPI RtlSetActiveConsoleId(ULONG SessionId) { }
ULONG NTAPI RtlGetActiveConsoleId(VOID) { return 0; }
BOOLEAN NTAPI UserChangeConsoleInput(VOID) { return TRUE; }
VOID FASTCALL UserEnterExclusive(VOID) { }
BOOL FASTCALL UserIsEntered(VOID) { return TRUE; }
HWND FASTCALL UserGetShellWindow(VOID) { return NULL; }
LRESULT FASTCALL co_IntSendMessageNoWait(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam) { return 0; }
VOID FASTCALL UserLeave(VOID) { }

struct _THREADINFO *GetW32ThreadInfo(VOID)
{
    static THREADINFO Thread;

    Thread.rpdesk = &InputDesktop;
    return &Thread;
}

BOOL NTAPI PDEVOBJ_bMoveToDisplay(PPDEVOBJ ppdev, PGRAPHICS_DEVICE pGraphicsDevice, PDEVMODEW pdm)
{
    ULONG Index = IndexOfDevice(pGraphicsDevice);

    HOST_CHECK(ppdev == &GlobalPdev && gpmdev->cDev == 1 && gppdevDetached == NULL);
    HOST_CHECK(pGraphicsDevice != ppdev->pGraphicsDevice && SourceOn[Index]);
    HOST_CHECK(!Gone[Index] && !Removed[Index]);
    HOST_CHECK_MSG(!Lost[Index], "the desktop moves to display %u, which has no monitor", Index);
    if (FailMove)
        return FALSE;
    Moves++;
    ParkedPdev.pGraphicsDevice = ppdev->pGraphicsDevice;
    ParkedPdev.pGraphicsDevice->StateFlags &= ~(DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE);
    pGraphicsDevice->StateFlags |= DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE;
    ppdev->pGraphicsDevice = pGraphicsDevice;
    SetMode(ppdev, pdm);
    gppdevDetached = &ParkedPdev;
    return TRUE;
}

BOOL NTAPI PDEVOBJ_bReturnToDetachedDisplay(PPDEVOBJ ppdev) { return FALSE; }
VOID NTAPI PDEVOBJ_vReleaseDetachedDisplay(VOID) { gppdevDetached = NULL; }

BOOL NTAPI MDEVOBJ_bNewDisplayMode(PMDEVOBJ pmdev, PGRAPHICS_DEVICE pGraphicsDevice, PDEVMODEW pdm)
{
    ULONG i;

    pdm->dmPosition.x = pdm->dmPosition.y = 0;
    for (i = 0; i < pmdev->cDev; i++)
        pdm->dmPosition.x += (LONG)pmdev->dev[i].ppdev->pdmwDev->dmPelsWidth;
    pdm->dmFields |= DM_POSITION;
    return TRUE;
}

PPDEVOBJ NTAPI EngpGetDetachedPDEV(VOID)
{
    if (gppdevDetached != NULL)
        PDEVOBJ_vReference(gppdevDetached);
    return gppdevDetached;
}

VOID NTAPI EngpReleaseUnusedGraphicsDevices(VOID) { }

NTSTATUS NTAPI D3dkmtQueryDisplayDeviceSource(PCWSTR DeviceName, LUID *AdapterLuid, ULONG *VidPnSourceId)
{
    ULONG i;

    RtlZeroMemory(AdapterLuid, sizeof(*AdapterLuid));
    for (i = 0; i < Present; i++)
    {
        if (Devices[i].szNtDeviceName == DeviceName)
        {
            *VidPnSourceId = i;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_NOT_FOUND;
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

static TIMERPROC Timer;
static BOOL HoldTimer;

UINT_PTR FASTCALL IntSetTimer(PWND Window, UINT_PTR Id, UINT Elapse, TIMERPROC Procedure, INT Type)
{
    HOST_CHECK(Window == NULL && Elapse != 0 && Elapse <= 700 && Type == (TMRF_RIT | TMRF_ONESHOT));
    Timer = Procedure;
    return 1;
}

static VOID FireTimer(VOID)
{
    TIMERPROC Procedure = Timer;

    Timer = NULL;
    Procedure(NULL, WM_SYSTIMER, 1, 0);
}

static BOOL UpdatePending(VOID)
{
    if (gUserDisplayDetachPending == 0 && gUserDisplayConfigurationPending == 0 && Timer != NULL && !HoldTimer)
        FireTimer();
    return gUserDisplayDetachPending != 0 || gUserDisplayConfigurationPending != 0;
}

static ULONG RunPasses(VOID)
{
    ULONG Passes;

    for (Passes = 0; UpdatePending() && Passes < 20; Passes++)
        co_UserProcessDisplayConfigurationUpdate();
    return Passes;
}

/* The card of a display goes, or comes back as a new device with another name and the saved settings it had */
static VOID ToggleDevice(ULONG i)
{
    if (Removed[i])
    {
        HOST_CHECK(Gone[i]);
        Removed[i] = Gone[i] = FALSE;
        SourceOn[i] = TRUE;
        _swprintf(Devices[i].szWinDeviceName, L"\\\\.\\DISPLAY%u", ++NextName);
        Devices[i].StateFlags = 0;
        Devices[i].bSourceOff = Devices[i].bSourceOnToJoin = Devices[i].bLeftThisSession = FALSE;
    }
    else
    {
        Removed[i] = TRUE;
        if (gpmdev->cDev == 1 && DesktopDisplay(i) != NULL)
            UserQueueDisplayDetach();
    }
    InterlockedExchange(&Devices[i].lMonitorEvent, 1);
    UserQueueDisplayConfigurationUpdate();
    HOST_CHECK_MSG(RunPasses() <= 6, "updates go on without end");
}

/* The monitors that are not in the mask are unplugged, all in one update */
static VOID Plug(ULONG Connected)
{
    ULONG i;

    for (i = 0; i < Present; i++)
    {
        if (Lost[i] == !((Connected >> i) & 1))
            continue;
        Lost[i] = !Lost[i];
        InterlockedExchange(&Devices[i].lMonitorEvent, 1);
        UserQueueDisplayConfigurationUpdate();
    }
    HOST_CHECK_MSG(RunPasses() <= 6, "updates go on without end");
}

static VOID Check(const char *Case, ULONG Mask)
{
    ULONG i;
    BOOL Origin = FALSE;

    if (Mask == 1 << DISCONNECTED)
    {
        HOST_CHECK_MSG(gpmdev->cDev == 1 && DesktopDisplay(DISCONNECTED) != NULL, "%s: not on the disconnected display", Case);
        CheckNothingHeld();
        return;
    }
    HOST_CHECK_MSG(DesktopDisplay(DISCONNECTED) == NULL, "%s: on the disconnected display", Case);

    HOST_CHECK_MSG(gUserDisplayConfigurationPending == 0, "%s: an update is still pending", Case);
    HOST_CHECK(gppdevDetached == NULL && gpDisplayJoinThread == NULL);
    for (i = 0; i < Present; i++)
    {
        PPDEVOBJ ppdev = DesktopDisplay(i);

        if (Gone[i])
            continue;
        HOST_CHECK_MSG((ppdev != NULL) == ((Mask >> i) & 1), "%s: display %u is %s the desktop", Case, i, ppdev ? "on" : "off");
        HOST_CHECK_MSG(!!(Devices[i].StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) == ((Mask >> i) & 1), "%s: flags of display %u", Case, i);
        HOST_CHECK_MSG(SourceOn[i] == ((Mask >> i) & 1), "%s: source %u is %s", Case, i, SourceOn[i] ? "on" : "off");
        HOST_CHECK_MSG(ppdev != NULL || !(Devices[i].StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE), "%s: main display %u is off", Case, i);
        HOST_CHECK(!Devices[i].bSourceOnToJoin);
        Origin |= ppdev != NULL && ppdev->pdmwDev->dmPosition.x == 0 && ppdev->pdmwDev->dmPosition.y == 0;
    }
    HOST_CHECK_MSG(Origin || gpmdev->cDev == 1, "%s: no display is at the origin", Case);
    CheckNothingHeld();
}

static VOID CheckWidth(const char *Case, ULONG Index, ULONG Width)
{
    PPDEVOBJ ppdev = DesktopDisplay(Index);

    HOST_CHECK_MSG(ppdev != NULL && ppdev->pdmwDev->dmPelsWidth == Width, "%s: display %u is %u wide, not %u", Case, Index,
                   ppdev ? ppdev->pdmwDev->dmPelsWidth : 0, Width);
}

/* The user's calls, which apply for good or until the next start */
static VOID Choose(UINT32 Topology)
{
    HOST_CHECK(NtUserSetDisplayConfig(0, NULL, 0, NULL, Topology | SDC_APPLY) == ERROR_SUCCESS);
    HOST_CHECK(RunPasses() <= 6);
}

static LONG Change(ULONG Index, ULONG Width, LONG x, DWORD Flags)
{
    UNICODE_STRING Name;
    DEVMODEW Mode;
    LONG Result;

    RtlZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_POSITION;
    Mode.dmPelsWidth = Width;
    Mode.dmPelsHeight = Width != 0 ? 765 : 0;
    Mode.dmPosition.x = x;
    RtlInitUnicodeString(&Name, Devices[Index].szWinDeviceName);
    Result = NtUserChangeDisplaySettings(&Name, &Mode, Flags, NULL);
    HOST_CHECK(RunPasses() <= 6);
    return Result;
}

static VOID StartDevices(ULONG Displays, ULONG OnDesktop)
{
    ULONG i;

    ForgetLayouts();
    Present = Displays;
    StartDesktop(OnDesktop);
    GlobalPdev.gdiinfo.cPlanes = 1;
    GlobalPdev.gdiinfo.cBitsPixel = 32;
    Devices[DISCONNECTED].DeviceObject = NULL;
    Devices[DISCONNECTED].StateFlags = 0;
    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        Gone[i] = i == DISCONNECTED;
        Unarranged[i] = TRUE;
    }
    Moves = 0;
    NextName = DISPLAY_COUNT;
    gbDisplaysChosen = FALSE;
    FailMove = HoldTimer = FALSE;
    Timer = NULL;
    Unlocked = NULL;
    gUserDisplayDetachPending = gUserDisplayConfigurationPending = 0;
}

/* An extended desktop of which only the displays in the mask stay on */
static VOID StartOn(ULONG Displays, ULONG Mask, BOOL Save)
{
    ULONG i;

    StartDevices(Displays, Displays);
    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        SavedAttach[i] = Save ? 1 : NOT_SAVED;
        SavedPlace[i] = FALSE;
    }
    for (i = Displays; i-- > 0;)
    {
        if (!((Mask >> i) & 1))
            HOST_CHECK(Change(i, 0, 0, Save ? CDS_UPDATEREGISTRY : 0) == DISP_CHANGE_SUCCESSFUL);
    }
    Check("start", Mask);
}

/* Whichever display is in use alone, the desktop leaves it with its monitor and is back with it, again and again */
static VOID TestUnplugOnly(ULONG Displays, ULONG Only, BOOL Save)
{
    const ULONG All = (1 << Displays) - 1, Other = Only == 0 ? 1 : 0;
    ULONG Saved[DISPLAY_COUNT], Round;
    char Case[80];

    snprintf(Case, sizeof(Case), "display %u of %u alone, %s", Only, Displays, Save ? "saved" : "not saved");
    StartOn(Displays, 1 << Only, Save);
    HOST_CHECK(Change(Only, 1024, 0, 0) == DISP_CHANGE_SUCCESSFUL);
    RtlCopyMemory(Saved, SavedAttach, sizeof(Saved));
    for (Round = 0; Round < 3; Round++)
    {
        Plug(All & ~(1 << Only));
        Check(Case, 1 << Other);
        HOST_CHECK_MSG(Moves == Round + 1, "%s: %u moves in round %u", Case, Moves, Round);
        Plug(All);
        Check(Case, 1 << Only);
        CheckWidth(Case, Only, 1024);
        HOST_CHECK(Devices[Only].StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE);
        HOST_CHECK_MSG(RtlEqualMemory(Saved, SavedAttach, sizeof(Saved)), "%s: the saved choice was overwritten", Case);
        UserQueueDisplayConfigurationUpdate();
        RunPasses();
        Check(Case, 1 << Only);
    }
}

/* Back before the desktop thread looked: nothing happens */
static VOID TestQuickReplug(BOOL Save)
{
    StartOn(2, 2, Save);
    InterlockedExchange(&Devices[1].lMonitorEvent, 1);
    UserQueueDisplayConfigurationUpdate();
    HOST_CHECK(RunPasses() <= 6);
    Check("a quick replug", 2);
    HOST_CHECK(Moves == 0);
}

/* A monitor that is back before the wait is over, as with a change of its mode, keeps the desktop */
static VOID TestShortLoss(BOOL Save)
{
    ULONG Switches, Changes;

    StartOn(2, 2, Save);
    Switches = SourceSwitches[0];
    HoldTimer = TRUE;
    Plug(1);
    Check("the monitor went a moment ago", 2);
    HOST_CHECK(Timer != NULL);
    UserQueueDisplayConfigurationUpdate();
    RunPasses();
    Check("another event during the wait", 2);
    Changes = Broadcasts;
    Plug(3);
    Check("the monitor is back during the wait", 2);
    HOST_CHECK_MSG(Broadcasts <= Changes + 1, "%u changes are announced", Broadcasts - Changes);
    HoldTimer = FALSE;
    HOST_CHECK(RunPasses() <= 6);
    Check("the wait is over", 2);
    HOST_CHECK(Moves == 0 && SourceSwitches[0] == Switches && Timer == NULL);
    Plug(1);
    Check("the monitor stays away", 1);
    Plug(3);
    Check("the monitor is back", 2);
}

static VOID PlugSecond(VOID)
{
    Unlocked = NULL;
    Lost[1] = FALSE;
    InterlockedExchange(&Devices[1].lMonitorEvent, 1);
    UserQueueDisplayConfigurationUpdate();
}

/* Back while the applications hear about the move */
static VOID TestReplugMeanwhile(BOOL Save)
{
    StartOn(2, 2, Save);
    HoldTimer = TRUE;
    Plug(1);
    HoldTimer = FALSE;
    Unlocked = PlugSecond;
    HOST_CHECK(RunPasses() <= 6);
    HOST_CHECK(Unlocked == NULL && Moves == 1);
    Check("a replug during the move", 2);
}

static VOID TestNoOther(BOOL Save)
{
    ULONG Changes;

    StartOn(2, 2, Save);
    Plug(3 & ~1);
    Check("the monitor that is not in use goes", 2);
    Changes = SourceChanges[0] + SourceChanges[1];
    Plug(0);
    Check("no monitor is left", 2);
    HOST_CHECK(Moves == 0 && SourceChanges[0] + SourceChanges[1] == Changes);
    Plug(2);
    Check("the monitor in use is back", 2);
}

/* All monitors go in sleep and come back one after the other */
static VOID TestSleep(ULONG Displays, ULONG Only, ULONG First)
{
    const ULONG All = (1 << Displays) - 1;
    ULONG Mask = 1 << First, i;
    char Case[80];

    snprintf(Case, sizeof(Case), "sleep, display %u of %u alone, %u back first", Only, Displays, First);
    StartOn(Displays, 1 << Only, TRUE);
    Plug(0);
    Check(Case, 1 << Only);
    Plug(Mask);
    Check(Case, Mask);
    for (i = 0; i < Displays; i++)
    {
        if (i != First && i != Only)
            Plug(Mask |= 1 << i);
    }
    Plug(All);
    Check(Case, 1 << Only);
    HOST_CHECK(SavedAttach[Only] == 1 && SavedAttach[Only == 0 ? 1 : 0] == 0);
}

/* The display saved as the only one has no monitor yet when the desktop starts, so another one holds it */
static VOID TestBoot(ULONG Displays, ULONG Only)
{
    const ULONG All = (1 << Displays) - 1, Holder = Only == 0 ? 1 : 0;
    ULONG i;

    StartDevices(Displays, 1);
    for (i = 0; i < Displays; i++)
    {
        SavedAttach[i] = i == Only;
        Lost[i] = i == Only;
        SourceOn[i] = TRUE;
        Devices[i].StateFlags = i == Holder ? DISPLAY_DEVICE_ATTACHED_TO_DESKTOP : 0;
        Devices[i].cDevModes = i == Holder ? ModeCounts[i] : 0;
    }
    PrimaryDevice = NULL;
    EngpSetPrimaryGraphicsDevice(&Devices[Holder]);
    GlobalPdev.pGraphicsDevice = &Devices[Holder];
    UserFirstDesktopShown();
    UserQueueDisplayConfigurationUpdate();
    RunPasses();
    HOST_CHECK(gpmdev->cDev == 1 && DesktopDisplay(Holder) != NULL);
    FailAttach = TRUE;
    Plug(All);
    HOST_CHECK(gpmdev->cDev == 1 && DesktopDisplay(Holder) != NULL);
    FailAttach = FALSE;
    UserQueueDisplayConfigurationUpdate();
    RunPasses();
    Check("the saved display is there", 1 << Only);
    HOST_CHECK(SavedAttach[Only] == 1 && SavedAttach[Holder] == 0);
}

/* A start leaves the outputs of all displays on. The desktop is on the displays that are saved on and have a monitor, or on the first one. */
static ULONG StartSession(ULONG Displays, ULONG Saved, ULONG Connected)
{
    ULONG i, Mask = Saved & Connected, First = 0;
    PPDEVOBJ Remaining;
    LONG x = 0;

    StartDevices(Displays, Displays);
    for (i = 0; i < Displays; i++)
    {
        SavedAttach[i] = (Saved >> i) & 1;
        Lost[i] = !((Connected >> i) & 1);
    }
    if (Mask == 0)
        Mask = 1;
    for (i = 0; i < Displays; i++)
    {
        if (!((Mask >> i) & 1))
            HOST_CHECK(PDEVOBJ_bDetachDisplay(&gpmdev, DesktopDisplay(i), &Remaining));
    }
    for (i = 0; i < gpmdev->cDev; i++)
    {
        gpmdev->dev[i].ppdev->pdmwDev->dmPosition.x = x;
        x += (LONG)gpmdev->dev[i].ppdev->pdmwDev->dmPelsWidth;
    }
    while (!((Mask >> First) & 1))
        First++;
    EngpSetPrimaryGraphicsDevice(&Devices[First]);
    for (i = 0; i < Displays; i++)
        HOST_CHECK(SourceOn[i] && !Devices[i].bSourceOff);
    return Mask;
}

/* The monitors that are kept off get no signal, from the start or from when they are connected, and the others do not flicker */
static VOID TestStart(ULONG Displays, ULONG Saved, ULONG Connected)
{
    const ULONG All = (1 << Displays) - 1;
    ULONG i, Mask = StartSession(Displays, Saved, Connected);
    char Case[80];

    snprintf(Case, sizeof(Case), "start of %u displays, 0x%x on, 0x%x connected", Displays, Saved, Connected);
    UserFirstDesktopShown();
    RunPasses();
    if ((Mask & Connected) == 0 && Connected != 0)
        Mask = Connected & (0 - Connected);
    for (i = 0; i < Displays; i++)
    {
        HOST_CHECK_MSG((DesktopDisplay(i) != NULL) == ((Mask >> i) & 1), "%s: display %u is %s the desktop", Case, i, DesktopDisplay(i) ? "on" : "off");
        if (((Connected | Mask) >> i) & 1)
            HOST_CHECK_MSG(SourceOn[i] == ((Mask >> i) & 1), "%s: source %u is %s", Case, i, SourceOn[i] ? "on" : "off");
        if ((Mask >> i) & 1)
            HOST_CHECK_MSG(SourceSwitches[i] == 0 || Moves != 0, "%s: source %u was switched", Case, i);
    }
    if (Connected == All && Saved == All)
        HOST_CHECK_MSG(Broadcasts == 0 && ModeSets == 0 && Moves == 0, "%s: the desktop changed", Case);
    if (Saved == 0)
        return;
    Plug(All);
    Check(Case, Saved);
}

/* A session that gets the console back finds the outputs of all displays on, and its desktop goes to those that are saved on */
static VOID TestConsoleReturns(ULONG Displays, ULONG Saved)
{
    ULONG i;
    char Case[80];

    snprintf(Case, sizeof(Case), "the console returns with %u displays, 0x%x on", Displays, Saved);
    StartDevices(Displays, 1);
    for (i = 0; i < Displays; i++)
    {
        SavedAttach[i] = (Saved >> i) & 1;
        SourceOn[i] = TRUE;
        Devices[i].StateFlags = 0;
    }
    GlobalPdev.pGraphicsDevice = EngpGetDisconnectedGraphicsDevice();
    Devices[DISCONNECTED].StateFlags = DISPLAY_DEVICE_ATTACHED_TO_DESKTOP;
    PrimaryDevice = NULL;
    gbConsoleSession = FALSE;
    UserFirstDesktopShown();
    HOST_CHECK_MSG(SourceSwitches[0] + SourceSwitches[1] + SourceSwitches[2] == 0, "a session without the console switches outputs");
    HOST_CHECK(UserAttachConsole() == ERROR_SUCCESS && gbConsoleSession);
    for (i = 0; i < DISPLAY_COUNT; i++)
        HOST_CHECK_MSG(!(Devices[i].StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) || DesktopDisplay(i) != NULL, "%s: main display %u is off", Case, i);
    HOST_CHECK(RunPasses() <= 6);
    Check(Case, Saved);
}

/* The displays that were chosen before the console went to another session are saved, so the desktop goes to them again */
static VOID TestConsoleReturnsAfterChoice(ULONG Only)
{
    ULONG i;

    StartOn(2, 3, TRUE);
    HOST_CHECK(Change(Only ^ 1, 0, 0, CDS_UPDATEREGISTRY) == DISP_CHANGE_SUCCESSFUL);
    Check("the choice", 1 << Only);
    HOST_CHECK(UserDetachConsole() == ERROR_SUCCESS && !gbConsoleSession);
    HOST_CHECK(RunPasses() <= 6);
    for (i = 0; i < 2; i++)
    {
        SourceOn[i] = TRUE;
        Devices[i].bSourceOff = FALSE;
    }
    HOST_CHECK(UserAttachConsole() == ERROR_SUCCESS && gbConsoleSession);
    HOST_CHECK(RunPasses() <= 6);
    Check("the console is back after a choice", 1 << Only);
}

/* The saved display is away and two others hold the desktop in turn. The one that came back from the memory still only stands in. */
static VOID TestStandInReturns(ULONG Saved, ULONG Holder)
{
    const ULONG Other = 3 - Saved - Holder;

    StartSession(3, 1 << Saved, 1 << Holder);
    UserFirstDesktopShown();
    HOST_CHECK(RunPasses() <= 6);
    Plug(7 & ~(1 << Saved));
    HOST_CHECK_MSG(gpmdev->cDev == 1 && DesktopDisplay(Holder) != NULL, "display %u does not stand in for %u", Holder, Saved);
    Plug(1 << Other);
    Check("the second one that stands in", 1 << Other);
    Plug((1 << Other) | (1 << Holder));
    Check("the first one is back", 1 << Holder);
    Plug(7);
    Check("the saved one is back", 1 << Saved);
}

/* Only this display, as a program asks for it that gives the paths itself */
static VOID ChoosePath(ULONG Index)
{
    DISPLAYCONFIG_PATH_INFO Path;

    RtlZeroMemory(&Path, sizeof(Path));
    Path.flags = DISPLAYCONFIG_PATH_ACTIVE;
    Path.sourceInfo.id = Index;
    Path.sourceInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
    HOST_CHECK(UserSetSuppliedDisplayConfig(1, &Path, 0, NULL, SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_APPLY | SDC_SAVE_TO_DATABASE) == ERROR_SUCCESS);
    HOST_CHECK(RunPasses() <= 6);
}

/* A choice for the session is saved when the user picks it for good, also when that changes nothing on the desktop */
static VOID TestChoiceSavedLater(ULONG Only, BOOL Paths)
{
    StartOn(2, 1 << (Only ^ 1), TRUE);
    HOST_CHECK(Change(Only, 1360, 1360, 0) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(Change(Only ^ 1, 0, 0, 0) == DISP_CHANGE_SUCCESSFUL);
    Check("the choice for the session", 1 << Only);
    HOST_CHECK(SavedAttach[Only] == 0 && SavedAttach[Only ^ 1] == 1);
    if (Paths)
        ChoosePath(Only);
    else
        Choose(Only == 0 ? SDC_TOPOLOGY_INTERNAL : SDC_TOPOLOGY_EXTERNAL);
    Check("the same choice for good", 1 << Only);
    HOST_CHECK_MSG(SavedAttach[Only] == 1 && SavedAttach[Only ^ 1] == 0, "display %u only: saved %u and %u", Only, SavedAttach[0], SavedAttach[1]);
}

/* A display that nobody arranged is chosen while it is the only one. Its saved settings are those it has, not no size */
static VOID TestChoiceWithoutSize(BOOL Paths)
{
    UNICODE_STRING Name;

    StartOn(2, 3, FALSE);
    NoStoredSize[1] = TRUE;
    Plug(2);
    Check("the monitor that is left", 2);
    if (Paths)
        ChoosePath(1);
    else
        Choose(SDC_TOPOLOGY_INTERNAL);
    HOST_CHECK_MSG(SavedAttach[1] == 1 && !NoStoredSize[1], "saved as %u without a size", SavedAttach[1]);
    RtlInitUnicodeString(&Name, Devices[1].szWinDeviceName);
    HOST_CHECK(NtUserChangeDisplaySettings(&Name, NULL, 0, NULL) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(RunPasses() <= 6);
    Check("the saved settings of the only display", 2);
    NoStoredSize[1] = FALSE;
}

/* One of three monitors drops out during the start and is back a moment later */
static VOID TestBootDrop(ULONG Dropped, BOOL Save)
{
    StartOn(3, 7, Save);
    Plug(7 & ~(1 << Dropped));
    Check("a monitor drops out during the start", 7 & ~(1 << Dropped));
    Plug(7);
    Check("it is back during the start", 7);
}

/* A new display beside one that is saved off, while the saved one is away: the desktop is not taken from the holder */
static VOID TestNewBesideHolder(VOID)
{
    StartOn(3, 2, TRUE);
    SavedAttach[2] = NOT_SAVED;
    Lost[2] = TRUE;
    Plug(1);
    Check("the holder", 1);
    Plug(5);
    Check("a new display joins the holder", 5);
}

/* A display kept off for the session does not lose that when its saved settings say otherwise */
static VOID TestSessionChoice(VOID)
{
    StartOn(2, 1, FALSE);
    SavedAttach[0] = 0;
    SavedAttach[1] = 1;
    UserQueueDisplayConfigurationUpdate();
    RunPasses();
    Check("a choice for the session", 1);
}

/* The saved choice is the second display, and the user takes the first one for the session. The second monitor goes and is back:
 * the first one was chosen, so the desktop does not leave it. */
static VOID TestSessionChoiceStays(VOID)
{
    StartOn(2, 2, TRUE);
    HOST_CHECK(Change(0, 1360, 1360, 0) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(Change(1, 0, 0, 0) == DISP_CHANGE_SUCCESSFUL);
    Check("the first display for the session", 1);
    Plug(1);
    Check("the other monitor goes", 1);
    Plug(3);
    HOST_CHECK_MSG(DesktopDisplay(0) != NULL, "the desktop left the display that was chosen for the session");
}

/* The same choice comes back from the memory, and is still the user's */
static VOID TestSessionChoiceReturns(VOID)
{
    StartOn(2, 2, TRUE);
    HOST_CHECK(Change(0, 1360, 1360, 0) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(Change(1, 0, 0, 0) == DISP_CHANGE_SUCCESSFUL);
    Plug(2);
    Check("the chosen display goes", 2);
    Plug(3);
    Check("the chosen display is back", 1);
    Plug(1);
    Plug(3);
    HOST_CHECK_MSG(DesktopDisplay(0) != NULL, "the desktop left the display that was chosen and had returned");
}

/* A layout of the displays that are left does not come back while the desktop waits for its monitor */
static VOID TestLayoutDuringWait(BOOL Save)
{
    StartOn(3, 1, Save);
    Plug(6);
    Check("the first goes", 2);
    Plug(4);
    Check("the second goes", 4);
    Plug(5);
    Plug(7);
    Check("all are back", 1);
    HoldTimer = TRUE;
    Plug(6);
    Check("the first went a moment ago", 1);
    HoldTimer = FALSE;
    HOST_CHECK(RunPasses() <= 6);
    Check("the first stays away", 2);
    Plug(7);
    Check("the first is back again", 1);
}

/* Both displays in use lose their card in one update and get it back, and the third one held the desktop meanwhile */
static VOID TestBothCards(VOID)
{
    ULONG i;

    StartOn(3, 6, TRUE);
    for (i = 1; i < 3; i++)
    {
        Removed[i] = TRUE;
        InterlockedExchange(&Devices[i].lMonitorEvent, 1);
    }
    UserQueueDisplayConfigurationUpdate();
    HOST_CHECK(RunPasses() <= 6);
    Check("both cards are gone", 1);
    ToggleDevice(1);
    ToggleDevice(2);
    Check("both cards are back", 6);
}

/* "Second screen only" of three displays is saved, and comes back whichever monitor or card goes meanwhile */
static VOID TestExternalDisplays(ULONG On, BOOL Card)
{
    ULONG First, Second, Back;

    StartOn(3, On, TRUE);
    Choose(SDC_TOPOLOGY_EXTERNAL);
    Check("the external displays", 6);
    HOST_CHECK_MSG(SavedAttach[0] == 0 && SavedAttach[1] == 1 && SavedAttach[2] == 1, "saved %u, %u and %u", SavedAttach[0], SavedAttach[1], SavedAttach[2]);
    for (First = 0; First < 3; First++)
    {
        for (Second = 0; Second < 3; Second++)
        {
            for (Back = 0; Back < 2; Back++)
            {
                if (Card)
                    ToggleDevice(First);
                else
                    Plug(7 & ~(1 << First));
                if (Second != First)
                {
                    if (Card)
                        ToggleDevice(Second);
                    else
                        Plug(7 & ~(1 << First) & ~(1 << Second));
                    HOST_CHECK_MSG(DesktopDisplay(3 - First - Second) != NULL, "without %u and %u nothing is shown", First, Second);
                    if (Card)
                        ToggleDevice(Back ? First : Second);
                    else
                        Plug(7 & ~(1 << (Back ? Second : First)));
                }
                if (Card)
                    ToggleDevice(Second != First && Back ? Second : First);
                else
                    Plug(7);
                Check("the external displays are back", 6);
                HOST_CHECK_MSG(DesktopDisplay(1) != NULL && DesktopDisplay(1)->pdmwDev->dmPosition.x == 0 && DesktopDisplay(2) != NULL &&
                               DesktopDisplay(2)->pdmwDev->dmPosition.x == (LONG)DesktopDisplay(1)->pdmwDev->dmPelsWidth,
                               "%s %u and %u gone, back %u: at %d and %d", Card ? "cards" : "monitors", First, Second, Back,
                               DesktopDisplay(1) ? (int)DesktopDisplay(1)->pdmwDev->dmPosition.x : -1, DesktopDisplay(2) ? (int)DesktopDisplay(2)->pdmwDev->dmPosition.x : -1);
            }
        }
    }
    Choose(SDC_TOPOLOGY_INTERNAL);
    Check("the first display alone", 1);
    Choose(SDC_TOPOLOGY_EXTEND);
    Check("all displays", 7);
}

static VOID CheckApart(const char *Case, ULONG On, ULONG Failing)
{
    RECTL Rect[DISPLAY_COUNT];
    ULONG i, j;

    for (i = 0; i < gpmdev->cDev; i++)
    {
        MultiDisplayRect(gpmdev->dev[i].ppdev, &Rect[i]);
        for (j = 0; j < i; j++)
            HOST_CHECK_MSG(Rect[i].left >= Rect[j].right || Rect[j].left >= Rect[i].right, "%s, displays %#x, failure %u: two share a place", Case, On, Failing);
    }
    HOST_CHECK_MSG(gpmdev->cDev == 1 || MultiLayoutValid(Rect, gpmdev->cDev), "%s, displays %#x, failure %u: a gap", Case, On, Failing);
}

/* "Second screen only" that fails halfway saves nothing, so the saved layout comes back with the next event or start */
static VOID TestExternalNotSaved(ULONG On)
{
    ULONG Attach[DISPLAY_COUNT], Failing, i;
    DWORD Left[DISPLAY_COUNT];

    for (Failing = 1; Failing < 10; Failing++)
    {
        StartOn(3, 7, TRUE);
        Choose(SDC_TOPOLOGY_EXTEND);
        for (i = 0; i < 3; i++)
        {
            if (!(On & (1u << i)))
                HOST_CHECK(Change(i, 0, 0, CDS_UPDATEREGISTRY) == DISP_CHANGE_SUCCESSFUL);
        }
        if (On == 5)
            HOST_CHECK(Change(2, 1360, 1360, CDS_UPDATEREGISTRY) == DISP_CHANGE_SUCCESSFUL);
        Check("before", On);
        RtlCopyMemory(Attach, SavedAttach, sizeof(Attach));
        RtlCopyMemory(Left, SavedLeft, sizeof(Left));
        if (Failing < 7)
            FailAttachOf = Failing;
        else if (Failing == 9)
            LockedKey = 2;
        else
            *(Failing == 7 ? &FailDetach : &FailSwitch) = TRUE;
        ModeSets = 0;
        if (NtUserSetDisplayConfig(0, NULL, 0, NULL, SDC_TOPOLOGY_EXTERNAL | SDC_APPLY) != ERROR_SUCCESS)
        {
            HOST_CHECK_MSG(On != 3 || Failing != 4 || ModeSets == 0, "nobody joins or leaves, and the others are switched %u times", ModeSets);
            HOST_CHECK_MSG(RtlEqualMemory(Attach, SavedAttach, sizeof(Attach)) && RtlEqualMemory(Left, SavedLeft, sizeof(Left)),
                           "displays %#x, failure %u: something is saved", On, Failing);
            FailAttachOf = 0;
            FailDetach = FailSwitch = FALSE;
            LockedKey = DISPLAY_COUNT;
            HOST_CHECK(RunPasses() <= 6);
            CheckApart("after the failure", On, Failing);
            InterlockedExchange(&Devices[2].lMonitorEvent, 1);
            UserQueueDisplayConfigurationUpdate();
            HOST_CHECK(RunPasses() <= 6);
            CheckApart("after an event", On, Failing);
            ForgetLayouts();
            HOST_CHECK(NtUserChangeDisplaySettings(NULL, NULL, 0, NULL) == DISP_CHANGE_SUCCESSFUL);
            HOST_CHECK(RunPasses() <= 6);
            CheckApart("after a start", On, Failing);
            for (i = 0; i < 3; i++)
                HOST_CHECK_MSG(!(On & (1u << i)) || DesktopDisplay(i) != NULL, "displays %#x, failure %u: display %u is not back", On, Failing, i);
        }
        FailAttachOf = 0;
        FailDetach = FailSwitch = FALSE;
        LockedKey = DISPLAY_COUNT;
        HOST_CHECK(RunPasses() <= 6);
        Choose(SDC_TOPOLOGY_EXTERNAL);
        Check("chosen again", 6);
        CheckApart("chosen again", On, Failing);
        HOST_CHECK(SavedAttach[0] == 0 && SavedAttach[1] == 1 && SavedAttach[2] == 1 && SavedLeft[1] == 0 && SavedLeft[2] == 1360);
        HOST_CHECK_MSG(SavedLeft[0] == 0, "the place of the display that is saved off is now %d", SavedLeft[0]);
        HOST_CHECK(!Devices[0].bLeftThisSession);
    }
}

/* A layout is chosen while monitors are away, and they are back only after a restart */
static VOID TestChosenWithout(ULONG Displays, UINT32 Topology, ULONG Away)
{
    const ULONG All = (1u << Displays) - 1;

    StartOn(Displays, All, TRUE);
    Choose(SDC_TOPOLOGY_EXTEND);
    Choose(Topology);
    Plug(All & ~Away);
    Choose(Topology);
    ForgetLayouts();
    Plug(All);
    HOST_CHECK(NtUserChangeDisplaySettings(NULL, NULL, 0, NULL) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(RunPasses() <= 6);
    CheckApart("back after a restart", Topology, Away);
    CheckNothingHeld();
}

static LONG LeftOf(ULONG Index)
{
    PPDEVOBJ ppdev = DesktopDisplay(Index);

    HOST_CHECK_MSG(ppdev != NULL, "display %u is off", Index);
    return ppdev != NULL ? ppdev->pdmwDev->dmPosition.x : -1;
}

/* Displays with a place are on, those with -1 are off */
static LONG ChoosePlaces(ULONG Displays, const LONG *Left, const ULONG *Width)
{
    DISPLAYCONFIG_PATH_INFO Paths[DISPLAY_COUNT];
    DISPLAYCONFIG_MODE_INFO Modes[DISPLAY_COUNT];
    ULONG i, Count = 0;
    LONG Result;

    RtlZeroMemory(Paths, sizeof(Paths));
    RtlZeroMemory(Modes, sizeof(Modes));
    for (i = 0; i < Displays; i++)
    {
        if (Left[i] < 0)
            continue;
        Paths[Count].flags = DISPLAYCONFIG_PATH_ACTIVE;
        Paths[Count].sourceInfo.id = i;
        Paths[Count].sourceInfo.modeInfoIdx = Count;
        Modes[Count].infoType = DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE;
        Modes[Count].id = i;
        Modes[Count].sourceMode.width = Width != NULL ? Width[i] : 1360;
        Modes[Count].sourceMode.height = 765;
        Modes[Count].sourceMode.pixelFormat = DISPLAYCONFIG_PIXELFORMAT_32BPP;
        Modes[Count++].sourceMode.position.x = Left[i];
    }
    Result = UserSetSuppliedDisplayConfig(Count, Paths, Count, Modes, SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_APPLY | SDC_SAVE_TO_DATABASE);
    HOST_CHECK(RunPasses() <= 6);
    return Result;
}

static VOID Restart(ULONG Connected)
{
    ForgetLayouts();
    Plug(Connected);
    HOST_CHECK(NtUserChangeDisplaySettings(NULL, NULL, 0, NULL) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(RunPasses() <= 6);
}

/* The saved place of a display that is away is taken by one that is on, and duplicates stay duplicated */
static VOID TestSavedPlaces(VOID)
{
    StartOn(3, 7, TRUE);
    Choose(SDC_TOPOLOGY_EXTEND);
    Plug(5);
    HOST_CHECK(Change(2, 1360, 1360, CDS_UPDATEREGISTRY) == DISP_CHANGE_SUCCESSFUL);
    Restart(7);
    CheckApart("moved by name", 7, 0);

    /* A display that is saved off does not have its place */
    StartOn(3, 7, TRUE);
    Choose(SDC_TOPOLOGY_EXTEND);
    HOST_CHECK(Change(2, 0, 0, CDS_UPDATEREGISTRY) == DISP_CHANGE_SUCCESSFUL);
    SavedLeft[2] = 1360;
    Plug(5);
    HOST_CHECK(Change(2, 1360, 1360, CDS_UPDATEREGISTRY) == DISP_CHANGE_SUCCESSFUL);
    Restart(7);
    CheckApart("back on at the place of another", 7, 0);

    StartOn(4, 15, TRUE);
    Choose(SDC_TOPOLOGY_EXTEND);
    Plug(13);
    HOST_CHECK(ChoosePlaces(4, (LONG[]){ 0, -1, 0, 1360 }, NULL) == ERROR_SUCCESS);
    Restart(15);
    HOST_CHECK_MSG(LeftOf(0) == 0 && LeftOf(2) == 0, "the duplicates are at %d and %d", LeftOf(0), LeftOf(2));
    HOST_CHECK_MSG(LeftOf(3) != LeftOf(1), "displays 1 and 3 are both at %d", LeftOf(1));

    StartOn(3, 7, TRUE);
    Choose(SDC_TOPOLOGY_CLONE);
    Plug(3);
    Choose(SDC_TOPOLOGY_CLONE);
    Restart(7);
    HOST_CHECK_MSG(LeftOf(0) == 0 && LeftOf(1) == 0 && LeftOf(2) == 0, "all duplicated: %d %d %d", LeftOf(0), LeftOf(1), LeftOf(2));

    /* Two duplicates and one beside them. The one that is away is a duplicate */
    StartOn(3, 7, TRUE);
    HOST_CHECK(ChoosePlaces(3, (LONG[]){ 0, 0, 1360 }, NULL) == ERROR_SUCCESS);
    Plug(5);
    HOST_CHECK(ChoosePlaces(3, (LONG[]){ 0, -1, 1360 }, (ULONG[]){ 1360, 0, 1024 }) == ERROR_SUCCESS);
    SavedAttach[1] = 1;
    Restart(7);
    HOST_CHECK_MSG(LeftOf(0) == 0 && LeftOf(1) == 0 && LeftOf(2) == 1360, "a duplicate returns: %d %d %d", LeftOf(0), LeftOf(1), LeftOf(2));
}

/* Settings that are saved one display at a time, applied later or not at all */
static VOID TestSavedOneByOne(VOID)
{
    /* Two displays that are off are to be duplicates beside the first one */
    StartOn(3, 1, TRUE);
    HOST_CHECK(Change(1, 1360, 1360, CDS_UPDATEREGISTRY | CDS_NORESET) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(Change(2, 1360, 1360, CDS_UPDATEREGISTRY | CDS_NORESET) == DISP_CHANGE_SUCCESSFUL);
    Restart(7);
    HOST_CHECK_MSG(LeftOf(0) == 0 && LeftOf(1) == 1360 && LeftOf(2) == 1360, "duplicates are at %d and %d", LeftOf(1), LeftOf(2));

    /* The first place to the right of all displays that are on is saved for one of them, but not applied yet */
    StartOn(3, 7, TRUE);
    Choose(SDC_TOPOLOGY_EXTEND);
    Plug(5);
    HOST_CHECK(Change(2, 1360, 2720, CDS_UPDATEREGISTRY | CDS_NORESET) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(Change(0, 1360, 1360, CDS_UPDATEREGISTRY | CDS_NORESET) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK_MSG(SavedLeft[1] >= 4080, "saved at %d, %d and %d", SavedLeft[0], SavedLeft[1], SavedLeft[2]);

    /* The only display that is on takes another size, at the place of the one that was the main one */
    StartOn(2, 3, TRUE);
    Choose(SDC_TOPOLOGY_EXTEND);
    Plug(2);
    HOST_CHECK(Change(1, 1024, 0, CDS_UPDATEREGISTRY) == DISP_CHANGE_SUCCESSFUL);
    Restart(3);
    CheckApart("the only display is saved", 3, 0);

    /* A change that is not saved leaves the others as they are */
    StartOn(3, 7, TRUE);
    Choose(SDC_TOPOLOGY_EXTEND);
    Plug(5);
    LockedKey = 2;
    HOST_CHECK(Change(2, 1360, 1360, CDS_UPDATEREGISTRY) != DISP_CHANGE_SUCCESSFUL);
    LockedKey = DISPLAY_COUNT;
    HOST_CHECK_MSG(SavedLeft[1] == 1360, "the display that is away is moved to %d", SavedLeft[1]);
}

/* Displays that are away keep their saved places when nothing takes them */
static VOID TestPlacesNotTaken(VOID)
{
    WCHAR Name[RTL_NUMBER_OF(Devices[1].szNtDeviceName)];

    /* The first display is saved off and holds the desktop while the monitors of the others are away */
    StartOn(3, 7, TRUE);
    Choose(SDC_TOPOLOGY_EXTEND);
    HOST_CHECK(ChoosePlaces(3, (LONG[]){ -1, 0, 1360 }, NULL) == ERROR_SUCCESS);
    Plug(1);
    Check("the first display holds the desktop", 1);
    HOST_CHECK(Change(0, 1024, 0, CDS_UPDATEREGISTRY) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK_MSG(SavedAttach[0] == 0 && SavedLeft[1] == 0 && SavedLeft[2] == 1360, "saved %u, the others at %d and %d", SavedAttach[0], SavedLeft[1], SavedLeft[2]);

    /* The removed device of a display is still listed beside the one it returned as, with the same settings */
    StartOn(3, 7, TRUE);
    Choose(SDC_TOPOLOGY_EXTEND);
    Plug(5);
    RtlCopyMemory(Name, Devices[1].szNtDeviceName, sizeof(Name));
    RtlCopyMemory(Devices[1].szNtDeviceName, Devices[2].szNtDeviceName, sizeof(Name));
    SavedLeft[1] = 2720;
    HOST_CHECK(Change(2, 1360, 1360, CDS_UPDATEREGISTRY) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK_MSG(SavedLeft[1] == 1360, "the display is saved at %d", SavedLeft[1]);
    RtlCopyMemory(Devices[1].szNtDeviceName, Name, sizeof(Name));
}

static LONG ChangePlace(ULONG Index, LONG x, LONG y)
{
    UNICODE_STRING Name;
    DEVMODEW Mode;
    LONG Result;

    RtlZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_POSITION;
    Mode.dmPosition.x = x;
    Mode.dmPosition.y = y;
    RtlInitUnicodeString(&Name, Devices[Index].szWinDeviceName);
    Result = NtUserChangeDisplaySettings(&Name, &Mode, CDS_UPDATEREGISTRY | CDS_NORESET, NULL);
    HOST_CHECK(RunPasses() <= 6);
    return Result;
}

/* A larger size covers a part of the place of a display that is away */
static VOID TestLargerBesideAway(VOID)
{
    static const LONG Row[] = { 0, 1024, 2384 }, Duplicates[] = { 0, 1024, 1024 };
    static const ULONG Width[] = { 1024, 1360, 1360 };

    StartOn(3, 7, TRUE);
    HOST_CHECK(ChoosePlaces(3, Row, Width) == ERROR_SUCCESS);
    Plug(1);
    SavedTop[1] = 100;
    HOST_CHECK(Change(0, 1360, 0, CDS_UPDATEREGISTRY) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK_MSG(SavedLeft[1] == 1024 && SavedTop[1] == 100 && SavedLeft[2] == 2384, "saved at %d,%d and %d", SavedLeft[1], SavedTop[1], SavedLeft[2]);
    Restart(7);
    HOST_CHECK_MSG(LeftOf(1) == 1360 && LeftOf(2) == 2720, "after a restart at %d and %d", LeftOf(1), LeftOf(2));

    StartOn(3, 7, TRUE);
    HOST_CHECK(ChoosePlaces(3, Duplicates, Width) == ERROR_SUCCESS);
    Plug(1);
    HOST_CHECK(Change(0, 1360, 0, CDS_UPDATEREGISTRY) == DISP_CHANGE_SUCCESSFUL);
    Restart(7);
    HOST_CHECK_MSG(LeftOf(1) == 1360 && LeftOf(2) == 1360, "duplicates after a restart at %d and %d", LeftOf(1), LeftOf(2));
}

/* Two duplicates are away when another display is saved at their place, below the main one */
static VOID TestDuplicatesMoveTogether(VOID)
{
    StartOn(4, 15, TRUE);
    Choose(SDC_TOPOLOGY_EXTEND);
    Plug(9);
    SavedLeft[1] = SavedLeft[2] = 0;
    SavedTop[1] = SavedTop[2] = 765;
    HOST_CHECK(ChangePlace(3, 0, 765) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK_MSG(SavedLeft[3] == 0 && SavedTop[3] == 765, "saved at %d,%d", SavedLeft[3], SavedTop[3]);
    HOST_CHECK_MSG(SavedLeft[1] >= 1360 && SavedLeft[1] == SavedLeft[2] && SavedTop[1] == 0 && SavedTop[2] == 0, "duplicates saved at %d,%d and %d,%d",
                   SavedLeft[1], SavedTop[1], SavedLeft[2], SavedTop[2]);

    /* The same column is not the same place */
    SavedLeft[1] = 0;
    SavedTop[1] = 1530;
    HOST_CHECK(ChangePlace(3, 0, 765) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK_MSG(SavedLeft[1] == 0 && SavedTop[1] == 1530, "the display below moved to %d,%d", SavedLeft[1], SavedTop[1]);
}

/* The displays end where they were asked to when others leave one after the other */
static VOID TestPlacesAfterLeaving(VOID)
{
    StartOn(4, 15, TRUE);
    HOST_CHECK(ChoosePlaces(4, (LONG[]){ 0, 1024, 2384, 3408 }, (ULONG[]){ 1024, 1360, 1024, 1024 }) == ERROR_SUCCESS);
    HOST_CHECK(LeftOf(1) == 1024 && LeftOf(2) == 2384 && LeftOf(3) == 3408);
    HOST_CHECK(ChoosePlaces(4, (LONG[]){ -1, -1, 0, 1024 }, (ULONG[]){ 0, 0, 1024, 1024 }) == ERROR_SUCCESS);
    Check("two left", 12);
    HOST_CHECK_MSG(LeftOf(2) == 0 && LeftOf(3) == 1024 && DesktopDisplay(3)->pdmwDev->dmPosition.y == 0, "displays at %d and %d,%d", LeftOf(2),
                   LeftOf(3), DesktopDisplay(3)->pdmwDev->dmPosition.y);
    HOST_CHECK_MSG(SavedLeft[2] == 0 && SavedLeft[3] == 1024 && SavedTop[3] == 0, "saved at %d and %d,%d", SavedLeft[2], SavedLeft[3], SavedTop[3]);
}

/* A change that cannot be saved is refused before anything changes, and nothing is left for a restart */
static VOID TestNotSaved(VOID)
{
    DWORD Left;

    StartOn(3, 7, TRUE);
    Choose(SDC_TOPOLOGY_EXTERNAL);
    HOST_CHECK(Change(2, 0, 0, CDS_UPDATEREGISTRY) == DISP_CHANGE_SUCCESSFUL);
    Check("one is on", 2);
    LockedKey = 0;
    HOST_CHECK(NtUserSetDisplayConfig(0, NULL, 0, NULL, SDC_TOPOLOGY_EXTERNAL | SDC_APPLY) == ERROR_GEN_FAILURE);
    HOST_CHECK(ChoosePlaces(3, (LONG[]){ -1, 0, 1360 }, NULL) == ERROR_GEN_FAILURE);
    LockedKey = DISPLAY_COUNT;
    Check("the settings of a display that is off are locked", 2);
    HOST_CHECK_MSG(SavedAttach[0] == 0 && SavedAttach[1] == 1 && SavedAttach[2] == 0, "saved %u %u %u", SavedAttach[0], SavedAttach[1], SavedAttach[2]);

    StartOn(3, 7, TRUE);
    Choose(SDC_TOPOLOGY_EXTEND);
    Left = SavedLeft[1];
    FailSwitch = TRUE;
    HOST_CHECK_MSG(Change(0, 1024, 0, CDS_UPDATEREGISTRY) == DISP_CHANGE_FAILED, "a restart is asked for although nothing is saved");
    FailSwitch = FALSE;
    HOST_CHECK(SavedLeft[1] == Left);
    HOST_CHECK(RunPasses() <= 6);
}

static VOID SetTop(ULONG Index, LONG x, LONG y)
{
    DEVMODEW Mode = *DesktopDisplay(Index)->pdmwDev;

    Mode.dmPosition.x = x;
    Mode.dmPosition.y = y;
    SetMode(DesktopDisplay(Index), &Mode);
}

static VOID SetPlace(ULONG Index, LONG x)
{
    SetTop(Index, x, DesktopDisplay(Index)->pdmwDev->dmPosition.y);
}

/* What a change that stopped halfway can leave behind */
static VOID TestSeparate(VOID)
{
    STORED_DISPLAY Stored[3];
    ULONG Case, i;

    for (Case = 0; Case < 7; Case++)
    {
        StartOn(3, 7, TRUE);
        Choose(SDC_TOPOLOGY_EXTEND);
        RtlZeroMemory(Stored, sizeof(Stored));
        for (i = 0; i < 3; i++)
        {
            Stored[i].pGraphicsDevice = &Devices[i];
            Stored[i].ptWas.x = Stored[i].dm.dmPosition.x = (LONG)i * 1360;
            Stored[i].bWasOn = Stored[i].bAttach = TRUE;
        }
        if (Case == 0)
        {
            /* The main display is not the first of the desktop */
            HOST_CHECK(gpmdev->dev[0].ppdev == DesktopDisplay(0));
            Devices[0].StateFlags &= ~DISPLAY_DEVICE_PRIMARY_DEVICE;
            Devices[1].StateFlags |= DISPLAY_DEVICE_PRIMARY_DEVICE;
            SetPlace(1, 0);
        }
        else if (Case == 1)
        {
            SetPlace(2, 4000);
        }
        else
        {
            SetPlace(1, 0);
            SetPlace(2, 1360);
            if (Case == 2)
                Stored[1].ptWas.x = 0;
            else if (Case == 3)
                Stored[1].dm.dmPosition.x = 0;
            else if (Case == 5)
                Stored[1].ptWas.x = 0, Stored[1].ptWas.y = 765;
            else if (Case == 6)
                SetTop(1, 1360, 100), SetTop(2, 1360, 100);
        }
        gDisplayBatch = DisplayBatchOpen;
        HOST_CHECK(UserSeparateDesktopDisplays(Stored, 3));
        gDisplayBatch = DisplayBatchNone;
        HOST_CHECK_MSG(LeftOf(Case == 0 ? 1 : 0) == 0, "case %u: the main display is at %d", Case, LeftOf(Case == 0 ? 1 : 0));
        if (Case == 2 || Case == 3)
            HOST_CHECK_MSG(LeftOf(1) == 0 && LeftOf(2) == 1360, "case %u: duplicates at %d, the other at %d", Case, LeftOf(1), LeftOf(2));
        else
            CheckApart("separated", 7, Case);
        if (Case == 6)
            HOST_CHECK_MSG(DesktopDisplay(1)->pdmwDev->dmPosition.y == 100 && DesktopDisplay(2)->pdmwDev->dmPosition.y == 100, "separated at the heights %d and %d",
                           DesktopDisplay(1)->pdmwDev->dmPosition.y, DesktopDisplay(2)->pdmwDev->dmPosition.y);
    }

    /* The device of a display that was to be on is gone */
    StartOn(3, 1, TRUE);
    Stored[0].pGraphicsDevice = &Devices[1];
    SavedAttach[1] = SavedAttach[0] = 0;
    Stored[1].pGraphicsDevice = &Devices[0];
    HOST_CHECK(UserStoreAppliedDisplays(Stored, 2, 0, FALSE) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(SavedAttach[1] == 0 && SavedAttach[0] == 1);
}

/* An output that cannot say whether it has a monitor, and never listed one, does not make a change the choice for all */
static VOID TestChoiceBesideUnknown(VOID)
{
    StartOn(3, 2, TRUE);
    SavedAttach[2] = NOT_SAVED;
    NoMonitorAnswer[2] = TRUE;
    Plug(5);
    Check("the first display holds the desktop", 1);
    ForgetLayouts();
    HOST_CHECK(Change(0, 1024, 0, 0) == DISP_CHANGE_SUCCESSFUL);
    Plug(7);
    Check("the saved display is back", 2);
}

/* The second display duplicates the first one in a mode it does not list, and a third one is off */
static VOID TestDuplicate(BOOL Save)
{
    StartOn(3, 3, Save);
    Modes[1][0].dmPelsWidth = 1280;
    HOST_CHECK(Change(1, 1360, 0, Save ? CDS_UPDATEREGISTRY : 0) == DISP_CHANGE_SUCCESSFUL);
    Check("duplicated", 3);
    Plug(5);
    Check("the duplicate goes", 1);
    Plug(7);
    Check("the duplicate is back", 3);
    CheckWidth("the duplicate is back", 1, 1360);
    HOST_CHECK_MSG(DesktopDisplay(1) != NULL && DesktopDisplay(1)->pdmwDev->dmPosition.x == 0, "the duplicate comes back beside the first");
    Modes[1][0].dmPelsWidth = 1360;
}

/* Two monitors come back and one of them lists no mode yet: the other one does not wait for it */
static VOID TestOneWithoutModes(BOOL Save, ULONG Bad)
{
    ULONG Count = ModeCounts[Bad];

    StartOn(3, 6, Save);
    Plug(1);
    Check("both in use go", 1);
    ModeCounts[Bad] = 0;
    Plug(7);
    Check("one of them has no modes", 6 & ~(1 << Bad));
    ModeCounts[Bad] = Count;
    UserQueueDisplayConfigurationUpdate();
    HOST_CHECK(RunPasses() <= 6);
    Check("both have modes", 6);
}

/* A driver that cannot say whether a monitor is there gets the desktop only when it listed one */
static VOID TestUnknownMonitor(BOOL Save, ULONG Monitors)
{
    StartOn(2, 2, Save);
    NoMonitorAnswer[0] = TRUE;
    Devices[0].dwMonCnt = Monitors;
    Plug(1);
    Check("the other display does not answer", Monitors != 0 ? 1 : 2);
}

/* The windows of all the displays that go are remembered, each with its display */
static VOID TestWindows(ULONG Displays, ULONG Mask)
{
    PUSER_DEPARTED_WINDOW Departed;
    PLIST_ENTRY Entry;
    ULONG i, Seen = 0;

    StartOn(Displays, Mask, TRUE);
    HasWindows = TRUE;
    for (i = 0; i < DISCONNECTED; i++)
        WindowMonitor[i].hDev = DesktopDisplay(i) != NULL ? (HDEV)DesktopDisplay(i) : NULL;
    Plug(((1 << Displays) - 1) & ~Mask);
    HasWindows = FALSE;
    for (Entry = gleDepartedWindows.Flink; Entry != &gleDepartedWindows; Entry = Entry->Flink)
    {
        Departed = CONTAINING_RECORD(Entry, USER_DEPARTED_WINDOW, Entry);
        for (i = 0; i < DISCONNECTED; i++)
        {
            if (Departed->hwnd == WindowHandles[i])
            {
                HOST_CHECK(wcscmp(Departed->szWinDeviceName, Devices[i].szWinDeviceName) == 0);
                Seen |= 1 << i;
            }
        }
    }
    HOST_CHECK_MSG(Seen == Mask, "windows of the displays 0x%x are remembered, not 0x%x", Seen, Mask);
    while (!IsListEmpty(&gleDepartedWindows))
        ExFreePoolWithTag(CONTAINING_RECORD(RemoveHeadList(&gleDepartedWindows), USER_DEPARTED_WINDOW, Entry), USERTAG_WINDOWLIST);
}

/* The cable moves to another output: the first output has nobody's choice behind it */
static VOID TestOtherOutput(VOID)
{
    StartOn(2, 3, FALSE);
    Plug(2);
    Check("one monitor", 2);
    Plug(1);
    Check("its cable is in the other output", 1);
    Plug(3);
    Check("both outputs", 3);
}

static VOID TestOtherMonitor(BOOL Save)
{
    StartOn(2, 2, Save);
    Plug(1);
    Modes[1][0].dmPelsWidth = 1280;
    Plug(3);
    Check("another monitor on the output", 2);
    CheckWidth("another monitor on the output", 1, 1280);
    Modes[1][0].dmPelsWidth = 1360;
}

/* As on Windows 11, a change made while the monitor is away belongs to the monitors that are there */
/* The monitor that is plugged in again lists the same size with another refresh rate or depth */
static VOID TestOtherFrequency(BOOL Save, ULONG Frequency, ULONG Depth)
{
    PPDEVOBJ ppdev;

    StartOn(2, 2, Save);
    Plug(1);
    Modes[1][0].dmDisplayFrequency = Frequency;
    Modes[1][0].dmBitsPerPel = Depth;
    Plug(3);
    Check("a monitor with another frequency", 2);
    CheckWidth("a monitor with another frequency", 1, 1360);
    ppdev = DesktopDisplay(1);
    HOST_CHECK(ppdev != NULL && ppdev->pdmwDev->dmDisplayFrequency == Frequency && ppdev->pdmwDev->dmBitsPerPel == Depth);
    Modes[1][0].dmDisplayFrequency = 60;
    Modes[1][0].dmBitsPerPel = 32;
}

static VOID TestChangeWhileAway(BOOL Save, BOOL Topology)
{
    StartOn(2, 2, Save);
    Plug(1);
    if (Topology)
        Choose(SDC_TOPOLOGY_INTERNAL);
    HOST_CHECK(Change(0, 1024, 0, Save ? CDS_UPDATEREGISTRY : 0) == DISP_CHANGE_SUCCESSFUL);
    Check("a change while the monitor is away", 1);
    CheckWidth("a change while the monitor is away", 0, 1024);
    Plug(3);
    Check("the monitor is back after a change", 2);
}

/* A choice made with the same monitors connected replaces the one that was remembered */
static VOID TestChoiceReplaces(BOOL Save, UINT32 Topology, ULONG Expected)
{
    StartOn(2, 2, Save);
    Plug(1);
    FailAttach = TRUE;
    Plug(3);
    Check("the monitor is back but cannot join", 1);
    HOST_CHECK(SourceOn[0] && !SourceOn[1]);
    FailAttach = FALSE;
    if (Topology != 0)
    {
        Choose(Topology);
        Check("a new choice", Expected);
    }
    UserQueueDisplayConfigurationUpdate();
    HOST_CHECK(RunPasses() <= 6);
    Check("the next event", Expected);
    if (Expected == 3)
    {
        Plug(1);
        Check("unplugged after the new choice", 1);
        Plug(3);
        Check("back after the new choice", 3);
    }
}

static VOID ChooseBothMeanwhile(VOID);

static void *ExtendThread(void *Context)
{
    HOST_CHECK(NtUserSetDisplayConfig(0, NULL, 0, NULL, SDC_TOPOLOGY_EXTEND | SDC_APPLY) == ERROR_SUCCESS);
    return NULL;
}

static VOID ChooseBothMeanwhile(VOID)
{
    pthread_t Thread;

    Unlocked = NULL;
    HOST_CHECK(gpDisplayJoinThread == NULL && gDisplayBatch == DisplayBatchNone);
    HOST_CHECK(pthread_create(&Thread, NULL, ExtendThread, NULL) == 0);
    HOST_CHECK(pthread_join(Thread, NULL) == 0);
}

/* While the applications hear about the return, the user extends the desktop */
static VOID TestChoiceMeanwhile(BOOL Save)
{
    StartOn(2, 2, Save);
    Plug(1);
    Unlocked = ChooseBothMeanwhile;
    Plug(3);
    HOST_CHECK(Unlocked == NULL);
    Check("extended during the return", 3);
    UserQueueDisplayConfigurationUpdate();
    RunPasses();
    Check("extended during the return, the next event", 3);
}

static VOID TestCannotMove(BOOL Save)
{
    StartOn(2, 2, Save);
    FailMove = TRUE;
    Plug(1);
    Check("the other display cannot take the desktop", 2);
    FailMove = FALSE;
    UserQueueDisplayConfigurationUpdate();
    HOST_CHECK(RunPasses() <= 6);
    Check("the other display can take the desktop now", 1);
    Plug(3);
    Check("back after a move that failed first", 2);
}

/* Several in use and one off: the one that is off takes over only when all of the others are gone */
static VOID TestSeveral(BOOL Save)
{
    StartOn(3, 3, Save);
    Plug(5);
    Check("one of two in use goes", 1);
    Plug(7);
    Check("it is back", 3);
    Plug(4);
    Check("both in use go", 4);
    Plug(7);
    Check("both are back", 3);
    HOST_CHECK(DesktopDisplay(1) != NULL && DesktopDisplay(1)->pdmwDev->dmPosition.x == 1360);
}

/* The monitors go one after the other, and the choice for each set of them comes back */
static VOID TestOneAfterTheOther(BOOL Save)
{
    StartOn(3, 2, Save);
    Plug(5);
    Check("the first goes", 1);
    Plug(4);
    Check("the second goes", 4);
    Plug(5);
    Check("the second is back", 1);
    Plug(7);
    Check("the first is back", 2);
}

/* The card of the only display goes and comes back, also through the disconnected display */
static VOID TestCard(BOOL Save, ULONG Only, BOOL OtherLost)
{
    StartOn(2, 1 << Only, Save);
    if (OtherLost)
        Plug(1 << Only);
    ToggleDevice(Only);
    Check("the card is gone", OtherLost ? 1 << DISCONNECTED : 1 << !Only);
    if (OtherLost)
    {
        Lost[!Only] = FALSE;
        InterlockedExchange(&Devices[!Only].lMonitorEvent, 1);
        UserQueueDisplayConfigurationUpdate();
        HOST_CHECK(RunPasses() <= 6);
        Check("the other monitor is back", 1 << !Only);
    }
    ToggleDevice(Only);
    /* A choice for the session ends with the card */
    Check("the card is back", Save ? 1 << Only : 3);
}

/* Only the displays that come back to the desktop have their outputs switched on */
static VOID TestOtherOutputsStayOff(BOOL Save)
{
    ULONG Changes;

    StartOn(3, 2, Save);
    Plug(5);
    Changes = SourceSwitches[2];
    Plug(7);
    Check("the monitor is back", 2);
    HOST_CHECK_MSG(SourceSwitches[2] == Changes, "the output of a display that stays off was switched");
}

/* The returning monitor lists no mode at all: the desktop stays where it is until it does */
static VOID TestNoModes(BOOL Save)
{
    ULONG Count = ModeCounts[1];

    StartOn(2, 2, Save);
    Plug(1);
    ModeCounts[1] = 0;
    Plug(3);
    Check("the monitor has no modes", 1);
    ModeCounts[1] = Count;
    UserQueueDisplayConfigurationUpdate();
    HOST_CHECK(RunPasses() <= 6);
    Check("the monitor has modes now", 2);
}

/* With more sets of displays than the memory holds, the one remembered first goes */
static VOID TestMemoryFull(VOID)
{
    PUSER_DISPLAY_LAYOUT Layout;
    ULONG i, j, Held = 0;

    ForgetLayouts();
    for (i = 0; i <= 2 * RTL_NUMBER_OF(gapDisplayLayouts); i++)
    {
        Layout = ExAllocatePoolZero(PagedPool, sizeof(*Layout), USERTAG_DISPLAYINFO);
        Layout->cDisplays = Layout->cOff = 1;
        _swprintf(Layout->aDisplay[0].szWinDeviceName, L"on%u", i);
        _swprintf(Layout->aszOff[0], L"off%u", i);
        UserKeepDisplayLayout(Layout);
    }
    for (i = 0; i <= 2 * RTL_NUMBER_OF(gapDisplayLayouts); i++)
    {
        WCHAR Name[CCHDEVICENAME / 2];
        BOOL Found = FALSE;

        _swprintf(Name, L"on%u", i);
        for (j = 0; j < RTL_NUMBER_OF(gapDisplayLayouts); j++)
            Found |= gapDisplayLayouts[j] != NULL && UserLayoutHasDisplay(gapDisplayLayouts[j], Name, FALSE);
        HOST_CHECK_MSG(Found == (i > RTL_NUMBER_OF(gapDisplayLayouts)), "layout %u is %s", i, Found ? "kept" : "forgotten");
        Held += Found;
    }
    HOST_CHECK(Held == RTL_NUMBER_OF(gapDisplayLayouts));
}

/* A layout with the displays 'a' + i that are on the desktop and those that are off */
static PUSER_DISPLAY_LAYOUT NewLayout(ULONG On, ULONG Off)
{
    PUSER_DISPLAY_LAYOUT Layout = ExAllocatePoolZero(PagedPool, sizeof(*Layout), USERTAG_DISPLAYINFO);
    ULONG i;

    for (i = 0; i < 8; i++)
    {
        if ((On >> i) & 1)
            Layout->aDisplay[Layout->cDisplays++].szWinDeviceName[0] = (WCHAR)(L'a' + i);
        if ((Off >> i) & 1)
            Layout->aszOff[Layout->cOff++][0] = (WCHAR)(L'a' + i);
    }
    return Layout;
}

static BOOL HoldsLayout(PUSER_DISPLAY_LAYOUT Layout)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(gapDisplayLayouts) && gapDisplayLayouts[i] != Layout; i++);
    return i < RTL_NUMBER_OF(gapDisplayLayouts);
}

/* Which of two layouts is kept */
static VOID TestKeepLayout(VOID)
{
    static const struct { ULONG OldOn, OldOff, NewOn, NewOff; BOOL KeepsOld, KeepsNew; } Cases[] =
    {
        { 1, 2, 2, 1, TRUE, FALSE },    /* one display stands in for the other */
        { 1, 2, 1, 2, TRUE, FALSE },
        { 1, 2, 3, 0, FALSE, TRUE },    /* the user put both on */
        { 3, 4, 1, 6, TRUE, FALSE },
        { 1, 6, 3, 4, FALSE, TRUE },
        { 3, 4, 3, 0, FALSE, TRUE },    /* the same ones on, while another is not connected */
        { 3, 0, 3, 4, FALSE, TRUE },
        { 3, 4, 3, 8, FALSE, TRUE },
        { 1, 2, 1, 4, TRUE, TRUE },     /* one display beside different others */
        { 3, 4, 5, 0, TRUE, TRUE },
        { 3, 4, 5, 8, TRUE, TRUE },
    };
    PUSER_DISPLAY_LAYOUT Old, New;
    ULONG i, Slot;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        for (Slot = 0; Slot < RTL_NUMBER_OF(gapDisplayLayouts); Slot += RTL_NUMBER_OF(gapDisplayLayouts) - 1)
        {
            ForgetLayouts();
            gapDisplayLayouts[Slot] = Old = NewLayout(Cases[i].OldOn, Cases[i].OldOff);
            New = NewLayout(Cases[i].NewOn, Cases[i].NewOff);
            HOST_CHECK(Old != New);
            UserKeepDisplayLayout(New);
            HOST_CHECK_MSG(HoldsLayout(New) == Cases[i].KeepsNew, "layout case %u, slot %u: the new one", i, Slot);
            HOST_CHECK_MSG(!Cases[i].KeepsOld || HoldsLayout(Old), "layout case %u, slot %u: the old one", i, Slot);
            HOST_CHECK_MSG((gapDisplayLayouts[0] != NULL) + (gapDisplayLayouts[1] != NULL) + (gapDisplayLayouts[7] != NULL) ==
                           Cases[i].KeepsOld + Cases[i].KeepsNew, "layout case %u, slot %u: how many", i, Slot);
        }
    }
    ForgetLayouts();
}

/* What is remembered: the place of each display, the main one, and those that are off */
static VOID TestRememberedLayout(VOID)
{
    const USER_DISPLAY_LAYOUT *Layout;

    /* The only display can still have the place it had beside others */
    StartOn(3, 2, TRUE);
    GlobalPdev.pdmwDev->dmPosition.x = 1360;
    GlobalPdev.pdmwDev->dmPosition.y = 765;
    UserRememberDisplayLayout();
    Layout = gapDisplayLayouts[0];
    HOST_CHECK(Layout != NULL && Layout->cDisplays == 1 && Layout->cOff == 2 && Layout->iMain == 0);
    HOST_CHECK(Layout->aDisplay[0].dm.dmPosition.x == 0 && Layout->aDisplay[0].dm.dmPosition.y == 0);
    HOST_CHECK(wcscmp(Layout->aszOff[0], Devices[0].szWinDeviceName) == 0 && wcscmp(Layout->aszOff[1], Devices[2].szWinDeviceName) == 0);

    /* Two of three, one below the other, and the second one is main */
    StartOn(3, 3, TRUE);
    DesktopDisplay(0)->pdmwDev->dmPosition.x = 100;
    DesktopDisplay(0)->pdmwDev->dmPosition.y = -765;
    DesktopDisplay(1)->pdmwDev->dmPosition.x = DesktopDisplay(1)->pdmwDev->dmPosition.y = 0;
    EngpSetPrimaryGraphicsDevice(&Devices[1]);
    UserRememberDisplayLayout();
    Layout = gapDisplayLayouts[0];
    HOST_CHECK(Layout != NULL && Layout->cDisplays == 2 && Layout->cOff == 1 && Layout->iMain == 1);
    HOST_CHECK(Layout->aDisplay[0].dm.dmPosition.x == 100 && Layout->aDisplay[0].dm.dmPosition.y == -765);
    HOST_CHECK(Layout->aDisplay[1].dm.dmPosition.x == 0 && Layout->aDisplay[1].dm.dmPosition.y == 0);
    /* Both leave, and come back as they were */
    Plug(4);
    Check("both of them go", 4);
    Plug(7);
    Check("both of them are back", 3);
    HOST_CHECK_MSG(Devices[1].StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE, "the main display is another one");
    HOST_CHECK(DesktopDisplay(0) != NULL && DesktopDisplay(0)->pdmwDev->dmPosition.x == 100 && DesktopDisplay(0)->pdmwDev->dmPosition.y == -765);

    /* A display that is about to join: with it the layout is not what the user chose */
    StartOn(3, 1, TRUE);
    SavedAttach[2] = NOT_SAVED;
    Devices[2].bLeftThisSession = FALSE;
    HOST_CHECK(UserDetachedDisplayRejoins(&Devices[2]));
    UserRememberDisplayLayout();
    HOST_CHECK(gapDisplayLayouts[0] == NULL);

    /* Nothing is off */
    StartOn(1, 1, TRUE);
    UserRememberDisplayLayout();
    HOST_CHECK(gapDisplayLayouts[0] == NULL);

    /* No memory, or a display without a device or a mode */
    StartOn(2, 1, TRUE);
    HostPoolFailAfter = 0;
    UserRememberDisplayLayout();
    HostPoolFailAfter = -1;
    HOST_CHECK(gapDisplayLayouts[0] == NULL);
    GlobalPdev.pGraphicsDevice = NULL;
    UserRememberDisplayLayout();
    HOST_CHECK(gapDisplayLayouts[0] == NULL);
}

/* A layout that is there stays where it is while the desktop is not on the console, or on its way back from another display */
static VOID TestLayoutWaits(VOID)
{
    ULONG Case;

    for (Case = 0; Case < 3; Case++)
    {
        StartOn(2, 2, TRUE);
        UserRememberDisplayLayout();
        gbConsoleSession = Case != 0;
        gppdevDetached = Case == 1 ? &ParkedPdev : NULL;
        HOST_CHECK_MSG(UserRestoreDisplayLayout() == (Case == 2), "layout during case %u", Case);
        HOST_CHECK((gapDisplayLayouts[0] == NULL) == (Case == 2));
        gbConsoleSession = TRUE;
        gppdevDetached = NULL;
        Check("nothing to bring back", 2);
    }
    /* Without memory it comes back at the next event */
    StartOn(2, 2, TRUE);
    Plug(1);
    Lost[1] = FALSE;
    HostPoolFailAfter = 0;
    HOST_CHECK(UserRestoreDisplayLayout() && gapDisplayLayouts[0] != NULL);
    HostPoolFailAfter = -1;
    UserQueueDisplayConfigurationUpdate();
    HOST_CHECK(RunPasses() <= 6);
    Check("back once there is memory", 2);
}

/* When the desktop is on displays without a monitor, and one that is off can take it */
static VOID TestUnpluggedAnswer(VOID)
{
    PMDEVOBJ Saved;

    StartOn(3, 3, TRUE);
    HOST_CHECK(!UserOnUnpluggedDisplays());
    Lost[0] = TRUE;
    HOST_CHECK(!UserOnUnpluggedDisplays());
    Lost[1] = TRUE;
    HOST_CHECK(UserOnUnpluggedDisplays());
    gbConsoleSession = FALSE;
    HOST_CHECK(!UserOnUnpluggedDisplays());
    gbConsoleSession = TRUE;
    gppdevDetached = &ParkedPdev;
    HOST_CHECK(!UserOnUnpluggedDisplays());
    gppdevDetached = NULL;
    Saved = gpmdev;
    gpmdev = NULL;
    HOST_CHECK(!UserOnUnpluggedDisplays());
    gpmdev = Saved;
    Removed[1] = TRUE;
    HOST_CHECK(!UserOnUnpluggedDisplays());
    Removed[1] = FALSE;
    Lost[2] = TRUE;
    HOST_CHECK(!UserOnUnpluggedDisplays());
    Lost[2] = FALSE;
    /* One that joins by itself needs no help */
    SavedAttach[2] = NOT_SAVED;
    Devices[2].bLeftThisSession = FALSE;
    HOST_CHECK(UserDetachedDisplayRejoins(&Devices[2]) && !UserOnUnpluggedDisplays());

    StartOn(2, 2, TRUE);
    Lost[1] = TRUE;
    HOST_CHECK(UserOnUnpluggedDisplays());
    NoMonitorAnswer[0] = TRUE;
    Devices[0].dwMonCnt = 0;
    HOST_CHECK(!UserOnUnpluggedDisplays());
    NoMonitorAnswer[0] = FALSE;
}

/* The outputs of displays that stay off are switched off only while the desktop has a display of its own */
static VOID TestUnusedOutputs(VOID)
{
    PMDEVOBJ Saved;
    ULONG Case;

    for (Case = 0; Case < 8; Case++)
    {
        StartOn(2, 2, TRUE);
        SourceOn[0] = TRUE;
        Devices[0].bSourceOff = FALSE;
        SourceSwitches[0] = 0;
        Saved = gpmdev;
        gbConsoleSession = Case != 1;
        gppdevDetached = Case == 2 ? &ParkedPdev : NULL;
        if (Case == 3)
            GlobalPdev.pGraphicsDevice = &Devices[DISCONNECTED];
        Lost[1] = Case == 4;
        Lost[0] = Case == 5;
        if (Case == 6)
        {
            SavedAttach[0] = NOT_SAVED;
            Devices[0].bLeftThisSession = FALSE;
        }
        if (Case == 7)
            gpmdev = NULL;
        UserSwitchOffUnusedOutputs();
        gpmdev = Saved;
        HOST_CHECK_MSG(SourceSwitches[0] == (Case == 0), "case %u: the unused output is switched %u times", Case, SourceSwitches[0]);
        gbConsoleSession = TRUE;
        gppdevDetached = NULL;
    }
}

/* Whether the only display holds the desktop for one that is saved on */
static VOID TestStandsIn(VOID)
{
    StartOn(2, 1, FALSE);
    SavedAttach[0] = 0;
    SavedAttach[1] = 1;
    Devices[1].bLeftThisSession = FALSE;
    gbDisplaysChosen = FALSE;
    HOST_CHECK(UserDisplayStandsIn());
    gbDisplaysChosen = TRUE;
    HOST_CHECK(!UserDisplayStandsIn());
    gbDisplaysChosen = FALSE;
    Devices[1].bLeftThisSession = TRUE;
    HOST_CHECK(!UserDisplayStandsIn());
    Devices[1].bLeftThisSession = FALSE;
    SavedAttach[0] = 1;
    HOST_CHECK(!UserDisplayStandsIn());
    SavedAttach[0] = 0;
    SavedAttach[1] = 0;
    HOST_CHECK(!UserDisplayStandsIn());

    /* Two on the desktop, one of them saved off, and a third one saved on */
    StartOn(3, 3, FALSE);
    SavedAttach[0] = SavedAttach[1] = 0;
    SavedAttach[2] = 1;
    Devices[2].bLeftThisSession = FALSE;
    gbDisplaysChosen = FALSE;
    HOST_CHECK(!UserDisplayStandsIn());
}

/* The user goes back to the saved settings: the desktop leaves the display that was chosen for the session */
static VOID TestSavedSettings(VOID)
{
    StartOn(2, 1, FALSE);
    SavedAttach[0] = 0;
    SavedAttach[1] = 1;
    gbDisplaysChosen = TRUE;
    HOST_CHECK(NtUserChangeDisplaySettings(NULL, NULL, 0, NULL) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(RunPasses() <= 6);
    Check("the saved settings", 2);
}

/* The settings of a display cannot be written, or the change fails: the caller hears about it and nothing else is saved */
static VOID TestChoiceNotSaved(VOID)
{
    DISPLAYCONFIG_PATH_INFO Path;
    LONG Result;

    StartOn(3, 1, TRUE);
    SavedAttach[1] = SavedAttach[2] = 1;
    LockedKey = 1;
    HOST_CHECK(NtUserSetDisplayConfig(0, NULL, 0, NULL, SDC_TOPOLOGY_INTERNAL | SDC_APPLY) == ERROR_GEN_FAILURE);
    HOST_CHECK(SavedAttach[2] == 1);
    LockedKey = DISPLAY_COUNT;
    HOST_CHECK(RunPasses() <= 6);

    RtlZeroMemory(&Path, sizeof(Path));
    Path.flags = DISPLAYCONFIG_PATH_ACTIVE;
    Path.sourceInfo.id = 1;
    Path.sourceInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
    StartOn(2, 1, TRUE);
    SavedAttach[0] = 1;
    SavedAttach[1] = 1;
    FailAttach = TRUE;
    Result = UserSetSuppliedDisplayConfig(1, &Path, 0, NULL, SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_APPLY | SDC_SAVE_TO_DATABASE);
    FailAttach = FALSE;
    HOST_CHECK(Result == ERROR_GEN_FAILURE && SavedAttach[0] == 1 && SavedAttach[1] == 1);
    HOST_CHECK(RunPasses() <= 6);
}

/* A trial neither saves anything nor forgets what was remembered for these displays, and a change of the user does both.
 * A display without a monitor is not saved as off */
static VOID TestTrial(VOID)
{
    DISPLAYCONFIG_PATH_INFO Path;

    RtlZeroMemory(&Path, sizeof(Path));
    Path.flags = DISPLAYCONFIG_PATH_ACTIVE;
    Path.sourceInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
    StartOn(3, 1, TRUE);
    UserRememberDisplayLayout();
    SavedAttach[1] = SavedAttach[2] = 1;
    Lost[2] = TRUE;
    gapDisplayLayouts[0]->cOff = 1;
    HOST_CHECK(UserSetSuppliedDisplayConfig(1, &Path, 0, NULL, SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_VALIDATE | SDC_SAVE_TO_DATABASE) == ERROR_SUCCESS);
    HOST_CHECK(gapDisplayLayouts[0] != NULL && SavedAttach[1] == 1 && SavedAttach[2] == 1);
    HOST_CHECK(UserSetSuppliedDisplayConfig(1, &Path, 0, NULL, SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_APPLY | SDC_SAVE_TO_DATABASE) == ERROR_SUCCESS);
    HOST_CHECK(gapDisplayLayouts[0] == NULL && SavedAttach[0] == 1 && SavedAttach[1] == 0 && SavedAttach[2] == 1);
    HOST_CHECK(RunPasses() <= 6);
}

/* The card of the only display goes. A display that joins by itself gets the desktop before one that was taken off, and one
 * whose driver knows of no monitor only when nothing else is there */
static VOID TestCardAndOthers(VOID)
{
    StartOn(3, 4, TRUE);
    SavedAttach[1] = 1;
    Devices[1].bLeftThisSession = FALSE;
    ToggleDevice(2);
    Check("the one that joins by itself takes over", 2);

    StartOn(2, 2, TRUE);
    NoMonitorAnswer[0] = TRUE;
    Devices[0].dwMonCnt = 0;
    ToggleDevice(1);
    Check("only one without a known monitor is left", 1);
    NoMonitorAnswer[0] = FALSE;
}

/* Two displays without a monitor cannot leave the desktop: it stays, and the next event tries again */
static VOID TestCannotLeave(VOID)
{
    ULONG Changes;

    StartOn(3, 6, TRUE);
    FailDetach = TRUE;
    Changes = Broadcasts;
    Plug(1);
    HOST_CHECK(gpmdev->cDev == 2 && Moves == 0 && Broadcasts == Changes);
    HOST_CHECK(glUnpluggedWait == UNPLUGGED_WAIT_NONE);
    FailDetach = FALSE;
    UserQueueDisplayConfigurationUpdate();
    HOST_CHECK(RunPasses() <= 6);
    Check("they can leave now", 1);
}

/* The applications hear once about the desktop that moved, not about one that could not, and the wait is over after both */
static VOID TestMoveAnnounced(VOID)
{
    ULONG Changes;

    StartOn(2, 2, TRUE);
    Lost[1] = TRUE;
    FailMove = TRUE;
    Changes = Messages;
    glUnpluggedWait = UNPLUGGED_WAIT_OVER;
    UserLeaveUnpluggedDisplays();
    HOST_CHECK(Messages == Changes && glUnpluggedWait == UNPLUGGED_WAIT_NONE);
    FailMove = FALSE;
    glUnpluggedWait = UNPLUGGED_WAIT_OVER;
    UserLeaveUnpluggedDisplays();
    HOST_CHECK_MSG(Messages == Changes + 1, "%u messages for a move", Messages - Changes);
    HOST_CHECK(glUnpluggedWait == UNPLUGGED_WAIT_NONE);
    HOST_CHECK(RunPasses() <= 6);
    Check("the desktop moved", 1);

    StartOn(2, 2, TRUE);
    HoldTimer = TRUE;
    Plug(1);
    HOST_CHECK(glUnpluggedWait == UNPLUGGED_WAIT_RUNS);
    Plug(3);
    HOST_CHECK_MSG(glUnpluggedWait == UNPLUGGED_WAIT_NONE, "the wait goes on though the monitor is back");
    HoldTimer = FALSE;
    HOST_CHECK(RunPasses() <= 6);
}

/* The user chooses while a layout comes back of which one display cannot join yet: it does not come back later */
static VOID TestChoiceDuringPartialReturn(VOID)
{
    ULONG Count = ModeCounts[2];

    StartOn(3, 6, TRUE);
    Plug(1);
    ModeCounts[2] = 0;
    Unlocked = ChooseBothMeanwhile;
    Plug(7);
    HOST_CHECK(Unlocked == NULL);
    ModeCounts[2] = Count;
    HOST_CHECK(NtUserSetDisplayConfig(0, NULL, 0, NULL, SDC_TOPOLOGY_EXTEND | SDC_APPLY) == ERROR_SUCCESS);
    UserQueueDisplayConfigurationUpdate();
    HOST_CHECK(RunPasses() <= 6);
    Check("the choice during the return", 7);
}

/* Before the first desktop there is nothing to forget and nothing to move */
static VOID TestWithoutDesktop(VOID)
{
    PMDEVOBJ Saved;

    StartOn(2, 2, TRUE);
    UserRememberDisplayLayout();
    Saved = gpmdev;
    gpmdev = NULL;
    UserForgetConnectedLayout();
    HOST_CHECK(gapDisplayLayouts[0] != NULL);
    UserFirstDesktopShown();
    InterlockedExchange(&gUserDisplayDetachPending, 1);
    UserQueueDisplayConfigurationUpdate();
    co_UserProcessDisplayConfigurationUpdate();
    HOST_CHECK(gpmdev == NULL && Moves == 0);
    gpmdev = Saved;
}

/* The user chooses something else while a layout comes back of which one display cannot join: it is not kept for later */
static VOID ForgetMeanwhile(VOID)
{
    Unlocked = NULL;
    UserForgetConnectedLayout();
}

static VOID TestPartialReturnForgotten(VOID)
{
    ULONG Count = ModeCounts[2], i, Forget;

    for (Forget = 0; Forget < 2; Forget++)
    {
        StartOn(3, 6, TRUE);
        Plug(1);
        ModeCounts[2] = 0;
        Lost[1] = Lost[2] = FALSE;
        Unlocked = Forget ? ForgetMeanwhile : NULL;
        HOST_CHECK(UserRestoreDisplayLayout() && Unlocked == NULL);
        for (i = 0; i < RTL_NUMBER_OF(gapDisplayLayouts) && gapDisplayLayouts[i] == NULL; i++);
        HOST_CHECK_MSG((i == RTL_NUMBER_OF(gapDisplayLayouts)) == Forget, "forgotten %u: a layout is %skept", Forget, i < RTL_NUMBER_OF(gapDisplayLayouts) ? "" : "not ");
        ModeCounts[2] = Count;
        UserQueueDisplayConfigurationUpdate();
        HOST_CHECK(RunPasses() <= 6);
    }
}

/* No display of the layout lists its modes yet: the desktop stays on the one that holds it */
static VOID TestReturnWithoutModes(VOID)
{
    ULONG Counts[2] = { ModeCounts[1], ModeCounts[2] };

    StartOn(3, 6, TRUE);
    Plug(1);
    ModeCounts[1] = ModeCounts[2] = 0;
    Plug(7);
    Check("none of them lists a mode", 1);
    ModeCounts[1] = Counts[0];
    ModeCounts[2] = Counts[1];
    UserQueueDisplayConfigurationUpdate();
    HOST_CHECK(RunPasses() <= 6);
    Check("both list their modes", 6);
}

/* Another monitor on the output differs in its height only */
static VOID TestOtherHeight(VOID)
{
    StartOn(2, 2, TRUE);
    Plug(1);
    Modes[1][0].dmPelsHeight = Modes[1][1].dmPelsHeight = 900;
    Plug(3);
    HOST_CHECK(DesktopDisplay(1) != NULL && DesktopDisplay(1)->pdmwDev->dmPelsHeight == 900);
    Modes[1][0].dmPelsHeight = Modes[1][1].dmPelsHeight = 765;
}

/* Which display takes the desktop, before anything else joins it */
static VOID TestWhoTakesOver(VOID)
{
    ULONG Case;

    StartOn(3, 4, TRUE);
    SavedAttach[1] = 1;
    Devices[1].bLeftThisSession = FALSE;
    HOST_CHECK(UserDetachedDisplayRejoins(&Devices[1]) && !UserDetachedDisplayRejoins(&Devices[0]));
    HOST_CHECK(UserTakeDesktopToPresentDisplay(&GlobalPdev) && Moves == 1);
    HOST_CHECK_MSG(GlobalPdev.pGraphicsDevice == &Devices[1], "the desktop goes to a display that was kept off");
    HOST_CHECK(RunPasses() <= 6);

    /* One without a known monitor is taken only when the device of the last one is gone */
    for (Case = 0; Case < 2; Case++)
    {
        StartOn(2, 2, TRUE);
        NoMonitorAnswer[0] = TRUE;
        Devices[0].dwMonCnt = 0;
        Lost[1] = TRUE;
        Removed[1] = Case;
        HOST_CHECK_MSG(UserTakeDesktopToPresentDisplay(&GlobalPdev) == (BOOL)Case, "an unknown monitor, removed %u", Case);
        NoMonitorAnswer[0] = Removed[1] = FALSE;
        HOST_CHECK(RunPasses() <= 6);
    }
}

/* All displays without a monitor leave in one go */
static VOID TestAllLeaveAtOnce(VOID)
{
    StartOn(3, 6, TRUE);
    Lost[1] = Lost[2] = TRUE;
    glUnpluggedWait = UNPLUGGED_WAIT_OVER;
    UserLeaveUnpluggedDisplays();
    HOST_CHECK_MSG(gpmdev->cDev == 1 && GlobalPdev.pGraphicsDevice == &Devices[0], "%u displays are left", gpmdev->cDev);
    HOST_CHECK(RunPasses() <= 6);
}

/* A removal of one of several displays, or of none, says nothing about what the user chose */
static VOID TestChoiceAndRemoval(VOID)
{
    ULONG Case;

    for (Case = 0; Case < 3; Case++)
    {
        StartOn(2, Case == 0 ? 1 : 3, TRUE);
        gbDisplaysChosen = TRUE;
        Removed[1] = Case == 2;
        InterlockedExchange(&gUserDisplayDetachPending, 1);
        UserQueueDisplayConfigurationUpdate();
        HOST_CHECK(RunPasses() <= 6);
        HOST_CHECK_MSG(gbDisplaysChosen, "case %u: the choice is forgotten", Case);
        Removed[1] = FALSE;
        gbDisplaysChosen = FALSE;
    }
}

/* A mirroring device is no display: it is not saved, not counted, and no choice for the displays */
static VOID TestMirror(VOID)
{
    DISPLAYCONFIG_PATH_INFO Path;
    ULONG Save;

    for (Save = 0; Save < 2; Save++)
    {
        StartOn(3, 2, Save);
        Devices[2].StateFlags |= DISPLAY_DEVICE_MIRRORING_DRIVER;
        Plug(5);
        Check("beside a mirroring device the display goes", 1);
        Plug(7);
        Check("beside a mirroring device the display is back", 2);
        Devices[2].StateFlags &= ~DISPLAY_DEVICE_MIRRORING_DRIVER;
    }
    StartOn(2, 2, TRUE);
    Devices[0].StateFlags |= DISPLAY_DEVICE_MIRRORING_DRIVER;
    Lost[1] = TRUE;
    HOST_CHECK_MSG(!UserOnUnpluggedDisplays(), "a mirroring device can take the desktop");
    Devices[0].StateFlags &= ~DISPLAY_DEVICE_MIRRORING_DRIVER;

    StartOn(3, 1, FALSE);
    Devices[2].StateFlags |= DISPLAY_DEVICE_MIRRORING_DRIVER;
    SavedAttach[0] = SavedAttach[1] = 0;
    SavedAttach[2] = 1;
    gbDisplaysChosen = FALSE;
    UserForgetConnectedLayout();
    HOST_CHECK(!gbDisplaysChosen);
    RtlZeroMemory(&Path, sizeof(Path));
    Path.flags = DISPLAYCONFIG_PATH_ACTIVE;
    Path.sourceInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
    HOST_CHECK(UserSetSuppliedDisplayConfig(1, &Path, 0, NULL, SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_APPLY | SDC_SAVE_TO_DATABASE) == ERROR_SUCCESS);
    HOST_CHECK_MSG(SavedAttach[2] == 1, "a mirroring device was saved as off");
    HOST_CHECK(RunPasses() <= 6);
    Devices[2].StateFlags &= ~DISPLAY_DEVICE_MIRRORING_DRIVER;
}

/* What is off is saved as off without naming a display that is on, and only after a change that worked */
static VOID TestSaveUnchanged(VOID)
{
    WCHAR aszOff[1][CCHDEVICENAME / 2];

    StartOn(3, 1, TRUE);
    SavedAttach[1] = SavedAttach[2] = 1;
    RtlCopyMemory(aszOff[0], Devices[2].szWinDeviceName, sizeof(aszOff[0]));
    HOST_CHECK(UserStoreUnchangedDisplays(NULL, aszOff, 1, FALSE) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(SavedAttach[0] == 1 && SavedAttach[1] == 1 && SavedAttach[2] == 0);

    StartOn(3, 1, TRUE);
    SavedAttach[1] = SavedAttach[2] = 1;
    FailMove = FailAttach = TRUE;
    HOST_CHECK(NtUserSetDisplayConfig(0, NULL, 0, NULL, SDC_TOPOLOGY_EXTERNAL | SDC_APPLY) != ERROR_SUCCESS);
    FailMove = FailAttach = FALSE;
    HOST_CHECK_MSG(SavedAttach[0] == 1 && SavedAttach[1] == 1 && SavedAttach[2] == 1, "a change that failed is saved: %u %u %u", SavedAttach[0], SavedAttach[1], SavedAttach[2]);
    HOST_CHECK(RunPasses() <= 6);
}

/* The PDEV of the main display has no device: nothing tells which outputs are in use */
static VOID TestMainWithoutDevice(VOID)
{
    StartDevices(2, 1);
    SourceOn[1] = TRUE;
    Devices[1].bSourceOff = FALSE;
    Devices[1].bLeftThisSession = TRUE;
    GlobalPdev.pGraphicsDevice = NULL;
    UserQueueDisplayConfigurationUpdate();
    RunPasses();
    HOST_CHECK(GlobalPdev.pGraphicsDevice == NULL && SourceOn[1]);
}

int main(void)
{
    ULONG Displays, i, Only, First;

    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        AddMode(i, 1360, 765);
        AddMode(i, 1024, 765);
    }
    for (i = 0; i < 2; i++)
    {
        for (Only = 0; Only < 2; Only++)
            TestUnplugOnly(2, Only, i);
        for (Only = 0; Only < 3; Only++)
            TestUnplugOnly(3, Only, i);
        TestQuickReplug(i);
        TestShortLoss(i);
        TestReplugMeanwhile(i);
        TestNoOther(i);
        TestOtherMonitor(i);
        TestOtherFrequency(i, 75, 32);
        TestOtherFrequency(i, 60, 24);
        TestChangeWhileAway(i, FALSE);
        TestChangeWhileAway(i, TRUE);
        TestChoiceReplaces(i, 0, 2);
        TestChoiceReplaces(i, SDC_TOPOLOGY_EXTEND, 3);
        TestChoiceReplaces(i, SDC_TOPOLOGY_INTERNAL, 1);
        TestChoiceMeanwhile(i);
        TestCannotMove(i);
        TestSeveral(i);
        TestOneAfterTheOther(i);
        TestOtherOutputsStayOff(i);
        TestNoModes(i);
        TestDuplicate(i);
        TestOneWithoutModes(i, 1);
        TestOneWithoutModes(i, 2);
        TestUnknownMonitor(i, 0);
        TestUnknownMonitor(i, 1);
        for (Only = 0; Only < 2; Only++)
        {
            TestCard(i, Only, FALSE);
            TestCard(i, Only, TRUE);
        }
    }
    for (i = 2; i <= 3; i++)
    {
        for (Only = 0; Only < i; Only++)
        {
            TestBoot(i, Only);
            for (First = 0; First < i; First++)
                TestSleep(i, Only, First);
        }
    }
    for (i = 0; i < 6; i++)
        TestBootDrop(i % 3, i / 3);
    for (i = 1; i <= 3; i++)
    {
        for (Only = 0; Only < 1u << i; Only++)
        {
            for (First = 0; First < 1u << i; First++)
                TestStart(i, Only, First);
            if (Only != 0)
                TestConsoleReturns(i, Only);
        }
    }
    for (i = 0; i < 2; i++)
    {
        TestConsoleReturnsAfterChoice(i);
        TestChoiceSavedLater(i, FALSE);
        TestChoiceSavedLater(i, TRUE);
    }
    for (i = 0; i < 3; i++)
    {
        for (Only = 0; Only < 3; Only++)
        {
            /* A start shows the desktop on the first display when the saved one is away */
            if (Only != i && (i == 0 || Only == 0))
                TestStandInReturns(i, Only);
        }
    }
    TestNewBesideHolder();
    TestSessionChoice();
    TestSessionChoiceStays();
    TestSessionChoiceReturns();
    TestLayoutDuringWait(FALSE);
    TestLayoutDuringWait(TRUE);
    TestBothCards();
    TestChoiceBesideUnknown();
    for (i = 0; i < 8; i++)
        TestExternalDisplays((ULONG[]){ 1, 2, 6, 7 }[i / 2], i % 2 != 0);
    for (i = 0; i < 4; i++)
        TestExternalNotSaved((ULONG[]){ 1, 3, 5, 7 }[i]);
    for (i = 1; i < 16; i++)
    {
        /* Choosing a layout needs two connected displays */
        for (Displays = 3; Displays <= DISCONNECTED; Displays++)
        {
            if (i >= (1u << Displays) || __builtin_popcount(i) + 2 > (int)Displays)
                continue;
            TestChosenWithout(Displays, SDC_TOPOLOGY_EXTERNAL, i);
            TestChosenWithout(Displays, SDC_TOPOLOGY_EXTEND, i);
        }
    }
    TestSavedPlaces();
    TestSavedOneByOne();
    TestPlacesNotTaken();
    TestLargerBesideAway();
    TestDuplicatesMoveTogether();
    TestPlacesAfterLeaving();
    TestNotSaved();
    TestSeparate();
    TestWindows(2, 2);
    TestWindows(3, 6);
    TestOtherOutput();
    TestMemoryFull();
    TestMainWithoutDevice();
    TestChoiceWithoutSize(FALSE);
    TestChoiceWithoutSize(TRUE);
    TestKeepLayout();
    TestRememberedLayout();
    TestLayoutWaits();
    TestUnpluggedAnswer();
    TestUnusedOutputs();
    TestStandsIn();
    TestSavedSettings();
    TestChoiceNotSaved();
    TestTrial();
    TestCardAndOthers();
    TestCannotLeave();
    TestMoveAnnounced();
    TestChoiceDuringPartialReturn();
    TestWithoutDesktop();
    TestPartialReturnForgotten();
    TestReturnWithoutModes();
    TestOtherHeight();
    TestWhoTakesOver();
    TestAllLeaveAtOnce();
    TestChoiceAndRemoval();
    TestMirror();
    TestSaveUnchanged();
    ForgetLayouts();
    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        if (Pdevs[i].pdmwDev != NULL)
            ExFreePoolWithTag(Pdevs[i].pdmwDev, GDITAG_DEVMODE);
    }
    ExFreePoolWithTag(GlobalPdev.pdmwDev, GDITAG_DEVMODE);
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "%lu allocations, %lu frees", (ULONG)HostPoolAllocations, (ULONG)HostPoolFrees);
    return HOST_CHECK_DONE();
}
