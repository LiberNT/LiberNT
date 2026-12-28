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
#define DISPLAY_COUNT 4
#define DISCONNECTED 3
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
static PDEVOBJ ParkedPdev;
static ULONG RegistryKey;

/* One window on each display */
static BOOL HasWindows;
static WND DesktopWindow, Windows[DISCONNECTED];
static HWND WindowHandles[DISCONNECTED + 1] = { (HWND)1, (HWND)2, (HWND)3 };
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
        *Value = 1360;
    else if (wcscmp(Name, L"DefaultSettings.YResolution") == 0)
        *Value = 765;
    else
        return FALSE;
    return TRUE;
}

VOID NTAPI RegWriteDWORD(HKEY Key, PCWSTR Name, DWORD Value)
{
    if (wcscmp(Name, L"Attach.ToDesktop") == 0)
        SavedAttach[KeyDevice] = Value;
}

NTSTATUS NTAPI ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    KeyDevice = Attributes->ObjectName->Buffer[0] - L'0';
    HOST_CHECK(KeyDevice < DISPLAY_COUNT);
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
BOOLEAN FASTCALL UserIsLogonProcess(HANDLE ProcessId) { return FALSE; }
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
        SavedAttach[i] = Save ? 1 : NOT_SAVED;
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
    for (i = 0; i <= RTL_NUMBER_OF(gapDisplayLayouts); i++)
    {
        Layout = ExAllocatePoolZero(PagedPool, sizeof(*Layout), USERTAG_DISPLAYINFO);
        Layout->cDisplays = Layout->cOff = 1;
        _swprintf(Layout->aDisplay[0].szWinDeviceName, L"on%u", i);
        _swprintf(Layout->aszOff[0], L"off%u", i);
        UserKeepDisplayLayout(Layout);
    }
    for (i = 0; i <= RTL_NUMBER_OF(gapDisplayLayouts); i++)
    {
        WCHAR Name[CCHDEVICENAME / 2];
        BOOL Found = FALSE;

        _swprintf(Name, L"on%u", i);
        for (j = 0; j < RTL_NUMBER_OF(gapDisplayLayouts); j++)
            Found |= gapDisplayLayouts[j] != NULL && UserLayoutHasDisplay(gapDisplayLayouts[j], Name);
        HOST_CHECK_MSG(Found == (i != 0), "layout %u is %s", i, Found ? "kept" : "forgotten");
        Held += Found;
    }
    HOST_CHECK(Held == RTL_NUMBER_OF(gapDisplayLayouts));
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
    ULONG i, Only, First;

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
    TestWindows(2, 2);
    TestWindows(3, 6);
    TestOtherOutput();
    TestMemoryFull();
    TestMainWithoutDevice();
    ForgetLayouts();
    return HOST_CHECK_DONE();
}
