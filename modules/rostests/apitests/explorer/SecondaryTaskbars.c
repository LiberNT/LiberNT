/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that each secondary display keeps one taskbar across back-to-back display changes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>

#define SETTLE_WAIT_MS 3000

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

static BOOL
TraysSettled(ULONG Expected, TRAY_SCAN *Scan)
{
    DWORD Start = GetTickCount();

    do
    {
        ZeroMemory(Scan, sizeof(*Scan));
        EnumWindows(ScanTray, (LPARAM)Scan);
        if (Scan->Count == Expected && Scan->Misplaced == 0)
            return TRUE;
        Sleep(50);
    } while (GetTickCount() - Start < SETTLE_WAIT_MS);
    return FALSE;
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

    if (GetSystemMetrics(SM_CMONITORS) < 2 || !FindWindowW(L"Shell_TrayWnd", NULL))
    {
        skip("no taskbar on a desktop of several displays\n");
        return;
    }
    Expected = GetSystemMetrics(SM_CMONITORS) - 1;
    ZeroMemory(&Scan, sizeof(Scan));
    EnumWindows(ScanTray, (LPARAM)&Scan);
    if (Scan.Count == 0)
    {
        skip("taskbars are shown on the main display only\n");
        return;
    }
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
        return;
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
        return;
    }

    Mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    Original.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    Changed = ChangeDisplaySettingsExW(Device.DeviceName, &Mode, NULL, 0, NULL);
    Restored = ChangeDisplaySettingsExW(Device.DeviceName, &Original, NULL, 0, NULL);
    ok(Changed == DISP_CHANGE_SUCCESSFUL, "changing %ls returned %ld\n", Device.DeviceName, Changed);
    ok(Restored == DISP_CHANGE_SUCCESSFUL, "restoring %ls returned %ld\n", Device.DeviceName, Restored);
    ok(TraysSettled(Expected, &Scan), "after two display changes: %lu secondary taskbars (%lu misplaced, last at %s) for %lu secondary displays\n",
       Scan.Count, Scan.Misplaced, wine_dbgstr_rect(&Scan.Last), Expected);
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

START_TEST(StartOnSecondaryTaskbar)
{
    HWND Primary = FindWindowW(L"Shell_TrayWnd", NULL), Secondary = NULL;
    DISPLAYCONFIG_PATH_INFO *Paths = NULL;
    DISPLAYCONFIG_MODE_INFO *Modes = NULL;
    UINT32 PathCount = 0, ModeCount = 0;
    BOOL Extended = FALSE;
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

    EnumWindows(FindFirstSecondaryTray, (LPARAM)&Secondary);
    if (!Secondary && GetSystemMetrics(SM_CMONITORS) > 1)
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
        Extended = Result == ERROR_SUCCESS && GetSystemMetrics(SM_CMONITORS) > 1;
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
    if (Extended)
    {
        Result = pSetDisplayConfig(PathCount, Paths, ModeCount, Modes, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
        ok(Result == ERROR_SUCCESS, "restoring the topology returned %ld\n", Result);
    }
    HeapFree(GetProcessHeap(), 0, Paths);
    HeapFree(GetProcessHeap(), 0, Modes);
    UnhookWinEvent(Hook);
}
