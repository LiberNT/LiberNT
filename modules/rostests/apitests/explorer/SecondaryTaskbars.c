/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that each secondary display keeps one taskbar across back-to-back display changes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <shellapi.h>

typedef struct _DISPLAY_AREAS
{
    ULONG Count;
    RECT Rect[16];
} DISPLAY_AREAS;

typedef struct _TRAY_SCAN
{
    ULONG Count;
    ULONG Misplaced;
    RECT Last;
} TRAY_SCAN;

static BOOL CALLBACK
ScanTray(HWND Window, LPARAM Param)
{
    TRAY_SCAN *Scan = (TRAY_SCAN *)Param;
    MONITORINFO Info;
    WCHAR Class[64];
    RECT Rect;

    if (!GetClassNameW(Window, Class, ARRAYSIZE(Class)) || wcscmp(Class, L"Shell_SecondaryTrayWnd") || !IsWindowVisible(Window))
        return TRUE;
    Scan->Count++;
    Info.cbSize = sizeof(Info);
    if (!GetWindowRect(Window, &Rect) ||
        !GetMonitorInfoW(MonitorFromRect(&Rect, MONITOR_DEFAULTTONULL), &Info) ||
        Rect.left != Info.rcMonitor.left || Rect.right != Info.rcMonitor.right || Rect.bottom != Info.rcMonitor.bottom)
    {
        Scan->Last = Rect;
        Scan->Misplaced++;
    }
    return TRUE;
}

static BOOL CALLBACK
CountArea(HMONITOR Monitor, HDC Dc, LPRECT Rect, LPARAM Param)
{
    DISPLAY_AREAS *Areas = (DISPLAY_AREAS *)Param;
    ULONG Index;

    for (Index = 0; Index < Areas->Count; Index++)
    {
        if (EqualRect(&Areas->Rect[Index], Rect))
            return TRUE;
    }
    if (Areas->Count < ARRAYSIZE(Areas->Rect))
        Areas->Rect[Areas->Count++] = *Rect;
    return TRUE;
}

/* A taskbar goes on each display area: displays duplicated over one area share it */
static ULONG
CountDisplayAreas(void)
{
    DISPLAY_AREAS Areas;

    ZeroMemory(&Areas, sizeof(Areas));
    EnumDisplayMonitors(NULL, NULL, CountArea, (LPARAM)&Areas);
    return Areas.Count;
}

static VOID CALLBACK
TrayPlaced(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[64];

    if (Object == OBJID_WINDOW && GetClassNameW(Window, Class, ARRAYSIZE(Class)) && !wcscmp(Class, L"Shell_SecondaryTrayWnd"))
        PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

static BOOL
TraysSettled(ULONG Expected, TRAY_SCAN *Scan)
{
    MSG Msg;

    for (;;)
    {
        ZeroMemory(Scan, sizeof(*Scan));
        EnumWindows(ScanTray, (LPARAM)Scan);
        if (Scan->Count == Expected && Scan->Misplaced == 0)
            return TRUE;
        if (GetMessageW(&Msg, NULL, 0, 0) <= 0)
            return FALSE;
        DispatchMessageW(&Msg);
    }
}

START_TEST(SecondaryTaskbars)
{
    DISPLAY_DEVICEW Device;
    DEVMODEW Original, Mode;
    TRAY_SCAN Scan;
    ULONG Expected;
    DWORD Index;
    LONG Changed, Restored;
    BOOL Found = FALSE;
    HWND Primary = FindWindowW(L"Shell_TrayWnd", NULL);
    DWORD ProcessId = 0;
    HWINEVENTHOOK Hook;

    if (CountDisplayAreas() < 2 || Primary == NULL)
    {
        skip("no taskbar on a desktop of several displays\n");
        return;
    }
    Expected = CountDisplayAreas() - 1;
    ZeroMemory(&Scan, sizeof(Scan));
    EnumWindows(ScanTray, (LPARAM)&Scan);
    if (Scan.Count == 0)
    {
        skip("taskbars are shown on the main display only\n");
        return;
    }
    GetWindowThreadProcessId(Primary, &ProcessId);
    Hook = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_LOCATIONCHANGE, NULL, TrayPlaced, ProcessId, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "no event hook\n");
    if (Hook == NULL)
        return;
    ok(TraysSettled(Expected, &Scan), "%lu secondary taskbars (%lu misplaced, last at %s) for %lu secondary displays\n",
       Scan.Count, Scan.Misplaced, wine_dbgstr_rect(&Scan.Last), Expected);

    for (Index = 0; !Found; Index++)
    {
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        Found = (Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) &&
                !(Device.StateFlags & (DISPLAY_DEVICE_PRIMARY_DEVICE | DISPLAY_DEVICE_MIRRORING_DRIVER));
    }
    ok(Found, "no secondary display device\n");
    if (!Found)
        goto Cleanup;
    ZeroMemory(&Original, sizeof(Original));
    Original.dmSize = sizeof(Original);
    ok(EnumDisplaySettingsW(Device.DeviceName, ENUM_CURRENT_SETTINGS, &Original), "%ls has no current settings\n", Device.DeviceName);
    Found = FALSE;
    for (Index = 0; !Found; Index++)
    {
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        if (!EnumDisplaySettingsW(Device.DeviceName, Index, &Mode))
            break;
        Found = Mode.dmBitsPerPel == 32 && Mode.dmPelsWidth >= 800 && Mode.dmPelsHeight >= 600 &&
                (Mode.dmPelsWidth != Original.dmPelsWidth || Mode.dmPelsHeight != Original.dmPelsHeight);
    }
    if (!Found)
    {
        skip("%ls offers one size only\n", Device.DeviceName);
        goto Cleanup;
    }

    Mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    Original.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    Changed = ChangeDisplaySettingsExW(Device.DeviceName, &Mode, NULL, 0, NULL);
    Restored = ChangeDisplaySettingsExW(Device.DeviceName, &Original, NULL, 0, NULL);
    ok(Changed == DISP_CHANGE_SUCCESSFUL, "changing %ls returned %ld\n", Device.DeviceName, Changed);
    ok(Restored == DISP_CHANGE_SUCCESSFUL, "restoring %ls returned %ld\n", Device.DeviceName, Restored);
    ok(TraysSettled(Expected, &Scan), "after two display changes: %lu secondary taskbars (%lu misplaced, last at %s) for %lu secondary displays\n",
       Scan.Count, Scan.Misplaced, wine_dbgstr_rect(&Scan.Last), Expected);

Cleanup:
    UnhookWinEvent(Hook);
}

#define TWM_OPENSTARTMENU_TEST (WM_USER + 260)

static LONG (WINAPI *pGetDisplayConfigBufferSizes)(UINT32, UINT32 *, UINT32 *);
static LONG (WINAPI *pQueryDisplayConfig)(UINT32, UINT32 *, DISPLAYCONFIG_PATH_INFO *, UINT32 *, DISPLAYCONFIG_MODE_INFO *,
                                          DISPLAYCONFIG_TOPOLOGY_ID *);
static LONG (WINAPI *pSetDisplayConfig)(UINT32, DISPLAYCONFIG_PATH_INFO *, UINT32, DISPLAYCONFIG_MODE_INFO *, UINT32);
static HWND g_SecondaryShown;

static VOID CALLBACK
WindowShown(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[64];

    if (Object != OBJID_WINDOW || !GetClassNameW(Window, Class, ARRAYSIZE(Class)))
        return;
    if (!wcscmp(Class, L"Shell_SecondaryTrayWnd"))
        g_SecondaryShown = Window;
    else
        return;
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

static BOOL CALLBACK
FindFirstSecondaryTray(HWND Window, LPARAM Param)
{
    WCHAR Class[64];

    if (GetClassNameW(Window, Class, ARRAYSIZE(Class)) && !wcscmp(Class, L"Shell_SecondaryTrayWnd") && IsWindowVisible(Window))
    {
        *(HWND *)Param = Window;
        return FALSE;
    }
    return TRUE;
}

static BOOL
QueryPaths(UINT32 Flags, DISPLAYCONFIG_PATH_INFO **Paths, UINT32 *PathCount, DISPLAYCONFIG_MODE_INFO **Modes, UINT32 *ModeCount,
           UINT32 Spare)
{
    *Paths = NULL;
    *Modes = NULL;
    if (pGetDisplayConfigBufferSizes(Flags, PathCount, ModeCount) != ERROR_SUCCESS)
        return FALSE;
    *Paths = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (*PathCount + Spare) * sizeof(**Paths));
    *Modes = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (*ModeCount + Spare) * sizeof(**Modes));
    return *Paths && *Modes && pQueryDisplayConfig(Flags, PathCount, *Paths, ModeCount, *Modes, NULL) == ERROR_SUCCESS;
}

static BOOL
SameSource(const DISPLAYCONFIG_PATH_INFO *A, const DISPLAYCONFIG_PATH_INFO *B)
{
    return (A->sourceInfo.adapterId.LowPart == B->sourceInfo.adapterId.LowPart &&
            A->sourceInfo.adapterId.HighPart == B->sourceInfo.adapterId.HighPart && A->sourceInfo.id == B->sourceInfo.id) ||
           (A->targetInfo.adapterId.LowPart == B->targetInfo.adapterId.LowPart &&
            A->targetInfo.adapterId.HighPart == B->targetInfo.adapterId.HighPart && A->targetInfo.id == B->targetInfo.id);
}

static LONG
ExtendToNextMonitor(const DISPLAYCONFIG_PATH_INFO *Active, UINT32 ActiveCount, const DISPLAYCONFIG_MODE_INFO *ActiveModes,
                    UINT32 ActiveModeCount)
{
    DISPLAYCONFIG_PATH_INFO *All, *Paths;
    DISPLAYCONFIG_MODE_INFO *AllModes, *Modes;
    UINT32 AllCount, AllModeCount, Path, Other, Chosen = MAXUINT32;
    LONG Result = ERROR_NOT_FOUND;

    if (!QueryPaths(QDC_ALL_PATHS, &All, &AllCount, &AllModes, &AllModeCount, 0))
    {
        HeapFree(GetProcessHeap(), 0, All);
        HeapFree(GetProcessHeap(), 0, AllModes);
        return ERROR_GEN_FAILURE;
    }
    for (Path = 0; Path < AllCount && Chosen == MAXUINT32; Path++)
    {
        BOOL Busy = (All[Path].flags & DISPLAYCONFIG_PATH_ACTIVE) || !All[Path].targetInfo.targetAvailable;

        for (Other = 0; Other < ActiveCount && !Busy; Other++)
            Busy = SameSource(&Active[Other], &All[Path]);
        if (!Busy)
            Chosen = Path;
    }
    Paths = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (ActiveCount + 1) * sizeof(*Paths));
    Modes = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (ActiveModeCount + 1) * sizeof(*Modes));
    if (Chosen != MAXUINT32 && Paths && Modes)
    {
        memcpy(Paths, Active, ActiveCount * sizeof(*Paths));
        memcpy(Modes, ActiveModes, ActiveModeCount * sizeof(*Modes));
        Paths[ActiveCount] = All[Chosen];
        Paths[ActiveCount].flags |= DISPLAYCONFIG_PATH_ACTIVE;
        Paths[ActiveCount].sourceInfo.modeInfoIdx = ActiveModeCount;
        Paths[ActiveCount].targetInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
        Modes[ActiveModeCount].infoType = DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE;
        Modes[ActiveModeCount].id = All[Chosen].sourceInfo.id;
        Modes[ActiveModeCount].adapterId = All[Chosen].sourceInfo.adapterId;
        Modes[ActiveModeCount].sourceMode.width = 1024;
        Modes[ActiveModeCount].sourceMode.height = 768;
        Modes[ActiveModeCount].sourceMode.pixelFormat = DISPLAYCONFIG_PIXELFORMAT_32BPP;
        Modes[ActiveModeCount].sourceMode.position.x = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN);
        Result = pSetDisplayConfig(ActiveCount + 1, Paths, ActiveModeCount + 1, Modes,
                                   SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
    }
    HeapFree(GetProcessHeap(), 0, Paths);
    HeapFree(GetProcessHeap(), 0, Modes);
    HeapFree(GetProcessHeap(), 0, All);
    HeapFree(GetProcessHeap(), 0, AllModes);
    return Result;
}

static BOOL
PumpUntilShown(HWND *Shown)
{
    MSG Msg;

    while (*Shown == NULL)
    {
        if (GetMessageW(&Msg, NULL, 0, 0) <= 0)
            return FALSE;
        DispatchMessageW(&Msg);
    }
    return TRUE;
}

#define WATCH_MAX_TRAYS 8
#define WATCH_RESEND_LIMIT 8

static LONG (WINAPI *pDisplayConfigGetDeviceInfo)(DISPLAYCONFIG_DEVICE_INFO_HEADER *);
static RECT g_WatchMonitors[WATCH_MAX_TRAYS];
static ULONG g_WatchMonitorCount;
static ULONG g_FullWorkAreas;
static HWND g_ResendTray;
static RECT g_ResendWorkArea;
static LONG g_ResendCount, g_WatchDepth, g_WatchMaxDepth;
static HANDLE g_WatchReady, g_WatchThread;
static HWND g_WatchWindow;
static DWORD g_TestThreadId;

static VOID
SendDisplayChange(HWND Tray)
{
    HDC Screen = GetDC(NULL);
    INT Bits = GetDeviceCaps(Screen, BITSPIXEL);

    ReleaseDC(NULL, Screen);
    SendMessageW(Tray, WM_DISPLAYCHANGE, Bits, MAKELPARAM(GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)));
}

static LRESULT CALLBACK
WorkAreaWatchProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    MONITORINFO Info;
    ULONG i;

    if (Message == WM_DESTROY)
        PostQuitMessage(0);
    if (Message != WM_SETTINGCHANGE || wParam != SPI_SETWORKAREA)
        return DefWindowProcW(Window, Message, wParam, lParam);
    for (i = 0; i < g_WatchMonitorCount; i++)
    {
        Info.cbSize = sizeof(Info);
        if (GetMonitorInfoW(MonitorFromRect(&g_WatchMonitors[i], MONITOR_DEFAULTTONULL), &Info) &&
            EqualRect(&Info.rcWork, &Info.rcMonitor))
        {
            g_FullWorkAreas++;
        }
    }
    PostThreadMessageW(g_TestThreadId, WM_NULL, 0, 0);
    g_WatchDepth++;
    g_WatchMaxDepth = max(g_WatchMaxDepth, g_WatchDepth);
    if (g_ResendTray != NULL && g_ResendCount < WATCH_RESEND_LIMIT)
    {
        g_ResendCount++;
        SystemParametersInfoW(SPI_SETWORKAREA, 0, &g_ResendWorkArea, 0);
        SendDisplayChange(g_ResendTray);
    }
    g_WatchDepth--;
    return 0;
}

static VOID
ResetWatch(VOID)
{
    g_FullWorkAreas = 0;
    g_WatchDepth = 0;
    g_WatchMaxDepth = 0;
}

/* The sender of a work area waits only briefly: a thread that does nothing else sees each one while it is set */
static DWORD WINAPI
WorkAreaWatchThread(PVOID Context)
{
    MSG Msg;

    g_WatchWindow = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"WorkAreaWatch", NULL, WS_POPUP, 0, 0, 1, 1, NULL,
                                    NULL, GetModuleHandleW(NULL), NULL);
    SetEvent(g_WatchReady);
    while (g_WatchWindow != NULL && GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    return 0;
}

static VOID
DestroyWorkAreaWatch(VOID)
{
    if (g_WatchThread != NULL)
    {
        if (g_WatchWindow != NULL)
            SendMessageW(g_WatchWindow, WM_CLOSE, 0, 0);
        WaitForSingleObject(g_WatchThread, INFINITE);
        CloseHandle(g_WatchThread);
    }
    if (g_WatchReady != NULL)
        CloseHandle(g_WatchReady);
    g_WatchThread = g_WatchReady = NULL;
    g_WatchWindow = NULL;
}

static HWND
CreateWorkAreaWatch(VOID)
{
    WNDCLASSW Class = { 0 };
    MSG Msg;

    Class.lpfnWndProc = WorkAreaWatchProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"WorkAreaWatch";
    RegisterClassW(&Class);
    ResetWatch();
    g_TestThreadId = GetCurrentThreadId();
    PeekMessageW(&Msg, NULL, WM_USER, WM_USER, PM_NOREMOVE);
    g_WatchReady = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (g_WatchReady != NULL)
        g_WatchThread = CreateThread(NULL, 0, WorkAreaWatchThread, NULL, CREATE_SUSPENDED, NULL);
    if (g_WatchThread != NULL)
    {
        SetThreadPriority(g_WatchThread, THREAD_PRIORITY_TIME_CRITICAL);
        ResumeThread(g_WatchThread);
        WaitForSingleObject(g_WatchReady, INFINITE);
    }
    if (g_WatchWindow == NULL)
        DestroyWorkAreaWatch();
    return g_WatchWindow;
}

static VOID
PumpMessages(VOID)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

typedef struct _TRAY_FIND
{
    const RECT *Monitor;
    HWND Window;
} TRAY_FIND;

static BOOL CALLBACK
FindTrayOnMonitor(HWND Window, LPARAM Param)
{
    TRAY_FIND *Find = (TRAY_FIND *)Param;
    MONITORINFO Info = { sizeof(Info) };
    WCHAR Class[64];

    if (GetClassNameW(Window, Class, ARRAYSIZE(Class)) && !wcscmp(Class, L"Shell_SecondaryTrayWnd") &&
        IsWindowVisible(Window) && GetMonitorInfoW(MonitorFromWindow(Window, MONITOR_DEFAULTTONULL), &Info) &&
        EqualRect(&Info.rcMonitor, Find->Monitor))
    {
        Find->Window = Window;
        return FALSE;
    }
    return TRUE;
}

static HWND
TrayOnMonitor(const RECT *Monitor)
{
    TRAY_FIND Find = { Monitor, NULL };

    EnumWindows(FindTrayOnMonitor, (LPARAM)&Find);
    return Find.Window;
}

static BOOL
KeepsRoom(const RECT *Monitor)
{
    MONITORINFO Info = { sizeof(Info) };

    return GetMonitorInfoW(MonitorFromRect(Monitor, MONITOR_DEFAULTTONULL), &Info) && !EqualRect(&Info.rcWork, &Info.rcMonitor);
}

/* Windows 11 fits the taskbar and then the work area to a new display size a moment later */
static BOOL
WorkAreaEndsAtTray(HWND Tray, const RECT *Monitor)
{
    MONITORINFO Info = { sizeof(Info) };
    RECT Rect, Room;

    return GetWindowRect(Tray, &Rect) && Rect.left >= Monitor->left && Rect.top >= Monitor->top &&
           Rect.right <= Monitor->right && Rect.bottom <= Monitor->bottom &&
           GetMonitorInfoW(MonitorFromRect(Monitor, MONITOR_DEFAULTTONULL), &Info) &&
           SubtractRect(&Room, &Info.rcMonitor, &Rect) && EqualRect(&Room, &Info.rcWork);
}

static BOOL
WaitForTaskbars(const RECT *TrayMonitor, const RECT *OtherMonitor, HWND *Tray)
{
    MSG Msg;

    while ((*Tray = TrayOnMonitor(TrayMonitor)) == NULL || !WorkAreaEndsAtTray(*Tray, TrayMonitor) ||
           !KeepsRoom(OtherMonitor) || (!EqualRect(TrayMonitor, OtherMonitor) && TrayOnMonitor(OtherMonitor) != NULL))
    {
        if (GetMessageW(&Msg, NULL, 0, 0) <= 0)
            return FALSE;
        DispatchMessageW(&Msg);
    }
    return TRUE;
}

static LONG
ApplyAndWait(HWND Primary, UINT32 PathCount, DISPLAYCONFIG_PATH_INFO *Paths, UINT32 ModeCount, DISPLAYCONFIG_MODE_INFO *Modes)
{
    LONG Result = pSetDisplayConfig(PathCount, Paths, ModeCount, Modes, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);

    SendMessageW(Primary, WM_NULL, 0, 0);
    PumpMessages();
    return Result;
}

static BOOL
IsMainSource(const DISPLAYCONFIG_PATH_INFO *Path)
{
    DISPLAYCONFIG_SOURCE_DEVICE_NAME Name;
    DISPLAY_DEVICEW Device;
    DWORD Index;

    ZeroMemory(&Name, sizeof(Name));
    Name.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
    Name.header.size = sizeof(Name);
    Name.header.adapterId = Path->sourceInfo.adapterId;
    Name.header.id = Path->sourceInfo.id;
    if (pDisplayConfigGetDeviceInfo(&Name.header) != ERROR_SUCCESS)
        return FALSE;
    for (Index = 0;; Index++)
    {
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            return FALSE;
        if (!_wcsicmp(Device.DeviceName, Name.viewGdiDeviceName))
            return (Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) != 0;
    }
}

static BOOL
TaskbarsOnAllDisplays(VOID)
{
    DWORD Value = 1, Size = sizeof(Value);
    HKEY Key;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", 0, KEY_READ,
                      &Key) != ERROR_SUCCESS)
    {
        return TRUE;
    }
    if (RegQueryValueExW(Key, L"MMTaskbarEnabled", NULL, NULL, (BYTE *)&Value, &Size) != ERROR_SUCCESS)
        Value = 1;
    RegCloseKey(Key);
    return Value != 0;
}

#define DISPLACE_ATTEMPTS 10

static BOOL
FindOtherHeight(HWND Tray, BOOL Higher, MONITORINFOEXW *Info, DEVMODEW *Current, DEVMODEW *Mode)
{
    DWORD Index;
    RECT Rect;

    ZeroMemory(Info, sizeof(*Info));
    ZeroMemory(Current, sizeof(*Current));
    ZeroMemory(Mode, sizeof(*Mode));
    Info->cbSize = sizeof(*Info);
    Current->dmSize = Mode->dmSize = sizeof(*Mode);
    if (!GetMonitorInfoW(MonitorFromWindow(Tray, MONITOR_DEFAULTTOPRIMARY), (MONITORINFO *)Info) || !GetWindowRect(Tray, &Rect) ||
        Rect.top == Info->rcMonitor.top || !EnumDisplaySettingsW(Info->szDevice, ENUM_CURRENT_SETTINGS, Current))
    {
        return FALSE;
    }
    for (Index = 0; EnumDisplaySettingsW(Info->szDevice, Index, Mode); Index++)
    {
        if (Mode->dmBitsPerPel != Current->dmBitsPerPel ||
            (Higher ? Mode->dmPelsHeight <= Current->dmPelsHeight
                    : Mode->dmPelsWidth != Current->dmPelsWidth || Mode->dmPelsHeight == Current->dmPelsHeight))
        {
            continue;
        }
        Mode->dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
        if (ChangeDisplaySettingsExW(Info->szDevice, Mode, NULL, CDS_TEST, NULL) == DISP_CHANGE_SUCCESSFUL)
            return TRUE;
    }
    return FALSE;
}

static VOID CALLBACK
ExplorerWindowMoved(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

static BOOL
SetModeAndWait(HWND Tray, HANDLE Explorer, PCWSTR Device, DEVMODEW *Mode)
{
    MONITORINFO Info = { sizeof(Info) };
    RECT Rect;
    LONG Result;
    MSG Msg;

    Result = ChangeDisplaySettingsExW(Device, Mode, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "changing %ls to %lux%lu returned %ld\n", Device, Mode->dmPelsWidth,
       Mode->dmPelsHeight, Result);
    if (Result != DISP_CHANGE_SUCCESSFUL)
        return FALSE;
    while (GetMonitorInfoW(MonitorFromWindow(Tray, MONITOR_DEFAULTTOPRIMARY), &Info) && GetWindowRect(Tray, &Rect))
    {
        if (Rect.bottom == Info.rcMonitor.bottom)
            return TRUE;
        if (MsgWaitForMultipleObjects(1, &Explorer, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0 + 1)
            break;
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
    }
    ok(FALSE, "the taskbar %p of %ls went away during a display change\n", Tray, Device);
    return FALSE;
}

/* Windows 11 places its taskbars again only when a display really changed, not for a WM_DISPLAYCHANGE alone */
static BOOL
ChangeHeightAndBack(HWND Tray, PCWSTR Device, DEVMODEW *Current, DEVMODEW *Mode)
{
    HWINEVENTHOOK Hook;
    HANDLE Explorer;
    DWORD ProcessId = 0;
    BOOL Changed = FALSE, Restored = FALSE;

    GetWindowThreadProcessId(Tray, &ProcessId);
    Explorer = OpenProcess(SYNCHRONIZE, FALSE, ProcessId);
    Hook = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_LOCATIONCHANGE, NULL, ExplorerWindowMoved, ProcessId, 0,
                           WINEVENT_OUTOFCONTEXT);
    ok(Explorer != NULL && Hook != NULL, "no process handle or event hook\n");
    if (Explorer != NULL && Hook != NULL)
    {
        Changed = SetModeAndWait(Tray, Explorer, Device, Mode);
        Restored = SetModeAndWait(Tray, Explorer, Device, Current);
    }
    if (Hook != NULL)
        UnhookWinEvent(Hook);
    if (Explorer != NULL)
        CloseHandle(Explorer);
    return Changed && Restored;
}

static BOOL
TrayIsAt(HWND Tray, const RECT *Place)
{
    RECT Rect;

    return GetWindowRect(Tray, &Rect) && EqualRect(&Rect, Place);
}

/* A taskbar that was moved along with its display after it had placed itself goes back to its edge */
static VOID
TestDisplacedTaskbar(HWND Primary, HWND Tray, const RECT *Monitor)
{
    MONITORINFOEXW Main, Side;
    DEVMODEW Current, Mode, SideCurrent, SideMode;
    RECT Before;
    HWND Settled = NULL;
    BOOL Placed, SideChanges;
    ULONG Attempt = 0;

    Placed = WaitForTaskbars(Monitor, Monitor, &Settled) && Settled == Tray && GetWindowRect(Tray, &Before);
    ok(Placed, "the display at %s has the taskbar %p, not %p\n", wine_dbgstr_rect(Monitor), Settled, Tray);
    if (!Placed)
        return;
    Placed = Before.left == Monitor->left && Before.right == Monitor->right && Before.bottom == Monitor->bottom;
    ok(Placed, "the taskbar of the display at %s is at %s\n", wine_dbgstr_rect(Monitor), wine_dbgstr_rect(&Before));
    if (!Placed)
        return;
    if (!FindOtherHeight(Primary, FALSE, &Main, &Current, &Mode))
    {
        skip("no taskbar at the bottom of a main display with another mode of the same width\n");
        return;
    }
    SideChanges = FindOtherHeight(Tray, TRUE, &Side, &SideCurrent, &SideMode);
    do
    {
        Placed = SetWindowPos(Tray, NULL, Before.left, Before.top - 64, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        ok(Placed, "SetWindowPos failed: %lu\n", GetLastError());
        Attempt++;
        if (!Placed || !ChangeHeightAndBack(Primary, Main.szDevice, &Current, &Mode))
            break;
        Placed = TrayIsAt(Tray, &Before);
        /* Windows 11 can place the main taskbar first: a change of this display ends what is still pending */
    } while (!Placed && Attempt < DISPLACE_ATTEMPTS && SideChanges &&
             ChangeHeightAndBack(Tray, Side.szDevice, &SideCurrent, &SideMode));
    trace("%lu attempts\n", Attempt);
    ok(Placed, "the taskbar did not go back to %s after a display change\n", wine_dbgstr_rect(&Before));
    if (!TrayIsAt(Tray, &Before))
    {
        SetWindowPos(Tray, NULL, Before.left, Before.top, Before.right - Before.left, Before.bottom - Before.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

static VOID
TestDisplayChangeInPlace(HWND Primary, HWND Tray, const RECT *Monitor)
{
    MONITORINFO Before = { sizeof(Before) }, After = { sizeof(After) };

    GetMonitorInfoW(MonitorFromRect(Monitor, MONITOR_DEFAULTTONULL), &Before);
    g_WatchMonitors[0] = *Monitor;
    ResetWatch();
    g_WatchMonitorCount = 1;
    SendDisplayChange(Primary);
    PumpMessages();
    SendMessageW(g_WatchWindow, WM_NULL, 0, 0);
    g_WatchMonitorCount = 0;
    GetMonitorInfoW(MonitorFromRect(Monitor, MONITOR_DEFAULTTONULL), &After);
    ok(IsWindow(Tray) && IsWindowVisible(Tray), "the taskbar of the display at %s was closed by a display change that kept the display\n",
       wine_dbgstr_rect(Monitor));
    ok(EqualRect(&After.rcWork, &Before.rcWork), "the display at %s has the work area %s, it was %s\n", wine_dbgstr_rect(Monitor),
       wine_dbgstr_rect(&After.rcWork), wine_dbgstr_rect(&Before.rcWork));
    ok(g_FullWorkAreas == 0, "%lu times the display with a secondary taskbar had all of it as its work area during a display change\n",
       g_FullWorkAreas);
}

static VOID
TestMainDisplayMoves(HWND Primary, UINT32 PathCount, const DISPLAYCONFIG_PATH_INFO *Paths, UINT32 ModeCount,
                     const DISPLAYCONFIG_MODE_INFO *Modes, UINT32 Main, UINT32 Side)
{
    DISPLAYCONFIG_PATH_INFO *Moved;
    DISPLAYCONFIG_MODE_INFO *MovedModes;
    HWND Tray = NULL;
    LONG Result;

    Moved = HeapAlloc(GetProcessHeap(), 0, PathCount * sizeof(*Moved));
    MovedModes = HeapAlloc(GetProcessHeap(), 0, ModeCount * sizeof(*MovedModes));
    ok(Moved != NULL && MovedModes != NULL, "out of memory\n");
    if (Moved == NULL || MovedModes == NULL)
        goto Cleanup;
    memcpy(Moved, Paths, PathCount * sizeof(*Moved));
    memcpy(MovedModes, Modes, ModeCount * sizeof(*MovedModes));
    MovedModes[Side].sourceMode.position.x = 0;
    MovedModes[Side].sourceMode.position.y = 0;
    MovedModes[Main].sourceMode.position.x = (LONG)MovedModes[Side].sourceMode.width;
    MovedModes[Main].sourceMode.position.y = 0;
    SetRect(&g_WatchMonitors[0], 0, 0, MovedModes[Side].sourceMode.width, MovedModes[Side].sourceMode.height);
    SetRect(&g_WatchMonitors[1], MovedModes[Side].sourceMode.width, 0,
            MovedModes[Side].sourceMode.width + MovedModes[Main].sourceMode.width, MovedModes[Main].sourceMode.height);

    ResetWatch();
    g_WatchMonitorCount = 2;
    Result = ApplyAndWait(Primary, PathCount, Moved, ModeCount, MovedModes);
    ok(Result == ERROR_SUCCESS, "making the other display main returned %ld\n", Result);
    if (Result == ERROR_SUCCESS)
    {
        ok(WaitForTaskbars(&g_WatchMonitors[1], &g_WatchMonitors[0], &Tray),
           "the message loop ended before the taskbars kept room on both displays\n");
        SendMessageW(g_WatchWindow, WM_NULL, 0, 0);
        /* This happens for a moment on Windows 11 too */
        trace("%lu times a display with a taskbar had all of it as its work area as the main display moved\n", g_FullWorkAreas);
    }
    SendMessageW(g_WatchWindow, WM_NULL, 0, 0);
    g_WatchMonitorCount = 0;

Cleanup:
    HeapFree(GetProcessHeap(), 0, Moved);
    HeapFree(GetProcessHeap(), 0, MovedModes);
}

typedef struct _SIDE_LAYOUT
{
    DISPLAYCONFIG_PATH_INFO *Paths, *Extended;
    DISPLAYCONFIG_MODE_INFO *Modes, *ExtendedModes;
    UINT32 PathCount, ModeCount, Main, Side;
    RECT SideRect;
} SIDE_LAYOUT;

static VOID
FreeSideLayout(SIDE_LAYOUT *Layout)
{
    HeapFree(GetProcessHeap(), 0, Layout->Paths);
    HeapFree(GetProcessHeap(), 0, Layout->Modes);
    HeapFree(GetProcessHeap(), 0, Layout->Extended);
    HeapFree(GetProcessHeap(), 0, Layout->ExtendedModes);
    ZeroMemory(Layout, sizeof(*Layout));
}

/* The other display goes to the right of the main one, in a size of its own */
static BOOL
GetSideLayout(SIDE_LAYOUT *Layout)
{
    DISPLAYCONFIG_SOURCE_MODE *Main, *Side;
    UINT32 i, Index, SidePath = 0;

    ZeroMemory(Layout, sizeof(*Layout));
    Layout->Main = Layout->Side = MAXUINT32;
    pGetDisplayConfigBufferSizes = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDisplayConfigBufferSizes");
    pQueryDisplayConfig = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "QueryDisplayConfig");
    pSetDisplayConfig = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetDisplayConfig");
    pDisplayConfigGetDeviceInfo = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "DisplayConfigGetDeviceInfo");
    if (!pGetDisplayConfigBufferSizes || !pQueryDisplayConfig || !pSetDisplayConfig || !pDisplayConfigGetDeviceInfo ||
        !QueryPaths(QDC_ONLY_ACTIVE_PATHS, &Layout->Paths, &Layout->PathCount, &Layout->Modes, &Layout->ModeCount, 0) ||
        Layout->PathCount != 2)
    {
        goto Failed;
    }
    for (i = 0; i < Layout->PathCount; i++)
    {
        Index = Layout->Paths[i].sourceInfo.modeInfoIdx;
        if (Index >= Layout->ModeCount || Layout->Modes[Index].infoType != DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE)
            continue;
        if (IsMainSource(&Layout->Paths[i]))
        {
            Layout->Main = Index;
        }
        else
        {
            Layout->Side = Index;
            SidePath = i;
        }
    }
    if (Layout->Main == MAXUINT32 || Layout->Side == MAXUINT32 || Layout->Main == Layout->Side)
        goto Failed;

    Layout->Extended = HeapAlloc(GetProcessHeap(), 0, Layout->PathCount * sizeof(*Layout->Extended));
    Layout->ExtendedModes = HeapAlloc(GetProcessHeap(), 0, Layout->ModeCount * sizeof(*Layout->ExtendedModes));
    if (Layout->Extended == NULL || Layout->ExtendedModes == NULL)
        goto Failed;
    memcpy(Layout->Extended, Layout->Paths, Layout->PathCount * sizeof(*Layout->Extended));
    memcpy(Layout->ExtendedModes, Layout->Modes, Layout->ModeCount * sizeof(*Layout->ExtendedModes));
    Main = &Layout->ExtendedModes[Layout->Main].sourceMode;
    Side = &Layout->ExtendedModes[Layout->Side].sourceMode;
    Side->width = Main->width == 1024 ? 800 : 1024;
    Side->height = Main->width == 1024 ? 600 : 768;
    Layout->Extended[SidePath].targetInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
    Main->position.x = 0;
    Main->position.y = 0;
    Side->position.x = (LONG)Main->width;
    Side->position.y = 0;
    SetRect(&Layout->SideRect, Main->width, 0, Main->width + Side->width, Side->height);
    return TRUE;

Failed:
    FreeSideLayout(Layout);
    return FALSE;
}

START_TEST(SecondaryTaskbarStays)
{
    HWND Primary = FindWindowW(L"Shell_TrayWnd", NULL), Tray = NULL;
    MONITORINFO Info = { sizeof(Info) };
    HWINEVENTHOOK Hook = NULL;
    DWORD ProcessId = 0;
    HWND Watch = NULL;
    SIDE_LAYOUT Layout;
    LONG Result;

    if (Primary == NULL || !TaskbarsOnAllDisplays() || !GetSideLayout(&Layout))
    {
        skip("no taskbar on two displays with a source each\n");
        return;
    }
    GetMonitorInfoW(MonitorFromWindow(Primary, MONITOR_DEFAULTTOPRIMARY), &Info);
    if (EqualRect(&Info.rcWork, &Info.rcMonitor))
    {
        skip("the taskbar keeps no room on its display\n");
        goto Cleanup;
    }

    GetWindowThreadProcessId(Primary, &ProcessId);
    Hook = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_LOCATIONCHANGE, NULL, WindowShown, ProcessId, 0,
                           WINEVENT_OUTOFCONTEXT);
    Watch = CreateWorkAreaWatch();
    ok(Hook != NULL && Watch != NULL, "no event hook or window\n");
    if (Hook == NULL || Watch == NULL)
        goto Cleanup;
    Result = ApplyAndWait(Primary, Layout.PathCount, Layout.Extended, Layout.ModeCount, Layout.ExtendedModes);
    ok(Result == ERROR_SUCCESS, "extending the desktop returned %ld\n", Result);
    if (Result != ERROR_SUCCESS)
        goto Restore;
    ok(WaitForTaskbars(&Layout.SideRect, &Info.rcMonitor, &Tray),
       "the message loop ended before a secondary taskbar kept room at %s\n", wine_dbgstr_rect(&Layout.SideRect));
    ok(TrayOnMonitor(&Info.rcMonitor) == NULL, "a secondary taskbar lies on the main taskbar's display at %s\n",
       wine_dbgstr_rect(&Info.rcMonitor));
    ok(KeepsRoom(&Info.rcMonitor), "the main display at %s lost its taskbar's room when the desktop was extended\n",
       wine_dbgstr_rect(&Info.rcMonitor));
    if (Tray == NULL || !KeepsRoom(&Info.rcMonitor))
        goto Restore;
    TestDisplayChangeInPlace(Primary, Tray, &Layout.SideRect);
    TestDisplacedTaskbar(Primary, Tray, &Layout.SideRect);
    TestMainDisplayMoves(Primary, Layout.PathCount, Layout.Extended, Layout.ModeCount, Layout.ExtendedModes,
                         Layout.Main, Layout.Side);

Restore:
    Result = ApplyAndWait(Primary, Layout.PathCount, Layout.Paths, Layout.ModeCount, Layout.Modes);
    ok(Result == ERROR_SUCCESS, "restoring the displays returned %ld\n", Result);
Cleanup:
    if (Watch != NULL)
        DestroyWorkAreaWatch();
    if (Hook != NULL)
        UnhookWinEvent(Hook);
    FreeSideLayout(&Layout);
}

static RECT
TrayPlace(const RECT *Monitor, UINT Edge, LONG Thickness)
{
    RECT Place = *Monitor;

    if (Edge == ABE_LEFT)
        Place.right = Place.left + Thickness;
    else if (Edge == ABE_TOP)
        Place.bottom = Place.top + Thickness;
    else if (Edge == ABE_RIGHT)
        Place.left = Place.right - Thickness;
    else
        Place.top = Place.bottom - Thickness;
    return Place;
}

static LONG
TrayThickness(HWND Tray, UINT Edge)
{
    RECT Rect = { 0 };

    GetWindowRect(Tray, &Rect);
    return Edge == ABE_LEFT || Edge == ABE_RIGHT ? Rect.right - Rect.left : Rect.bottom - Rect.top;
}

/* Returns the taskbar of the display once it is on the edge and the work area is what the taskbar leaves */
static HWND
WaitForTrayAt(const RECT *Monitor, UINT Edge, HWND Primary, BOOL Reserves)
{
    MONITORINFO Info = { sizeof(Info) };
    RECT Place, Rect, Work;
    HWND Tray;
    MSG Msg;

    for (;;)
    {
        Place = TrayPlace(Monitor, Edge, TrayThickness(Primary, Edge));
        Work = *Monitor;
        if (Reserves)
            SubtractRect(&Work, Monitor, &Place);
        Tray = TrayOnMonitor(Monitor);
        if (Tray != NULL && GetWindowRect(Tray, &Rect) && EqualRect(&Rect, &Place) &&
            GetMonitorInfoW(MonitorFromRect(Monitor, MONITOR_DEFAULTTONULL), &Info) && EqualRect(&Info.rcWork, &Work))
        {
            return Tray;
        }
        if (GetMessageW(&Msg, NULL, 0, 0) <= 0)
            return NULL;
        DispatchMessageW(&Msg);
    }
}

static VOID
CheckTrayControls(HWND Tray, UINT Edge)
{
    HWND Start = FindWindowExW(Tray, NULL, L"Button", NULL), Clock = FindWindowExW(Tray, NULL, L"TrayClockWClass", NULL);
    HWND Tasks = FindWindowExW(Tray, NULL, L"MSTaskSwWClass", NULL);
    RECT Bar, StartRect, ClockRect, TasksRect, Both;

    ok(Start != NULL && Clock != NULL && Tasks != NULL, "edge %u: the taskbar has no Start button, clock or task buttons\n", Edge);
    if (Start == NULL || Clock == NULL || Tasks == NULL)
        return;
    GetWindowRect(Tray, &Bar);
    GetWindowRect(Start, &StartRect);
    GetWindowRect(Clock, &ClockRect);
    GetWindowRect(Tasks, &TasksRect);
    ok(!IntersectRect(&Both, &StartRect, &TasksRect) && !IntersectRect(&Both, &ClockRect, &TasksRect),
       "edge %u: the task buttons at %s cover the Start button at %s or the clock at %s\n", Edge, wine_dbgstr_rect(&TasksRect),
       wine_dbgstr_rect(&StartRect), wine_dbgstr_rect(&ClockRect));
    if (Edge == ABE_LEFT || Edge == ABE_RIGHT)
    {
        ok(StartRect.bottom <= TasksRect.top && TasksRect.bottom <= ClockRect.top && ClockRect.bottom == Bar.bottom,
           "edge %u: the controls are not from top to bottom: %s, %s, %s\n", Edge, wine_dbgstr_rect(&StartRect),
           wine_dbgstr_rect(&TasksRect), wine_dbgstr_rect(&ClockRect));
    }
    else
    {
        ok(StartRect.right <= TasksRect.left && TasksRect.right <= ClockRect.left && ClockRect.right == Bar.right,
           "edge %u: the controls are not from left to right: %s, %s, %s\n", Edge, wine_dbgstr_rect(&StartRect),
           wine_dbgstr_rect(&TasksRect), wine_dbgstr_rect(&ClockRect));
    }
}

static VOID
SetTrayState(HWND Primary, UINT State)
{
    APPBARDATA Bar = { sizeof(Bar) };

    Bar.hWnd = Primary;
    Bar.lParam = State;
    SHAppBarMessage(ABM_SETSTATE, &Bar);
}

static VOID
TestEdges(HWND Primary, const RECT *MainMonitor, const RECT *SideMonitor)
{
    static const UINT Edges[] = { ABE_TOP, ABE_LEFT, ABE_RIGHT, ABE_BOTTOM };
    ULONG Index;
    RECT Place;
    HWND Tray;

    for (Index = 0; Index < ARRAYSIZE(Edges); Index++)
    {
        Place = TrayPlace(MainMonitor, Edges[Index], Edges[Index] == ABE_LEFT || Edges[Index] == ABE_RIGHT ? 80 : 48);
        SendMessageW(Primary, WM_ENTERSIZEMOVE, 0, 0);
        SetWindowPos(Primary, NULL, Place.left, Place.top, Place.right - Place.left, Place.bottom - Place.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        SendMessageW(Primary, WM_EXITSIZEMOVE, 0, 0);
        SendMessageW(Primary, WM_SIZE, SIZE_RESTORED, 0);
        Tray = WaitForTrayAt(SideMonitor, Edges[Index], Primary, TRUE);
        ok(Tray != NULL, "the other taskbar did not follow to edge %u\n", Edges[Index]);
        if (Tray != NULL)
            CheckTrayControls(Tray, Edges[Index]);
    }
}

static VOID
TestAutoHide(HWND Primary, const RECT *MainMonitor, const RECT *SideMonitor, UINT State)
{
    RECT Shown, Rect = { 0 }, Visible;
    POINT Cursor;
    HWND Tray;
    MSG Msg;

    GetCursorPos(&Cursor);
    SetCursorPos((MainMonitor->left + MainMonitor->right) / 2, (MainMonitor->top + MainMonitor->bottom) / 2);
    Tray = WaitForTrayAt(SideMonitor, ABE_BOTTOM, Primary, TRUE);
    GetWindowRect(Tray, &Shown);
    SetTrayState(Primary, State | ABS_AUTOHIDE);
    ok(WaitForTrayAt(SideMonitor, ABE_BOTTOM, Primary, FALSE) == Tray, "the taskbar was replaced\n");

    while (GetWindowRect(Tray, &Rect) && Rect.top < Shown.bottom - GetSystemMetrics(SM_CYSIZEFRAME) &&
           GetMessageW(&Msg, NULL, 0, 0) > 0)
    {
        DispatchMessageW(&Msg);
    }
    ok(IntersectRect(&Visible, &Rect, SideMonitor) && Visible.bottom - Visible.top == GetSystemMetrics(SM_CYSIZEFRAME),
       "the hidden taskbar is at %s\n", wine_dbgstr_rect(&Rect));
    SendDisplayChange(Primary);
    ok(IsWindow(Tray), "a display change replaced the hidden taskbar\n");

    SetCursorPos((Shown.left + Shown.right) / 2, Shown.bottom - 1);
    while (GetWindowRect(Tray, &Rect) && !EqualRect(&Rect, &Shown) && GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    ok(EqualRect(&Rect, &Shown), "the taskbar under the pointer is at %s, not at %s\n", wine_dbgstr_rect(&Rect),
       wine_dbgstr_rect(&Shown));
    SetTrayState(Primary, State);
    ok(WaitForTrayAt(SideMonitor, ABE_BOTTOM, Primary, TRUE) == Tray, "the taskbar did not keep its room again\n");
    SetCursorPos(Cursor.x, Cursor.y);
}

START_TEST(SecondaryTaskbarFollows)
{
    HWND Primary = FindWindowW(L"Shell_TrayWnd", NULL);
    MONITORINFO Info = { sizeof(Info) };
    APPBARDATA Bar = { sizeof(Bar) };
    HWINEVENTHOOK Hook = NULL;
    DWORD ProcessId = 0;
    HWND Watch = NULL;
    SIDE_LAYOUT Layout;
    LONG Result;
    UINT State;

    if (Primary == NULL || !TaskbarsOnAllDisplays() || !GetSideLayout(&Layout))
    {
        skip("no taskbar on two displays with a source each\n");
        return;
    }
    State = (UINT)SHAppBarMessage(ABM_GETSTATE, &Bar);
    Bar.hWnd = Primary;
    if ((State & ABS_AUTOHIDE) || !SHAppBarMessage(ABM_GETTASKBARPOS, &Bar) || Bar.uEdge != ABE_BOTTOM)
    {
        skip("the taskbar hides or is not at the bottom\n");
        goto Cleanup;
    }
    GetWindowThreadProcessId(Primary, &ProcessId);
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_LOCATIONCHANGE, NULL, WindowShown, ProcessId, 0,
                           WINEVENT_OUTOFCONTEXT);
    Watch = CreateWorkAreaWatch();
    ok(Hook != NULL && Watch != NULL, "no event hook or window\n");
    if (Hook == NULL || Watch == NULL)
        goto Cleanup;
    Result = ApplyAndWait(Primary, Layout.PathCount, Layout.Extended, Layout.ModeCount, Layout.ExtendedModes);
    ok(Result == ERROR_SUCCESS, "extending the desktop returned %ld\n", Result);
    if (Result != ERROR_SUCCESS)
        goto Restore;
    GetMonitorInfoW(MonitorFromWindow(Primary, MONITOR_DEFAULTTOPRIMARY), &Info);
    WaitForTrayAt(&Layout.SideRect, ABE_BOTTOM, Primary, TRUE);
    TestAutoHide(Primary, &Info.rcMonitor, &Layout.SideRect, State);
    TestEdges(Primary, &Info.rcMonitor, &Layout.SideRect);
    SendDisplayChange(Primary);
    ok(WaitForTrayAt(&Layout.SideRect, ABE_BOTTOM, Primary, TRUE) != NULL, "the taskbar did not go back\n");

Restore:
    Result = ApplyAndWait(Primary, Layout.PathCount, Layout.Paths, Layout.ModeCount, Layout.Modes);
    ok(Result == ERROR_SUCCESS, "restoring the displays returned %ld\n", Result);
Cleanup:
    if (Watch != NULL)
        DestroyWorkAreaWatch();
    if (Hook != NULL)
        UnhookWinEvent(Hook);
    FreeSideLayout(&Layout);
}

START_TEST(DisplayChangeInDisplayChange)
{
    HWND Primary = FindWindowW(L"Shell_TrayWnd", NULL), Watch;
    MONITORINFO Before = { sizeof(Before) }, After = { sizeof(After) };
    APPBARDATA Bar = { sizeof(Bar) };
    POINT Origin = { 0, 0 };
    MONITORINFOEXW Main;
    DEVMODEW Current, Mode;
    MSG Msg;

    if (Primary == NULL || (SHAppBarMessage(ABM_GETSTATE, &Bar) & ABS_AUTOHIDE))
    {
        skip("no taskbar that keeps room on its display\n");
        return;
    }
    Watch = CreateWorkAreaWatch();
    ok(Watch != NULL, "CreateWindowEx failed with %lu\n", GetLastError());
    if (Watch == NULL)
        return;
    while (GetMonitorInfoW(MonitorFromPoint(Origin, MONITOR_DEFAULTTOPRIMARY), &Before) &&
           EqualRect(&Before.rcWork, &Before.rcMonitor) && GetMessageW(&Msg, NULL, 0, 0) > 0)
    {
        DispatchMessageW(&Msg);
    }
    g_ResendWorkArea = Before.rcMonitor;
    g_ResendCount = 0;
    g_ResendTray = Primary;
    SystemParametersInfoW(SPI_SETWORKAREA, 0, &g_ResendWorkArea, 0);
    SendDisplayChange(Primary);
    PumpMessages();
    SendMessageW(Watch, WM_NULL, 0, 0);
    g_ResendTray = NULL;
    GetMonitorInfoW(MonitorFromPoint(Origin, MONITOR_DEFAULTTOPRIMARY), &After);
    if (!EqualRect(&After.rcWork, &Before.rcWork))
    {
        if (!FindOtherHeight(Primary, FALSE, &Main, &Current, &Mode))
            skip("no taskbar at the bottom of a main display with another mode of the same width\n");
        else
            ChangeHeightAndBack(Primary, Main.szDevice, &Current, &Mode);
    }
    trace("%ld display changes sent while the taskbar set a work area\n", g_ResendCount);
    ok(g_WatchMaxDepth <= 1, "a display change sent while the taskbar handled one was handled inside it, %ld deep\n",
       g_WatchMaxDepth);
    GetMonitorInfoW(MonitorFromPoint(Origin, MONITOR_DEFAULTTOPRIMARY), &After);
    ok(EqualRect(&After.rcWork, &Before.rcWork), "the taskbar's display has the work area %s, it was %s\n",
       wine_dbgstr_rect(&After.rcWork), wine_dbgstr_rect(&Before.rcWork));
    if (!EqualRect(&After.rcWork, &Before.rcWork))
        SystemParametersInfoW(SPI_SETWORKAREA, 0, &Before.rcWork, SPIF_SENDCHANGE);
    DestroyWorkAreaWatch();
}

START_TEST(StartOnSecondaryTaskbar)
{
    HWND Primary = FindWindowW(L"Shell_TrayWnd", NULL), Secondary = NULL;
    DISPLAYCONFIG_PATH_INFO *Paths = NULL;
    DISPLAYCONFIG_MODE_INFO *Modes = NULL;
    UINT32 PathCount = 0, ModeCount = 0;
    BOOL Extended = FALSE, Arranged = FALSE;
    SIDE_LAYOUT Layout = { 0 };
    HWND Watch = NULL;
    DWORD ProcessId = 0;
    HWINEVENTHOOK Hook;
    HWND Menu;
    MONITORINFO Info = { sizeof(Info) };
    RECT TrayRect, MenuRect;
    LONG Result;

    pGetDisplayConfigBufferSizes = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDisplayConfigBufferSizes");
    pQueryDisplayConfig = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "QueryDisplayConfig");
    pSetDisplayConfig = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetDisplayConfig");
    if (!Primary || FindWindowW(L"StartMenu2", NULL) == NULL)
    {
        skip("no taskbar with the Start menu\n");
        return;
    }
    GetWindowThreadProcessId(Primary, &ProcessId);
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, WindowShown, ProcessId, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed with %lu\n", GetLastError());
    if (!Hook)
        return;

    if (TaskbarsOnAllDisplays() && GetSideLayout(&Layout))
    {
        Watch = CreateWorkAreaWatch();
        ok(Watch != NULL, "CreateWindowEx failed with %lu\n", GetLastError());
        Result = Watch != NULL ? ApplyAndWait(Primary, Layout.PathCount, Layout.Extended, Layout.ModeCount, Layout.ExtendedModes)
                               : ERROR_GEN_FAILURE;
        ok(Result == ERROR_SUCCESS, "putting a lower display beside the main one returned %ld\n", Result);
        Arranged = Result == ERROR_SUCCESS;
        if (!Arranged)
            goto Cleanup;
        ok(WaitForTaskbars(&Layout.SideRect, &Layout.SideRect, &Secondary),
           "the message loop ended before a secondary taskbar kept room at %s\n", wine_dbgstr_rect(&Layout.SideRect));
    }
    if (!Secondary)
        EnumWindows(FindFirstSecondaryTray, (LPARAM)&Secondary);
    if (!Secondary && CountDisplayAreas() > 1)
    {
        ok(PumpUntilShown(&g_SecondaryShown), "the message loop ended before a secondary taskbar showed\n");
        Secondary = g_SecondaryShown;
        if (!Secondary)
            goto Cleanup;
    }
    if (!Secondary)
    {
        if (!pGetDisplayConfigBufferSizes || !pQueryDisplayConfig || !pSetDisplayConfig ||
            !QueryPaths(QDC_ONLY_ACTIVE_PATHS, &Paths, &PathCount, &Modes, &ModeCount, 0))
        {
            skip("cannot read the display topology\n");
            goto Cleanup;
        }
        g_SecondaryShown = NULL;
        Result = ExtendToNextMonitor(Paths, PathCount, Modes, ModeCount);
        Extended = Result == ERROR_SUCCESS && CountDisplayAreas() > 1;
        if (!Extended)
        {
            skip("one display only (extending returned %ld)\n", Result);
            goto Cleanup;
        }
        ok(PumpUntilShown(&g_SecondaryShown), "the message loop ended before a secondary taskbar showed\n");
        Secondary = g_SecondaryShown;
        if (!Secondary)
            goto Cleanup;
    }

    SendMessageW(Secondary, TWM_OPENSTARTMENU_TEST, 0, 0);
    Menu = FindWindowW(L"StartMenu2", NULL);
    ok(Menu != NULL && IsWindowVisible(Menu), "Start pressed on a secondary taskbar showed no menu\n");
    if (Menu != NULL && IsWindowVisible(Menu))
    {
        GetWindowRect(Secondary, &TrayRect);
        GetWindowRect(Menu, &MenuRect);
        GetMonitorInfoW(MonitorFromWindow(Secondary, MONITOR_DEFAULTTONEAREST), &Info);
        ok(MonitorFromWindow(Menu, MONITOR_DEFAULTTONULL) == MonitorFromWindow(Secondary, MONITOR_DEFAULTTONULL),
           "Start opened from the taskbar at %s shows at %s\n", wine_dbgstr_rect(&TrayRect), wine_dbgstr_rect(&MenuRect));
        ok(MenuRect.left >= Info.rcMonitor.left && MenuRect.top >= Info.rcMonitor.top &&
           MenuRect.right <= Info.rcMonitor.right && MenuRect.bottom <= TrayRect.top,
           "Start opened from the taskbar at %s shows at %s, outside %s above the taskbar\n", wine_dbgstr_rect(&TrayRect),
           wine_dbgstr_rect(&MenuRect), wine_dbgstr_rect(&Info.rcMonitor));
        SendMessageW(Primary, TWM_OPENSTARTMENU_TEST, 0, 0);
    }

Cleanup:
    if (Arranged)
    {
        Result = ApplyAndWait(Primary, Layout.PathCount, Layout.Paths, Layout.ModeCount, Layout.Modes);
        ok(Result == ERROR_SUCCESS, "restoring the displays returned %ld\n", Result);
    }
    if (Watch != NULL)
        DestroyWorkAreaWatch();
    FreeSideLayout(&Layout);
    if (Extended)
    {
        Result = pSetDisplayConfig(PathCount, Paths, ModeCount, Modes, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
        ok(Result == ERROR_SUCCESS, "restoring the topology returned %ld\n", Result);
    }
    HeapFree(GetProcessHeap(), 0, Paths);
    HeapFree(GetProcessHeap(), 0, Modes);
    UnhookWinEvent(Hook);
}
