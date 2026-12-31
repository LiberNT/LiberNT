/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A second display placed above, below or beside the main one, offset along their shared edge
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <winreg.h>

typedef struct _ARRANGE_SET
{
    DISPLAYCONFIG_PATH_INFO *Paths;
    DISPLAYCONFIG_MODE_INFO *Modes;
    UINT32 PathCount;
    UINT32 ModeCount;
    UINT32 MainMode;
    UINT32 SideMode;
    WCHAR MainName[CCHDEVICENAME];
    WCHAR SideName[CCHDEVICENAME];
    LONG MainWidth;
    LONG MainHeight;
    LONG SideWidth;
    LONG SideHeight;
} ARRANGE_SET;

static LONG (WINAPI *pGetDisplayConfigBufferSizes)(UINT32, UINT32 *, UINT32 *);
static LONG (WINAPI *pQueryDisplayConfig)(UINT32, UINT32 *, DISPLAYCONFIG_PATH_INFO *, UINT32 *,
                                          DISPLAYCONFIG_MODE_INFO *, DISPLAYCONFIG_TOPOLOGY_ID *);
static LONG (WINAPI *pDisplayConfigGetDeviceInfo)(DISPLAYCONFIG_DEVICE_INFO_HEADER *);
static LONG (WINAPI *pSetDisplayConfig)(UINT32, DISPLAYCONFIG_PATH_INFO *, UINT32, DISPLAYCONFIG_MODE_INFO *, UINT32);
static DPI_AWARENESS_CONTEXT (WINAPI *pSetThreadDpiAwarenessContext)(DPI_AWARENESS_CONTEXT);
static LONG DisplayChanges;

static LRESULT CALLBACK
CountDisplayChanges(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_DISPLAYCHANGE)
        DisplayChanges++;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void
PumpMessages(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

static BOOL
QueryPaths(UINT32 Flags, DISPLAYCONFIG_PATH_INFO **Paths, UINT32 *PathCount, DISPLAYCONFIG_MODE_INFO **Modes,
           UINT32 *ModeCount)
{
    LONG Result;

    *Paths = NULL;
    *Modes = NULL;
    Result = pGetDisplayConfigBufferSizes(Flags, PathCount, ModeCount);
    ok(Result == ERROR_SUCCESS, "GetDisplayConfigBufferSizes(%#x) returned %ld\n", Flags, Result);
    if (Result != ERROR_SUCCESS || *PathCount == 0 || *ModeCount == 0)
        return FALSE;
    *Paths = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (*PathCount + 1) * sizeof(**Paths));
    *Modes = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (*ModeCount + 1) * sizeof(**Modes));
    Result = (*Paths == NULL || *Modes == NULL) ? ERROR_NOT_ENOUGH_MEMORY :
             pQueryDisplayConfig(Flags, PathCount, *Paths, ModeCount, *Modes, NULL);
    ok(Result == ERROR_SUCCESS, "QueryDisplayConfig(%#x) returned %ld\n", Flags, Result);
    if (Result == ERROR_SUCCESS)
        return TRUE;
    HeapFree(GetProcessHeap(), 0, *Paths);
    HeapFree(GetProcessHeap(), 0, *Modes);
    *Paths = NULL;
    *Modes = NULL;
    return FALSE;
}

static void
FreePaths(DISPLAYCONFIG_PATH_INFO *Paths, DISPLAYCONFIG_MODE_INFO *Modes)
{
    HeapFree(GetProcessHeap(), 0, Paths);
    HeapFree(GetProcessHeap(), 0, Modes);
}

static BOOL
SameLuid(LUID A, LUID B)
{
    return A.LowPart == B.LowPart && A.HighPart == B.HighPart;
}

static BOOL
SourceName(const DISPLAYCONFIG_PATH_INFO *Path, WCHAR *Name)
{
    DISPLAYCONFIG_SOURCE_DEVICE_NAME Source;

    ZeroMemory(&Source, sizeof(Source));
    Source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
    Source.header.size = sizeof(Source);
    Source.header.adapterId = Path->sourceInfo.adapterId;
    Source.header.id = Path->sourceInfo.id;
    if (pDisplayConfigGetDeviceInfo(&Source.header) != ERROR_SUCCESS)
        return FALSE;
    lstrcpynW(Name, Source.viewGdiDeviceName, CCHDEVICENAME);
    return TRUE;
}

static DWORD
DeviceState(PCWSTR Name)
{
    DISPLAY_DEVICEW Device;
    DWORD Index;

    for (Index = 0;; Index++)
    {
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            return 0;
        if (!lstrcmpiW(Device.DeviceName, Name))
            return Device.StateFlags;
    }
}

static BOOL
SameSource(const DISPLAYCONFIG_SOURCE_MODE *A, const DISPLAYCONFIG_SOURCE_MODE *B)
{
    return A->position.x == B->position.x && A->position.y == B->position.y && A->width == B->width &&
           A->height == B->height;
}

static BOOL
NamePath(ARRANGE_SET *Set, UINT32 Mode, WCHAR *Name)
{
    UINT32 Path;

    for (Path = 0; Path < Set->PathCount; Path++)
    {
        if ((Set->Paths[Path].flags & DISPLAYCONFIG_PATH_ACTIVE) && Set->Paths[Path].sourceInfo.modeInfoIdx == Mode)
            return SourceName(&Set->Paths[Path], Name);
    }
    return FALSE;
}

static BOOL
ExtendToFreeTarget(ARRANGE_SET *Set)
{
    DISPLAYCONFIG_PATH_INFO *All;
    DISPLAYCONFIG_MODE_INFO *AllModes;
    UINT32 AllCount, AllModeCount, Path, Other, Chosen = MAXUINT32;
    DISPLAYCONFIG_MODE_INFO *Mode;
    LONG Result;

    if (!QueryPaths(QDC_ALL_PATHS, &All, &AllCount, &AllModes, &AllModeCount))
        return FALSE;
    for (Path = 0; Path < AllCount && Chosen == MAXUINT32; Path++)
    {
        BOOL Busy = (All[Path].flags & DISPLAYCONFIG_PATH_ACTIVE) || !All[Path].targetInfo.targetAvailable;

        for (Other = 0; Other < Set->PathCount && !Busy; Other++)
        {
            Busy = (SameLuid(Set->Paths[Other].sourceInfo.adapterId, All[Path].sourceInfo.adapterId) &&
                    Set->Paths[Other].sourceInfo.id == All[Path].sourceInfo.id) ||
                   (SameLuid(Set->Paths[Other].targetInfo.adapterId, All[Path].targetInfo.adapterId) &&
                    Set->Paths[Other].targetInfo.id == All[Path].targetInfo.id);
        }
        if (!Busy)
            Chosen = Path;
    }
    if (Chosen == MAXUINT32)
    {
        FreePaths(All, AllModes);
        return FALSE;
    }
    Set->Paths[Set->PathCount] = All[Chosen];
    Set->Paths[Set->PathCount].flags |= DISPLAYCONFIG_PATH_ACTIVE;
    Set->Paths[Set->PathCount].sourceInfo.modeInfoIdx = Set->ModeCount;
    Set->Paths[Set->PathCount].targetInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
    Mode = &Set->Modes[Set->ModeCount];
    Mode->infoType = DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE;
    Mode->id = All[Chosen].sourceInfo.id;
    Mode->adapterId = All[Chosen].sourceInfo.adapterId;
    Mode->sourceMode.width = 1024;
    Mode->sourceMode.height = 768;
    Mode->sourceMode.pixelFormat = DISPLAYCONFIG_PIXELFORMAT_32BPP;
    Mode->sourceMode.position.x = (LONG)Set->Modes[Set->MainMode].sourceMode.width;
    Mode->sourceMode.position.y = 0;
    Set->SideMode = Set->ModeCount;
    Set->PathCount++;
    Set->ModeCount++;
    FreePaths(All, AllModes);
    Result = pSetDisplayConfig(Set->PathCount, Set->Paths, Set->ModeCount, Set->Modes,
                               SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
    ok(Result == ERROR_SUCCESS, "extending the desktop to a second display returned %ld\n", Result);
    return Result == ERROR_SUCCESS;
}

static BOOL
BuildSet(ARRANGE_SET *Set)
{
    UINT32 Mode, Sources = 0;

    ZeroMemory(Set, sizeof(*Set));
    Set->MainMode = MAXUINT32;
    Set->SideMode = MAXUINT32;
    if (!QueryPaths(QDC_ONLY_ACTIVE_PATHS, &Set->Paths, &Set->PathCount, &Set->Modes, &Set->ModeCount))
        return FALSE;
    for (Mode = 0; Mode < Set->ModeCount; Mode++)
    {
        WCHAR Name[CCHDEVICENAME];

        if (Set->Modes[Mode].infoType != DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE)
            continue;
        Sources++;
        if (Set->MainMode == MAXUINT32 && NamePath(Set, Mode, Name) && (DeviceState(Name) & DISPLAY_DEVICE_PRIMARY_DEVICE))
            Set->MainMode = Mode;
        else if (Set->SideMode == MAXUINT32)
            Set->SideMode = Mode;
    }
    if (Set->MainMode == MAXUINT32 || Sources > 2)
    {
        skip("%u displays on the desktop, the test arranges two\n", Sources);
        return FALSE;
    }
    if (Set->SideMode != MAXUINT32 &&
        SameSource(&Set->Modes[Set->SideMode].sourceMode, &Set->Modes[Set->MainMode].sourceMode))
    {
        LONG Result;

        Set->Modes[Set->SideMode].sourceMode.position.x = (LONG)Set->Modes[Set->MainMode].sourceMode.width;
        Result = pSetDisplayConfig(Set->PathCount, Set->Paths, Set->ModeCount, Set->Modes,
                                   SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
        ok(Result == ERROR_SUCCESS, "extending two duplicated displays returned %ld\n", Result);
        if (Result != ERROR_SUCCESS)
            return FALSE;
    }
    if (Set->SideMode == MAXUINT32 && !ExtendToFreeTarget(Set))
    {
        skip("no second display to arrange, or the displays are duplicated: choose Extend first\n");
        return FALSE;
    }
    if (!NamePath(Set, Set->MainMode, Set->MainName) || !NamePath(Set, Set->SideMode, Set->SideName))
    {
        skip("the displays have no names\n");
        return FALSE;
    }
    Set->MainWidth = (LONG)Set->Modes[Set->MainMode].sourceMode.width;
    Set->MainHeight = (LONG)Set->Modes[Set->MainMode].sourceMode.height;
    Set->SideWidth = (LONG)Set->Modes[Set->SideMode].sourceMode.width;
    Set->SideHeight = (LONG)Set->Modes[Set->SideMode].sourceMode.height;
    trace("main display %ls %ldx%ld, other display %ls %ldx%ld\n", Set->MainName, Set->MainWidth, Set->MainHeight,
          Set->SideName, Set->SideWidth, Set->SideHeight);
    return TRUE;
}

static HMONITOR
TestPlaced(PCSTR Name, PCWSTR Device, const RECT *Expected, BOOL Primary)
{
    MONITORINFOEXW Info;
    DEVMODEW Mode;
    POINT Center;
    HMONITOR Monitor;
    DWORD State;

    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    ok(EnumDisplaySettingsExW(Device, ENUM_CURRENT_SETTINGS, &Mode, 0), "%s: %ls has no current mode\n", Name, Device);
    ok(Mode.dmPosition.x == Expected->left && Mode.dmPosition.y == Expected->top &&
       (LONG)Mode.dmPelsWidth == Expected->right - Expected->left &&
       (LONG)Mode.dmPelsHeight == Expected->bottom - Expected->top,
       "%s: %ls is %lux%lu at (%ld,%ld), expected %s\n", Name, Device, Mode.dmPelsWidth, Mode.dmPelsHeight,
       Mode.dmPosition.x, Mode.dmPosition.y, wine_dbgstr_rect(Expected));

    Center.x = (Expected->left + Expected->right) / 2;
    Center.y = (Expected->top + Expected->bottom) / 2;
    Monitor = MonitorFromPoint(Center, MONITOR_DEFAULTTONULL);
    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    ok(Monitor != NULL && GetMonitorInfoW(Monitor, (MONITORINFO *)&Info), "%s: no monitor at (%ld,%ld)\n", Name,
       Center.x, Center.y);
    ok(!lstrcmpiW(Info.szDevice, Device) && EqualRect(&Info.rcMonitor, Expected),
       "%s: the monitor at (%ld,%ld) is %ls at %s, expected %ls at %s\n", Name, Center.x, Center.y, Info.szDevice,
       wine_dbgstr_rect(&Info.rcMonitor), Device, wine_dbgstr_rect(Expected));
    ok(Info.rcWork.left >= Info.rcMonitor.left && Info.rcWork.top >= Info.rcMonitor.top &&
       Info.rcWork.right <= Info.rcMonitor.right && Info.rcWork.bottom <= Info.rcMonitor.bottom &&
       Info.rcWork.right > Info.rcWork.left && Info.rcWork.bottom > Info.rcWork.top,
       "%s: %ls has the work area %s on the monitor %s\n", Name, Device, wine_dbgstr_rect(&Info.rcWork),
       wine_dbgstr_rect(&Info.rcMonitor));
    ok(((Info.dwFlags & MONITORINFOF_PRIMARY) != 0) == Primary, "%s: the monitor of %ls has flags 0x%lx\n", Name, Device,
       Info.dwFlags);
    State = DeviceState(Device);
    ok(((State & DISPLAY_DEVICE_PRIMARY_DEVICE) != 0) == Primary, "%s: %ls has the state 0x%lx\n", Name, Device, State);
    return Monitor;
}

static void
TestCursorAt(PCSTR Name, LONG x, LONG y, HMONITOR Monitor)
{
    POINT Cursor = { -1, -1 }, Point = { x, y };

    ok(SetCursorPos(x, y), "%s: SetCursorPos(%ld,%ld) failed with %lu\n", Name, x, y, GetLastError());
    ok(GetCursorPos(&Cursor) && Cursor.x == x && Cursor.y == y, "%s: the pointer sent to (%ld,%ld) is at (%ld,%ld)\n",
       Name, x, y, Cursor.x, Cursor.y);
    ok(MonitorFromPoint(Point, MONITOR_DEFAULTTONULL) == Monitor, "%s: (%ld,%ld) is not on its display\n", Name, x, y);
}

static void
TestCrossing(PCSTR Name, const RECT *Main, HMONITOR MainMonitor, const RECT *Side, HMONITOR SideMonitor)
{
    LONG Middle;

    if (Side->right == Main->left || Side->left == Main->right)
    {
        Middle = (max(Main->top, Side->top) + min(Main->bottom, Side->bottom)) / 2;
        TestCursorAt(Name, Side->right == Main->left ? Main->left : Main->right - 1, Middle, MainMonitor);
        TestCursorAt(Name, Side->right == Main->left ? Side->right - 1 : Side->left, Middle, SideMonitor);
        return;
    }
    ok(Side->bottom == Main->top || Side->top == Main->bottom, "%s: the displays %s and %s share no edge\n", Name,
       wine_dbgstr_rect(Main), wine_dbgstr_rect(Side));
    Middle = (max(Main->left, Side->left) + min(Main->right, Side->right)) / 2;
    TestCursorAt(Name, Middle, Side->bottom == Main->top ? Main->top : Main->bottom - 1, MainMonitor);
    TestCursorAt(Name, Middle, Side->bottom == Main->top ? Side->bottom - 1 : Side->top, SideMonitor);
}

static void
TestEmptyCorner(PCSTR Name, const RECT *Virtual)
{
    POINT Corners[4], Before = { 0, 0 }, Cursor = { 0, 0 }, Expected;
    MONITORINFO Info;
    ULONG Index;

    Corners[0].x = Virtual->left + 8;
    Corners[0].y = Virtual->top + 8;
    Corners[1].x = Virtual->right - 9;
    Corners[1].y = Virtual->top + 8;
    Corners[2].x = Virtual->left + 8;
    Corners[2].y = Virtual->bottom - 9;
    Corners[3].x = Virtual->right - 9;
    Corners[3].y = Virtual->bottom - 9;
    for (Index = 0; Index < ARRAYSIZE(Corners); Index++)
    {
        if (MonitorFromPoint(Corners[Index], MONITOR_DEFAULTTONULL) != NULL)
            continue;
        ZeroMemory(&Info, sizeof(Info));
        Info.cbSize = sizeof(Info);
        ok(GetCursorPos(&Before) && GetMonitorInfoW(MonitorFromPoint(Before, MONITOR_DEFAULTTONULL), &Info),
           "%s: the pointer at (%ld,%ld) is on no display\n", Name, Before.x, Before.y);
        Expected.x = min(max(Corners[Index].x, Info.rcMonitor.left), Info.rcMonitor.right - 1);
        Expected.y = min(max(Corners[Index].y, Info.rcMonitor.top), Info.rcMonitor.bottom - 1);
        SetCursorPos(Corners[Index].x, Corners[Index].y);
        ok(GetCursorPos(&Cursor), "%s: GetCursorPos failed with %lu\n", Name, GetLastError());
        ok(Cursor.x == Expected.x && Cursor.y == Expected.y,
           "%s: the pointer sent from (%ld,%ld) to (%ld,%ld), on no display, is at (%ld,%ld), expected (%ld,%ld) on its display %s\n",
           Name, Before.x, Before.y, Corners[Index].x, Corners[Index].y, Cursor.x, Cursor.y, Expected.x, Expected.y,
           wine_dbgstr_rect(&Info.rcMonitor));
        return;
    }
}

/* Absolute input over the whole desktop starts at its top left corner, which a display left of or above the main one moves */
static void
TestAbsoluteInput(PCSTR Name, const RECT *Virtual, const RECT *Display)
{
    LONG x = (Display->left + Display->right) / 2, y = (Display->top + Display->bottom) / 2;
    POINT Cursor = { -1, -1 };
    INPUT Input;

    ZeroMemory(&Input, sizeof(Input));
    Input.type = INPUT_MOUSE;
    Input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    Input.mi.dx = MulDiv(x - Virtual->left, 65535, Virtual->right - Virtual->left - 1);
    Input.mi.dy = MulDiv(y - Virtual->top, 65535, Virtual->bottom - Virtual->top - 1);
    ok(SendInput(1, &Input, sizeof(Input)) == 1, "%s: SendInput failed with %lu\n", Name, GetLastError());
    ok(GetCursorPos(&Cursor) && abs(Cursor.x - x) <= 1 && abs(Cursor.y - y) <= 1,
       "%s: absolute input for (%ld,%ld) put the pointer at (%ld,%ld)\n", Name, x, y, Cursor.x, Cursor.y);
}

static void
TestClick(PCSTR Name, const RECT *Display)
{
    POINT Cursor = { -1, -1 };
    HWND Window;
    MSG Msg;
    BOOL Received = FALSE;

    Window = CreateWindowExW(WS_EX_TOPMOST, L"STATIC", NULL, WS_POPUP | WS_VISIBLE | SS_NOTIFY, Display->left + 100,
                             Display->top + 100, 200, 200, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "%s: no window\n", Name);
    if (Window == NULL)
        return;
    SetForegroundWindow(Window);
    PumpMessages();
    ok(SetCursorPos(Display->left + 150, Display->top + 160), "%s: SetCursorPos failed with %lu\n", Name, GetLastError());
    ok(GetCursorPos(&Cursor) && WindowFromPoint(Cursor) == Window,
       "%s: the pointer sent to (%ld,%ld) is at (%ld,%ld), off the window to click\n", Name, Display->left + 150,
       Display->top + 160, Cursor.x, Cursor.y);
    if (WindowFromPoint(Cursor) != Window)
    {
        DestroyWindow(Window);
        PumpMessages();
        return;
    }
    mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
    mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
    while (!Received && GetMessageW(&Msg, NULL, 0, 0))
    {
        if (Msg.hwnd == Window && Msg.message == WM_LBUTTONDOWN)
        {
            Received = TRUE;
            ok((SHORT)LOWORD(Msg.lParam) == 50 && (SHORT)HIWORD(Msg.lParam) == 60,
               "%s: a click at (%ld,%ld) reached the window at client (%d,%d), expected (50,60)\n", Name,
               Display->left + 150, Display->top + 160, (SHORT)LOWORD(Msg.lParam), (SHORT)HIWORD(Msg.lParam));
        }
        DispatchMessageW(&Msg);
    }
    DestroyWindow(Window);
    PumpMessages();
}

static void
TestMaximize(PCSTR Name, const RECT *Display, HMONITOR Monitor)
{
    MONITORINFO Info;
    RECT Window;
    HWND Wnd;

    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    if (!GetMonitorInfoW(Monitor, &Info))
        return;
    Wnd = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW, Display->left + 100, Display->top + 100, 300, 200,
                          NULL, NULL, NULL, NULL);
    ok(Wnd != NULL, "%s: CreateWindowEx failed with %lu\n", Name, GetLastError());
    if (Wnd == NULL)
        return;
    ShowWindow(Wnd, SW_SHOWMAXIMIZED);
    GetWindowRect(Wnd, &Window);
    ok(MonitorFromWindow(Wnd, MONITOR_DEFAULTTONULL) == Monitor, "%s: the window maximized to %s, off its display %s\n",
       Name, wine_dbgstr_rect(&Window), wine_dbgstr_rect(Display));
    ok(Window.left <= Info.rcWork.left && Window.right >= Info.rcWork.right && Window.left > Info.rcWork.left - 20 &&
       Window.right < Info.rcWork.right + 20 && Window.bottom >= Info.rcWork.bottom &&
       Window.bottom < Info.rcWork.bottom + 20, "%s: maximized to %s, the work area is %s\n", Name,
       wine_dbgstr_rect(&Window), wine_dbgstr_rect(&Info.rcWork));
    DestroyWindow(Wnd);
    PumpMessages();
}

static LONG
ApplyCounted(ARRANGE_SET *Set)
{
    HWND Counter;
    LONG Result;

    Counter = CreateWindowExW(0, L"MonitorArrangeCounter", NULL, WS_POPUP, 0, 0, 1, 1, NULL, NULL,
                              GetModuleHandleW(NULL), NULL);
    ok(Counter != NULL, "no window to count display changes\n");
    PumpMessages();
    DisplayChanges = 0;
    Result = pSetDisplayConfig(Set->PathCount, Set->Paths, Set->ModeCount, Set->Modes,
                               SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
    PumpMessages();
    if (Counter != NULL)
        DestroyWindow(Counter);
    return Result;
}

static void
TestArrangement(ARRANGE_SET *Set, PCSTR Name, LONG MainX, LONG MainY, LONG SideX, LONG SideY)
{
    RECT Main, Side, Virtual;
    HMONITOR MainMonitor, SideMonitor;
    LONG Result;

    Set->Modes[Set->MainMode].sourceMode.position.x = MainX;
    Set->Modes[Set->MainMode].sourceMode.position.y = MainY;
    Set->Modes[Set->SideMode].sourceMode.position.x = SideX;
    Set->Modes[Set->SideMode].sourceMode.position.y = SideY;
    SetRect(&Main, MainX, MainY, MainX + Set->MainWidth, MainY + Set->MainHeight);
    SetRect(&Side, SideX, SideY, SideX + Set->SideWidth, SideY + Set->SideHeight);

    Result = ApplyCounted(Set);
    ok(Result == ERROR_SUCCESS, "%s: SetDisplayConfig returned %ld\n", Name, Result);
    if (Result != ERROR_SUCCESS)
        return;
    ok(DisplayChanges == 1, "%s: %ld WM_DISPLAYCHANGE for one SetDisplayConfig\n", Name, DisplayChanges);

    MainMonitor = TestPlaced(Name, Set->MainName, &Main, MainX == 0 && MainY == 0);
    SideMonitor = TestPlaced(Name, Set->SideName, &Side, SideX == 0 && SideY == 0);
    UnionRect(&Virtual, &Main, &Side);
    ok(GetSystemMetrics(SM_XVIRTUALSCREEN) == Virtual.left && GetSystemMetrics(SM_YVIRTUALSCREEN) == Virtual.top &&
       GetSystemMetrics(SM_CXVIRTUALSCREEN) == Virtual.right - Virtual.left &&
       GetSystemMetrics(SM_CYVIRTUALSCREEN) == Virtual.bottom - Virtual.top,
       "%s: the virtual screen is %dx%d at (%d,%d), expected %s\n", Name, GetSystemMetrics(SM_CXVIRTUALSCREEN),
       GetSystemMetrics(SM_CYVIRTUALSCREEN), GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN),
       wine_dbgstr_rect(&Virtual));
    ok(GetSystemMetrics(SM_CMONITORS) == 2, "%s: %d monitors\n", Name, GetSystemMetrics(SM_CMONITORS));
    if (MainMonitor == NULL || SideMonitor == NULL)
        return;

    TestCrossing(Name, &Main, MainMonitor, &Side, SideMonitor);
    TestEmptyCorner(Name, &Virtual);
    TestAbsoluteInput(Name, &Virtual, &Main);
    TestAbsoluteInput(Name, &Virtual, &Side);
    TestClick(Name, SideX == 0 && SideY == 0 ? &Main : &Side);
    TestMaximize(Name, SideX == 0 && SideY == 0 ? &Main : &Side, SideX == 0 && SideY == 0 ? MainMonitor : SideMonitor);
}

static HWND
CreateOnDisplay(const RECT *Display, LONG Offset, INT Show)
{
    HWND Wnd = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW, Display->left + Offset, Display->top + Offset, 300, 200,
                               NULL, NULL, NULL, NULL);

    if (Wnd != NULL)
        ShowWindow(Wnd, Show);
    return Wnd;
}

static RECT
RestoreRect(HWND Wnd)
{
    WINDOWPLACEMENT Placement;
    RECT Empty = { 0 };

    Placement.length = sizeof(Placement);
    return GetWindowPlacement(Wnd, &Placement) ? Placement.rcNormalPosition : Empty;
}

static void
TestWindowsFollow(ARRANGE_SET *Set)
{
    HWND Normal, Maximized, Minimized, Placed;
    RECT Side, Moved, Window, Expected, MaximizedRestore, MinimizedBefore;
    WINDOWPLACEMENT Placement;
    HMONITOR SideMonitor, Nearest;
    static const POINT Origin = { 0, 0 };
    LONG Result;

    Set->Modes[Set->MainMode].sourceMode.position.x = 0;
    Set->Modes[Set->MainMode].sourceMode.position.y = 0;
    Set->Modes[Set->SideMode].sourceMode.position.x = Set->MainWidth;
    Set->Modes[Set->SideMode].sourceMode.position.y = 0;
    Result = ApplyCounted(Set);
    ok(Result == ERROR_SUCCESS, "windows follow: placing the other display right of the main one returned %ld\n", Result);
    if (Result != ERROR_SUCCESS)
        return;
    SetRect(&Side, Set->MainWidth, 0, Set->MainWidth + Set->SideWidth, Set->SideHeight);
    SetRect(&Moved, 0, Set->MainHeight, Set->SideWidth, Set->MainHeight + Set->SideHeight);
    Normal = CreateOnDisplay(&Side, 100, SW_SHOWNORMAL);
    Maximized = CreateOnDisplay(&Side, 120, SW_SHOWMAXIMIZED);
    Minimized = CreateOnDisplay(&Side, 140, SW_SHOWMINIMIZED);
    Placed = CreateOnDisplay(&Side, 140, SW_SHOWMINIMIZED);
    ok(Normal != NULL && Maximized != NULL && Minimized != NULL && Placed != NULL, "windows follow: CreateWindowEx failed with %lu\n",
       GetLastError());
    if (Normal == NULL || Maximized == NULL || Minimized == NULL || Placed == NULL)
        goto Cleanup;
    PumpMessages();
    GetWindowRect(Normal, &Expected);
    OffsetRect(&Expected, Moved.left - Side.left, Moved.top - Side.top);
    MaximizedRestore = RestoreRect(Maximized);
    OffsetRect(&MaximizedRestore, Moved.left - Side.left, Moved.top - Side.top);
    MinimizedBefore = RestoreRect(Minimized);

    Set->Modes[Set->SideMode].sourceMode.position.x = Moved.left;
    Set->Modes[Set->SideMode].sourceMode.position.y = Moved.top;
    Result = ApplyCounted(Set);
    ok(Result == ERROR_SUCCESS, "windows follow: placing the other display below the main one returned %ld\n", Result);
    if (Result != ERROR_SUCCESS)
        goto Cleanup;
    SideMonitor = MonitorFromRect(&Moved, MONITOR_DEFAULTTONULL);
    ok(SideMonitor != NULL, "windows follow: no monitor at %s\n", wine_dbgstr_rect(&Moved));

    GetWindowRect(Normal, &Window);
    ok(EqualRect(&Window, &Expected), "windows follow: a window of the display that moved from %s to %s is at %s, expected %s\n",
       wine_dbgstr_rect(&Side), wine_dbgstr_rect(&Moved), wine_dbgstr_rect(&Window), wine_dbgstr_rect(&Expected));
    GetWindowRect(Maximized, &Window);
    ok(IsZoomed(Maximized) && MonitorFromWindow(Maximized, MONITOR_DEFAULTTONULL) == SideMonitor,
       "windows follow: a maximized window of the display that moved to %s is at %s\n", wine_dbgstr_rect(&Moved),
       wine_dbgstr_rect(&Window));
    Window = RestoreRect(Maximized);
    ok(EqualRect(&Window, &MaximizedRestore), "windows follow: the maximized window restores to %s, expected %s\n",
       wine_dbgstr_rect(&Window), wine_dbgstr_rect(&MaximizedRestore));
    Window = RestoreRect(Minimized);
    ok(IsIconic(Minimized) && EqualRect(&Window, &MinimizedBefore),
       "windows follow: the minimized window has the normal position %s, expected %s\n", wine_dbgstr_rect(&Window),
       wine_dbgstr_rect(&MinimizedBefore));
    Nearest = MonitorFromWindow(Minimized, MONITOR_DEFAULTTONULL);
    ok(Nearest == NULL, "windows follow: the minimized window at %s is on monitor %p\n", wine_dbgstr_rect(&Window), Nearest);
    Nearest = MonitorFromWindow(Minimized, MONITOR_DEFAULTTONEAREST);
    ok(Nearest == MonitorFromPoint(Origin, MONITOR_DEFAULTTOPRIMARY), "windows follow: monitor %p is nearest to the minimized window\n",
       Nearest);
    Expected = MinimizedBefore;
    OffsetRect(&Expected, Moved.left - Side.left, Moved.top - Side.top);
    ShowWindow(Minimized, SW_RESTORE);
    GetWindowRect(Minimized, &Window);
    ok(EqualRect(&Window, &Expected), "windows follow: the minimized window restored to %s, expected %s\n",
       wine_dbgstr_rect(&Window), wine_dbgstr_rect(&Expected));
    Window = RestoreRect(Minimized);
    ok(EqualRect(&Window, &Expected), "windows follow: the restored window has the normal position %s, expected %s\n",
       wine_dbgstr_rect(&Window), wine_dbgstr_rect(&Expected));
    GetWindowRect(Minimized, &Window);
    ok(MonitorFromWindow(Minimized, MONITOR_DEFAULTTONULL) == SideMonitor,
       "windows follow: the minimized window restored to %s, off the display at %s\n", wine_dbgstr_rect(&Window),
       wine_dbgstr_rect(&Moved));

    Placement.length = sizeof(Placement);
    ok(GetWindowPlacement(Placed, &Placement), "windows follow: GetWindowPlacement failed with %lu\n", GetLastError());
    Expected = Placement.rcNormalPosition;
    OffsetRect(&Expected, min(Moved.right - Expected.right, 0), Moved.top);
    Placement.showCmd = SW_SHOWMINIMIZED;
    ok(SetWindowPlacement(Placed, &Placement), "windows follow: SetWindowPlacement failed with %lu\n", GetLastError());
    Window = RestoreRect(Placed);
    ok(IsIconic(Placed) && EqualRect(&Window, &Expected),
       "windows follow: the window placed at its old position while minimized is at %s, expected %s\n", wine_dbgstr_rect(&Window),
       wine_dbgstr_rect(&Expected));
    ShowWindow(Placed, SW_RESTORE);
    GetWindowRect(Placed, &Window);
    ok(EqualRect(&Window, &Expected), "windows follow: the placed window restored to %s, expected %s\n", wine_dbgstr_rect(&Window),
       wine_dbgstr_rect(&Expected));

Cleanup:
    if (Placed != NULL)
        DestroyWindow(Placed);
    if (Normal != NULL)
        DestroyWindow(Normal);
    if (Maximized != NULL)
        DestroyWindow(Maximized);
    if (Minimized != NULL)
        DestroyWindow(Minimized);
    PumpMessages();
}

static BOOL
PlaceDisplays(ARRANGE_SET *Set, PCSTR Name, LONG MainX, LONG SideX)
{
    RECT Main, Side;
    HMONITOR MainMonitor, SideMonitor;
    LONG Result;
    INT Left, Top;

    Set->Modes[Set->MainMode].sourceMode.position.x = MainX;
    Set->Modes[Set->MainMode].sourceMode.position.y = 0;
    Set->Modes[Set->SideMode].sourceMode.position.x = SideX;
    Set->Modes[Set->SideMode].sourceMode.position.y = 0;
    Result = ApplyCounted(Set);
    ok(Result == ERROR_SUCCESS, "%s: placing the displays at %ld and %ld returned %ld\n", Name, MainX, SideX, Result);
    if (Result != ERROR_SUCCESS)
        return FALSE;

    SetRect(&Main, MainX, 0, MainX + Set->MainWidth, Set->MainHeight);
    SetRect(&Side, SideX, 0, SideX + Set->SideWidth, Set->SideHeight);
    MainMonitor = TestPlaced(Name, Set->MainName, &Main, MainX == 0);
    SideMonitor = TestPlaced(Name, Set->SideName, &Side, SideX == 0);
    Left = GetSystemMetrics(SM_XVIRTUALSCREEN);
    Top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    ok(Left == min(MainX, SideX) && Top == 0, "%s: the virtual screen starts at (%d,%d), expected (%ld,0)\n", Name, Left, Top,
       min(MainX, SideX));
    return MainMonitor != NULL && SideMonitor != NULL && Left == min(MainX, SideX) && Top == 0;
}

static void
ExpectWindowAt(PCSTR Name, PCSTR Which, HWND Wnd, const RECT *Start, LONG Shift)
{
    RECT Expected = *Start, Window = { 0 };
    BOOL Known;

    OffsetRect(&Expected, Shift, 0);
    Known = GetWindowRect(Wnd, &Window);
    ok(Known, "%s: GetWindowRect of the window of the %s display failed with %lu\n", Name, Which, GetLastError());
    if (Known)
        ok(EqualRect(&Window, &Expected), "%s: the window of the %s display is at %s, expected %s\n", Name, Which,
           wine_dbgstr_rect(&Window), wine_dbgstr_rect(&Expected));
}

/* A child window keeps its place in its parent, wherever the parent goes */
static void
ExpectChildInPlace(PCSTR Name, PCSTR Which, HWND Child)
{
    RECT Window = { 0 };
    BOOL Known;

    Known = GetWindowRect(Child, &Window);
    ok(Known, "%s: GetWindowRect of the child on the %s display failed with %lu\n", Name, Which, GetLastError());
    if (!Known)
        return;
    MapWindowPoints(NULL, GetParent(Child), (POINT *)&Window, 2);
    ok(Window.left == 20 && Window.top == 30 && Window.right == 100 && Window.bottom == 70,
       "%s: the child on the %s display is at %s in its parent, expected (20,30)-(100,70)\n", Name, Which,
       wine_dbgstr_rect(&Window));
}

/* The virtual screen starts at another point after each of these changes */
static void
TestWindowsFollowOrigin(ARRANGE_SET *Set)
{
    HWND OnMain = NULL, OnSide = NULL, MainChild, SideChild;
    RECT Main, Side, MainStart, SideStart;
    BOOL Known;

    if (!PlaceDisplays(Set, "origin, right", 0, Set->MainWidth))
        return;
    SetRect(&Main, 0, 0, Set->MainWidth, Set->MainHeight);
    SetRect(&Side, Set->MainWidth, 0, Set->MainWidth + Set->SideWidth, Set->SideHeight);
    OnMain = CreateOnDisplay(&Main, 100, SW_SHOWNORMAL);
    OnSide = CreateOnDisplay(&Side, 100, SW_SHOWNORMAL);
    ok(OnMain != NULL && OnSide != NULL, "origin: CreateWindowEx failed with %lu\n", GetLastError());
    if (OnMain == NULL || OnSide == NULL)
        goto Cleanup;
    MainChild = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE, 20, 30, 80, 40, OnMain, NULL, NULL, NULL);
    SideChild = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE, 20, 30, 80, 40, OnSide, NULL, NULL, NULL);
    ok(MainChild != NULL && SideChild != NULL, "origin: creating the child windows failed with %lu\n", GetLastError());
    if (MainChild == NULL || SideChild == NULL)
        goto Cleanup;
    PumpMessages();
    Known = GetWindowRect(OnMain, &MainStart) && GetWindowRect(OnSide, &SideStart);
    ok(Known, "origin: GetWindowRect failed with %lu\n", GetLastError());
    if (!Known)
        goto Cleanup;

    if (!PlaceDisplays(Set, "origin, left", 0, -Set->SideWidth))
        goto Cleanup;
    ExpectWindowAt("origin, left", "main", OnMain, &MainStart, 0);
    ExpectWindowAt("origin, left", "other", OnSide, &SideStart, -Set->SideWidth - Set->MainWidth);
    ExpectChildInPlace("origin, left", "main", MainChild);
    ExpectChildInPlace("origin, left", "other", SideChild);

    if (!PlaceDisplays(Set, "origin, other display main", -Set->MainWidth, 0))
        goto Cleanup;
    ExpectWindowAt("origin, other display main", "first", OnMain, &MainStart, -Set->MainWidth);
    ExpectWindowAt("origin, other display main", "main", OnSide, &SideStart, -Set->MainWidth);
    ExpectChildInPlace("origin, other display main", "first", MainChild);
    ExpectChildInPlace("origin, other display main", "main", SideChild);

    if (!PlaceDisplays(Set, "origin, back", 0, Set->MainWidth))
        goto Cleanup;
    ExpectWindowAt("origin, back", "main", OnMain, &MainStart, 0);
    ExpectWindowAt("origin, back", "other", OnSide, &SideStart, 0);
    ExpectChildInPlace("origin, back", "main", MainChild);
    ExpectChildInPlace("origin, back", "other", SideChild);

Cleanup:
    if (OnMain != NULL)
        DestroyWindow(OnMain);
    if (OnSide != NULL)
        DestroyWindow(OnSide);
    PumpMessages();
}

static void
TestClosedLayout(ARRANGE_SET *Set, PCSTR Name, LONG SideX, LONG SideY, LONG ClosedX, LONG ClosedY)
{
    RECT Main, Side;
    LONG Result;

    Set->Modes[Set->MainMode].sourceMode.position.x = 0;
    Set->Modes[Set->MainMode].sourceMode.position.y = 0;
    Set->Modes[Set->SideMode].sourceMode.position.x = SideX;
    Set->Modes[Set->SideMode].sourceMode.position.y = SideY;
    Result = ApplyCounted(Set);
    ok(Result == ERROR_SUCCESS, "%s: SetDisplayConfig with %ls at (%ld,%ld) returned %ld\n", Name, Set->SideName, SideX,
       SideY, Result);
    trace("%s: %ld WM_DISPLAYCHANGE\n", Name, DisplayChanges);
    SetRect(&Main, 0, 0, Set->MainWidth, Set->MainHeight);
    SetRect(&Side, ClosedX, ClosedY, ClosedX + Set->SideWidth, ClosedY + Set->SideHeight);
    TestPlaced(Name, Set->MainName, &Main, TRUE);
    TestPlaced(Name, Set->SideName, &Side, FALSE);
}

static ARRANGE_SET *LateSet;
static HWND LateTray, LateMarker;
static HANDLE LateReady, LateMoved, LatePassed;
static volatile LONG LateArmed;

/* The taskbar takes the windows in their order, so it is done with the window in front of this one */
static LRESULT CALLBACK
LateMarkerProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    ARRANGE_SET *Set = (ARRANGE_SET *)lParam;
    LONG Result;

    if (Message == WM_APP)
    {
        Result = pSetDisplayConfig(Set->PathCount, Set->Paths, Set->ModeCount, Set->Modes,
                                   SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
        ok(Result == ERROR_SUCCESS, "late: placing the other display below the main one returned %ld\n", Result);
        PumpMessages();
        InterlockedExchange(&LateArmed, TRUE);
        SendNotifyMessageW(LateTray, WM_DISPLAYCHANGE, 32,
                           MAKELPARAM(GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)));
        SetEvent(LateMoved);
        return 0;
    }
    if (Message == WM_GETMINMAXINFO && InterlockedExchange(&LateArmed, FALSE))
        SetEvent(LatePassed);
    if (Message == WM_DESTROY)
        PostQuitMessage(0);
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static DWORD WINAPI
LateMarkerThread(PVOID Parameter)
{
    MSG Message;

    LateMarker = CreateWindowExW(0, L"MonitorArrangeLateMarker", L"", WS_OVERLAPPEDWINDOW, 120, 120, 300, 200, NULL, NULL,
                                 GetModuleHandleW(NULL), NULL);
    if (LateMarker != NULL)
        ShowWindow(LateMarker, SW_SHOWMAXIMIZED);
    SetEvent(LateReady);
    while (LateMarker != NULL && GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    return 0;
}

/* Moves the display while the taskbar places the window and keeps the window from following until that is done */
static LRESULT CALLBACK
LateProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    ARRANGE_SET *Set = LateSet;

    if (Message == WM_GETMINMAXINFO && Set != NULL)
    {
        LateSet = NULL;
        PostMessageW(LateMarker, WM_APP, 0, (LPARAM)Set);
        WaitForSingleObject(LateMoved, INFINITE);
        ReplyMessage(0);
        WaitForSingleObject(LatePassed, INFINITE);
        PostMessageW(Window, WM_NULL, 0, 0);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void
TestFollowLate(ARRANGE_SET *Set)
{
    WNDCLASSW Class = { 0, LateProc, 0, 0, GetModuleHandleW(NULL), NULL, NULL, NULL, NULL, L"MonitorArrangeLate" };
    WNDCLASSW MarkerClass = { 0, LateMarkerProc, 0, 0, GetModuleHandleW(NULL), NULL, NULL, NULL, NULL,
                              L"MonitorArrangeLateMarker" };
    RECT Side, Moved, Window;
    HWND Maximized;
    HANDLE Thread;
    LONG Result;
    MSG Message;

    if (!is_reactos())
    {
        skip("the taskbar of Windows does not place maximized windows while it handles WM_DISPLAYCHANGE\n");
        return;
    }
    LateTray = FindWindowW(L"Shell_TrayWnd", NULL);
    if (LateTray == NULL)
    {
        skip("no taskbar\n");
        return;
    }
    Set->Modes[Set->MainMode].sourceMode.position.x = 0;
    Set->Modes[Set->MainMode].sourceMode.position.y = 0;
    Set->Modes[Set->SideMode].sourceMode.position.x = Set->MainWidth;
    Set->Modes[Set->SideMode].sourceMode.position.y = 0;
    Result = ApplyCounted(Set);
    ok(Result == ERROR_SUCCESS, "late: placing the other display right of the main one returned %ld\n", Result);
    SetRect(&Side, Set->MainWidth, 0, Set->MainWidth + Set->SideWidth, Set->SideHeight);
    SetRect(&Moved, 0, Set->MainHeight, Set->SideWidth, Set->MainHeight + Set->SideHeight);
    RegisterClassW(&Class);
    RegisterClassW(&MarkerClass);
    LateReady = CreateEventW(NULL, FALSE, FALSE, NULL);
    LateMoved = CreateEventW(NULL, FALSE, FALSE, NULL);
    LatePassed = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, LateMarkerThread, NULL, 0, NULL);
    ok(LateReady != NULL && LateMoved != NULL && LatePassed != NULL && Thread != NULL, "late: no helper thread, error %lu\n", GetLastError());
    if (LateReady == NULL || LateMoved == NULL || LatePassed == NULL || Thread == NULL)
        return;
    WaitForSingleObject(LateReady, INFINITE);
    ok(LateMarker != NULL, "late: no helper window\n");
    if (LateMarker == NULL)
        return;
    Maximized = CreateWindowExW(0, Class.lpszClassName, L"", WS_OVERLAPPEDWINDOW, Side.left + 120, Side.top + 120, 300, 200,
                                NULL, NULL, Class.hInstance, NULL);
    ok(Maximized != NULL, "late: CreateWindowEx failed with %lu\n", GetLastError());
    if (Maximized == NULL)
        return;
    ShowWindow(Maximized, SW_SHOWMAXIMIZED);
    SetWindowPos(Maximized, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    SendMessageW(LateTray, WM_NULL, 0, 0);
    PumpMessages();

    Set->Modes[Set->SideMode].sourceMode.position.x = Moved.left;
    Set->Modes[Set->SideMode].sourceMode.position.y = Moved.top;
    LateSet = Set;
    SendMessageW(LateTray, WM_DISPLAYCHANGE, 32, MAKELPARAM(GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)));
    while (LateSet != NULL && GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    SendMessageW(LateTray, WM_NULL, 0, 0);
    SendMessageW(LateTray, WM_NULL, 0, 0);
    PumpMessages();
    GetWindowRect(Maximized, &Window);
    ok(MonitorFromWindow(Maximized, MONITOR_DEFAULTTONULL) == MonitorFromRect(&Moved, MONITOR_DEFAULTTONULL),
       "late: a maximized window of the display that moved from %s to %s is at %s\n", wine_dbgstr_rect(&Side),
       wine_dbgstr_rect(&Moved), wine_dbgstr_rect(&Window));
    DestroyWindow(Maximized);
    SendMessageW(LateMarker, WM_CLOSE, 0, 0);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    CloseHandle(LateReady);
    CloseHandle(LateMoved);
    CloseHandle(LatePassed);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    UnregisterClassW(MarkerClass.lpszClassName, MarkerClass.hInstance);
    PumpMessages();
}

typedef struct _DESKTOP_STATE
{
    ULONG Count;
    WCHAR Names[4][CCHDEVICENAME];
    DWORD Flags[4];
    POINTL Positions[4];
} DESKTOP_STATE;

static void
TakeDesktopState(DESKTOP_STATE *State)
{
    DISPLAY_DEVICEW Device;
    DEVMODEW Mode;
    DWORD Index;

    ZeroMemory(State, sizeof(*State));
    for (Index = 0; State->Count < ARRAYSIZE(State->Names); Index++)
    {
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        if (!(Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP))
            continue;
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        EnumDisplaySettingsW(Device.DeviceName, ENUM_CURRENT_SETTINGS, &Mode);
        lstrcpynW(State->Names[State->Count], Device.DeviceName, CCHDEVICENAME);
        State->Flags[State->Count] = Device.StateFlags & (DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE);
        State->Positions[State->Count] = Mode.dmPosition;
        State->Count++;
    }
}

static const PCWSTR StoredValueNames[] =
{
    L"Attach.ToDesktop", L"Attach.RelativeX", L"Attach.RelativeY", L"DefaultSettings.BitsPerPel",
    L"DefaultSettings.XResolution", L"DefaultSettings.YResolution", L"DefaultSettings.Flags", L"DefaultSettings.VRefresh",
    L"DefaultSettings.XPanning", L"DefaultSettings.YPanning", L"DefaultSettings.Orientation",
    L"DefaultSettings.FixedOutput"
};

typedef struct _STORED_SETTINGS
{
    BOOL Known;
    BOOL Present[ARRAYSIZE(StoredValueNames)];
    DWORD Values[ARRAYSIZE(StoredValueNames)];
} STORED_SETTINGS;

static BOOL
OpenStoredSettings(PCWSTR Name, REGSAM Access, HKEY *Key)
{
    static const WCHAR Machine[] = L"\\Registry\\Machine\\";
    DISPLAY_DEVICEW Device;
    DWORD Index;

    for (Index = 0;; Index++)
    {
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            return FALSE;
        if (!lstrcmpiW(Device.DeviceName, Name))
            break;
    }
    if (_wcsnicmp(Device.DeviceKey, Machine, ARRAYSIZE(Machine) - 1))
        return FALSE;
    return RegOpenKeyExW(HKEY_LOCAL_MACHINE, Device.DeviceKey + ARRAYSIZE(Machine) - 1, 0, Access, Key) == ERROR_SUCCESS;
}

static void
SaveStoredSettings(PCWSTR Name, STORED_SETTINGS *Stored)
{
    DWORD Size, Type;
    ULONG Index;
    HKEY Key;

    ZeroMemory(Stored, sizeof(*Stored));
    if (!OpenStoredSettings(Name, KEY_QUERY_VALUE, &Key))
        return;
    for (Index = 0; Index < ARRAYSIZE(StoredValueNames); Index++)
    {
        Size = sizeof(Stored->Values[Index]);
        Stored->Present[Index] = RegQueryValueExW(Key, StoredValueNames[Index], NULL, &Type, (BYTE *)&Stored->Values[Index],
                                                  &Size) == ERROR_SUCCESS && Type == REG_DWORD;
    }
    RegCloseKey(Key);
    Stored->Known = TRUE;
}

static void
RestoreStoredSettings(PCWSTR Name, const STORED_SETTINGS *Stored)
{
    ULONG Index;
    LONG Error;
    HKEY Key;

    if (!Stored->Known || !OpenStoredSettings(Name, KEY_SET_VALUE, &Key))
    {
        skip("the settings stored for %ls cannot be put back\n", Name);
        return;
    }
    for (Index = 0; Index < ARRAYSIZE(StoredValueNames); Index++)
    {
        if (Stored->Present[Index])
        {
            Error = RegSetValueExW(Key, StoredValueNames[Index], 0, REG_DWORD, (const BYTE *)&Stored->Values[Index],
                                   sizeof(Stored->Values[Index]));
        }
        else
        {
            Error = RegDeleteValueW(Key, StoredValueNames[Index]);
            if (Error == ERROR_FILE_NOT_FOUND)
                Error = ERROR_SUCCESS;
        }
        ok(Error == ERROR_SUCCESS, "putting back %ls of %ls failed with %ld\n", StoredValueNames[Index], Name, Error);
    }
    RegCloseKey(Key);
}

static void
TestSideLeaves(ARRANGE_SET *Set)
{
    STORED_SETTINGS Stored;
    DEVMODEW Detach, Back;
    PCWSTR Leaving, Staying;
    LONG Result;

    Leaving = (DeviceState(Set->MainName) & DISPLAY_DEVICE_PRIMARY_DEVICE) ? Set->SideName : Set->MainName;
    Staying = Leaving == Set->SideName ? Set->MainName : Set->SideName;
    SaveStoredSettings(Leaving, &Stored);
    ZeroMemory(&Back, sizeof(Back));
    Back.dmSize = sizeof(Back);
    ok(EnumDisplaySettingsW(Leaving, ENUM_CURRENT_SETTINGS, &Back), "%ls has no current mode\n", Leaving);

    ZeroMemory(&Detach, sizeof(Detach));
    Detach.dmSize = sizeof(Detach);
    Detach.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT;
    Result = ChangeDisplaySettingsExW(Leaving, &Detach, NULL, CDS_UPDATEREGISTRY | CDS_NORESET, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "storing %ls off the desktop returned %ld\n", Leaving, Result);
    Result = ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
    PumpMessages();
    ok(Result == DISP_CHANGE_SUCCESSFUL, "taking %ls off the desktop, beside the main display %ls, returned %ld\n", Leaving,
       Staying, Result);
    ok(!(DeviceState(Leaving) & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP), "%ls stayed on the desktop: %#lx\n", Leaving,
       DeviceState(Leaving));
    ok((DeviceState(Staying) & (DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE)) ==
       (DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE),
       "%ls is no longer the attached main display: %#lx\n", Staying, DeviceState(Staying));
    ok(GetSystemMetrics(SM_CMONITORS) == 1, "%d monitors after %ls left\n", GetSystemMetrics(SM_CMONITORS), Leaving);

    Back.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    Result = ChangeDisplaySettingsExW(Leaving, &Back, NULL, CDS_UPDATEREGISTRY | CDS_NORESET, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "storing %ls back on the desktop returned %ld\n", Leaving, Result);
    Result = ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
    PumpMessages();
    ok(Result == DISP_CHANGE_SUCCESSFUL, "bringing %ls back returned %ld\n", Leaving, Result);
    RestoreStoredSettings(Leaving, &Stored);
}

static UINT32
ActivePathOf(ARRANGE_SET *Set, UINT32 Mode)
{
    UINT32 Path;

    for (Path = 0; Path < Set->PathCount; Path++)
    {
        if ((Set->Paths[Path].flags & DISPLAYCONFIG_PATH_ACTIVE) && Set->Paths[Path].sourceInfo.modeInfoIdx == Mode)
            return Path;
    }
    return MAXUINT32;
}

static BOOL
AtOrigin(PCWSTR Name)
{
    DEVMODEW Mode;

    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    return (DeviceState(Name) & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) &&
           EnumDisplaySettingsW(Name, ENUM_CURRENT_SETTINGS, &Mode) && Mode.dmPosition.x == 0 && Mode.dmPosition.y == 0;
}

static LONG
ApplyDuplicated(ARRANGE_SET *Set, UINT32 FirstMode, UINT32 SecondMode)
{
    DISPLAYCONFIG_PATH_INFO Paths[2];
    UINT32 First = ActivePathOf(Set, FirstMode), Second = ActivePathOf(Set, SecondMode);
    LONG Result;

    if (First == MAXUINT32 || Second == MAXUINT32)
        return ERROR_NOT_FOUND;
    Paths[0] = Set->Paths[First];
    Paths[1] = Set->Paths[Second];
    Set->Modes[FirstMode].sourceMode.position.x = 0;
    Set->Modes[FirstMode].sourceMode.position.y = 0;
    Set->Modes[SecondMode].sourceMode.position.x = 0;
    Set->Modes[SecondMode].sourceMode.position.y = 0;
    Result = pSetDisplayConfig(ARRAYSIZE(Paths), Paths, Set->ModeCount, Set->Modes,
                               SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
    PumpMessages();
    return Result;
}

static BOOL
IsMainMonitor(HMONITOR Monitor, PCWSTR MainName, WCHAR *Name)
{
    MONITORINFOEXW Info;

    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    Name[0] = 0;
    if (!GetMonitorInfoW(Monitor, (MONITORINFO *)&Info))
        return FALSE;
    lstrcpynW(Name, Info.szDevice, CCHDEVICENAME);
    return (Info.dwFlags & MONITORINFOF_PRIMARY) && !lstrcmpiW(Info.szDevice, MainName);
}

typedef struct _MONITOR_COUNT
{
    HMONITOR Last;
    INT Count;
} MONITOR_COUNT;

static BOOL CALLBACK
CountMonitor(HMONITOR Monitor, HDC Dc, LPRECT Rect, LPARAM Context)
{
    MONITOR_COUNT *Found = (MONITOR_COUNT *)Context;

    Found->Last = Monitor;
    Found->Count++;
    return TRUE;
}

static void
TestDuplicatedCount(PCWSTR MainName)
{
    MONITOR_COUNT Found = { NULL, 0 };
    WCHAR Name[CCHDEVICENAME];

    ok(EnumDisplayMonitors(NULL, NULL, CountMonitor, (LPARAM)&Found), "EnumDisplayMonitors failed with %lu\n", GetLastError());
    ok(Found.Count == 1, "duplicated, %ls main: %d monitors are enumerated\n", MainName, Found.Count);
    ok(IsMainMonitor(Found.Last, MainName, Name), "duplicated, %ls main: the monitor is %ls\n", MainName, Name);
    ok(GetSystemMetrics(SM_CMONITORS) == 1, "duplicated, %ls main: SM_CMONITORS is %d\n", MainName, GetSystemMetrics(SM_CMONITORS));
}

static void
TestDuplicatedLookups(ARRANGE_SET *Set, PCWSTR MainName)
{
    WCHAR Name[CCHDEVICENAME];
    RECT Shared, Corner;
    POINT Center;
    HWND Wnd;

    SetRect(&Shared, 0, 0, Set->MainWidth, Set->MainHeight);
    SetRect(&Corner, Set->MainWidth - 100, Set->MainHeight - 100, Set->MainWidth - 10, Set->MainHeight - 10);
    Center.x = Set->MainWidth / 2;
    Center.y = Set->MainHeight / 2;
    ok(IsMainMonitor(MonitorFromRect(&Shared, MONITOR_DEFAULTTONULL), MainName, Name),
       "duplicated, %ls main: the whole shared area is on %ls\n", MainName, Name);
    ok(IsMainMonitor(MonitorFromRect(&Corner, MONITOR_DEFAULTTONULL), MainName, Name),
       "duplicated, %ls main: a corner of the shared area is on %ls\n", MainName, Name);
    ok(IsMainMonitor(MonitorFromPoint(Center, MONITOR_DEFAULTTONULL), MainName, Name),
       "duplicated, %ls main: the center of the shared area is on %ls\n", MainName, Name);
    Wnd = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, Set->MainWidth, Set->MainHeight, NULL, NULL, NULL, NULL);
    ok(Wnd != NULL, "CreateWindowEx failed with %lu\n", GetLastError());
    if (Wnd == NULL)
        return;
    ok(IsMainMonitor(MonitorFromWindow(Wnd, MONITOR_DEFAULTTONULL), MainName, Name),
       "duplicated, %ls main: a window over the shared area is on %ls\n", MainName, Name);
    DestroyWindow(Wnd);
}

static void
TestDuplicatedMain(ARRANGE_SET *Set)
{
    DISPLAYCONFIG_PATH_INFO *Paths;
    DISPLAYCONFIG_MODE_INFO *Modes;
    UINT32 PathCount, ModeCount;
    LONG Result;

    if (Set->PathCount != 2 || Set->MainWidth != Set->SideWidth || Set->MainHeight != Set->SideHeight)
    {
        skip("the two displays cannot show the same desktop\n");
        return;
    }
    Result = ApplyDuplicated(Set, Set->MainMode, Set->SideMode);
    if (Result != ERROR_SUCCESS || !AtOrigin(Set->MainName) || !AtOrigin(Set->SideName))
    {
        skip("no two displays at the origin: SetDisplayConfig returned %ld\n", Result);
        return;
    }
    ok(DeviceState(Set->MainName) & DISPLAY_DEVICE_PRIMARY_DEVICE,
       "%ls, the first of two duplicated displays in the paths, is not the main display\n", Set->MainName);
    TestDuplicatedLookups(Set, Set->MainName);
    TestDuplicatedCount(Set->MainName);

    Result = ApplyDuplicated(Set, Set->SideMode, Set->MainMode);
    ok(Result == ERROR_SUCCESS, "listing %ls first returned %ld\n", Set->SideName, Result);
    ok(DeviceState(Set->SideName) & DISPLAY_DEVICE_PRIMARY_DEVICE,
       "%ls, the first of two duplicated displays in the paths, is not the main display\n", Set->SideName);
    TestDuplicatedLookups(Set, Set->SideName);
    TestDuplicatedCount(Set->SideName);

    if (!QueryPaths(QDC_ONLY_ACTIVE_PATHS, &Paths, &PathCount, &Modes, &ModeCount))
        return;
    Result = pSetDisplayConfig(PathCount, Paths, ModeCount, Modes, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
    PumpMessages();
    ok(Result == ERROR_SUCCESS, "applying the paths QueryDisplayConfig returned failed with %ld\n", Result);
    ok(DeviceState(Set->SideName) & DISPLAY_DEVICE_PRIMARY_DEVICE,
       "applying the paths QueryDisplayConfig returned made %ls main instead of %ls\n", Set->MainName, Set->SideName);
    FreePaths(Paths, Modes);
}

static void
TestTopologyIsKept(ARRANGE_SET *Set)
{
    static const struct
    {
        UINT32 Topology;
        PCSTR Name;
        BOOL First, Second, Wide;
    } Tests[] =
    {
        { SDC_TOPOLOGY_INTERNAL, "internal", TRUE, FALSE, FALSE },
        { SDC_TOPOLOGY_EXTEND, "extend", TRUE, TRUE, TRUE },
        { SDC_TOPOLOGY_EXTERNAL, "external", FALSE, TRUE, FALSE },
        { SDC_TOPOLOGY_CLONE, "clone", TRUE, TRUE, FALSE },
        { SDC_TOPOLOGY_INTERNAL, "internal again", TRUE, FALSE, FALSE },
    };
    STORED_SETTINGS MainStored, SideStored;
    PCWSTR First, Second;
    INT Extended = 0;
    ULONG Index;
    LONG Result;
    BOOL Wide;

    SaveStoredSettings(Set->MainName, &MainStored);
    SaveStoredSettings(Set->SideName, &SideStored);
    Result = pSetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_INTERNAL);
    ok(Result == ERROR_SUCCESS, "the internal topology returned %ld\n", Result);
    First = (DeviceState(Set->MainName) & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) ? Set->MainName : Set->SideName;
    Second = First == Set->MainName ? Set->SideName : Set->MainName;

    for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
    {
        Result = pSetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | Tests[Index].Topology);
        ok(Result == ERROR_SUCCESS, "%s: SetDisplayConfig returned %ld\n", Tests[Index].Name, Result);
        PumpMessages();
        Result = ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
        ok(Result == DISP_CHANGE_SUCCESSFUL, "%s: the stored settings returned %ld\n", Tests[Index].Name, Result);
        PumpMessages();
        ok(!!(DeviceState(First) & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) == Tests[Index].First,
           "%s: the stored settings left %ls with the state %#lx\n", Tests[Index].Name, First, DeviceState(First));
        ok(!!(DeviceState(Second) & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) == Tests[Index].Second,
           "%s: the stored settings left %ls with the state %#lx\n", Tests[Index].Name, Second, DeviceState(Second));
        if (Tests[Index].Topology == SDC_TOPOLOGY_EXTEND)
            Extended = GetSystemMetrics(SM_CMONITORS);
        Wide = Tests[Index].Topology == SDC_TOPOLOGY_EXTERNAL ? Extended > 2 : Tests[Index].Wide;
        ok((GetSystemMetrics(SM_CXVIRTUALSCREEN) > GetSystemMetrics(SM_CXSCREEN)) == Wide,
           "%s: the stored settings made a desktop %d wide on a main display %d wide\n", Tests[Index].Name,
           GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CXSCREEN));
    }
    RestoreStoredSettings(Set->MainName, &MainStored);
    RestoreStoredSettings(Set->SideName, &SideStored);
}

static UINT32
CountTarget(const DISPLAYCONFIG_PATH_INFO *Path, UINT32 *Total)
{
    DISPLAYCONFIG_PATH_INFO *Paths;
    DISPLAYCONFIG_MODE_INFO *Modes;
    UINT32 PathCount, ModeCount, Index, Found = 0;

    *Total = 0;
    if (!QueryPaths(QDC_ONLY_ACTIVE_PATHS, &Paths, &PathCount, &Modes, &ModeCount))
        return 0;
    for (Index = 0; Index < PathCount; Index++)
    {
        Found += SameLuid(Paths[Index].targetInfo.adapterId, Path->targetInfo.adapterId) &&
                 Paths[Index].targetInfo.id == Path->targetInfo.id;
    }
    *Total = PathCount;
    FreePaths(Paths, Modes);
    return Found;
}

/* A source belongs to no output: a layout can show it on another one, on several, or exchange two of them */
static void
TestSourceOnOtherOutputs(ARRANGE_SET *Set)
{
    DISPLAYCONFIG_PATH_INFO Paths[2], *Main = NULL, *Side = NULL;
    UINT32 Path, Total;
    LONG Result;

    for (Path = 0; Path < Set->PathCount; Path++)
    {
        if (!(Set->Paths[Path].flags & DISPLAYCONFIG_PATH_ACTIVE))
            continue;
        if (Set->Paths[Path].sourceInfo.modeInfoIdx == Set->MainMode)
            Main = &Set->Paths[Path];
        else if (Set->Paths[Path].sourceInfo.modeInfoIdx == Set->SideMode)
            Side = &Set->Paths[Path];
    }
    ok(Main != NULL && Side != NULL, "sources: the two paths are missing\n");
    if (Main == NULL || Side == NULL)
        return;
    if (!SameLuid(Main->sourceInfo.adapterId, Side->sourceInfo.adapterId) || Set->MainWidth != Set->SideWidth ||
        Set->MainHeight != Set->SideHeight)
    {
        skip("the displays are on two adapters or differ in size\n");
        return;
    }
    Set->Modes[Set->MainMode].sourceMode.position.x = 0;
    Set->Modes[Set->MainMode].sourceMode.position.y = 0;
    Set->Modes[Set->SideMode].sourceMode.position.x = Set->MainWidth;
    Set->Modes[Set->SideMode].sourceMode.position.y = 0;
    Result = ApplyCounted(Set);
    ok(Result == ERROR_SUCCESS, "sources: extending the desktop returned %ld\n", Result);

    Paths[0] = *Main;
    Paths[1] = *Side;
    Paths[0].targetInfo.modeInfoIdx = Paths[1].targetInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
    Paths[1].sourceInfo = Paths[0].sourceInfo;
    Result = pSetDisplayConfig(2, Paths, Set->ModeCount, Set->Modes, SDC_VALIDATE | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
    ok(Result == ERROR_SUCCESS, "sources: checking one source on both outputs returned %ld\n", Result);
    Result = pSetDisplayConfig(2, Paths, Set->ModeCount, Set->Modes, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
    ok(Result == ERROR_SUCCESS, "sources: one source on both outputs returned %ld\n", Result);
    PumpMessages();
    ok(CountTarget(Main, &Total) == 1 && CountTarget(Side, &Total) == 1 && Total == 2,
       "sources: one source on both outputs left %u active paths\n", Total);
    ok(GetSystemMetrics(SM_CXVIRTUALSCREEN) == Set->MainWidth && GetSystemMetrics(SM_CMONITORS) == 1,
       "sources: one source on both outputs made %d monitors on a desktop %d wide\n", GetSystemMetrics(SM_CMONITORS),
       GetSystemMetrics(SM_CXVIRTUALSCREEN));

    Result = pSetDisplayConfig(1, &Paths[0], Set->ModeCount, Set->Modes, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
    ok(Result == ERROR_SUCCESS, "sources: only the main output returned %ld\n", Result);
    Result = pSetDisplayConfig(1, &Paths[1], Set->ModeCount, Set->Modes, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
    ok(Result == ERROR_SUCCESS, "sources: moving the source to the other output returned %ld\n", Result);
    PumpMessages();
    ok(CountTarget(Main, &Total) == 0 && CountTarget(Side, &Total) == 1 && Total == 1,
       "sources: the moved source left %u active paths\n", Total);

    Paths[0] = *Main;
    Paths[1] = *Side;
    Paths[0].targetInfo.modeInfoIdx = Paths[1].targetInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
    Paths[0].sourceInfo = Side->sourceInfo;
    Paths[1].sourceInfo = Main->sourceInfo;
    Result = ApplyCounted(Set);
    ok(Result == ERROR_SUCCESS, "sources: extending the desktop again returned %ld\n", Result);
    Result = pSetDisplayConfig(2, Paths, Set->ModeCount, Set->Modes, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
    ok(Result == ERROR_SUCCESS, "sources: exchanging the sources returned %ld\n", Result);
    PumpMessages();
    ok(CountTarget(Main, &Total) == 1 && CountTarget(Side, &Total) == 1 && Total == 2,
       "sources: the exchanged sources left %u active paths\n", Total);
    ok(GetSystemMetrics(SM_CXVIRTUALSCREEN) == Set->MainWidth + Set->SideWidth,
       "sources: the exchanged sources made a desktop %d wide\n", GetSystemMetrics(SM_CXVIRTUALSCREEN));
    Result = ApplyCounted(Set);
    ok(Result == ERROR_SUCCESS, "sources: putting the sources back returned %ld\n", Result);
    PumpMessages();
}

static LONG
ChangeAlone(PCWSTR Name, LONG Width, LONG Height, const POINT *Place)
{
    DEVMODEW Mode;

    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | (Place != NULL ? DM_POSITION : 0);
    Mode.dmPelsWidth = Width;
    Mode.dmPelsHeight = Height;
    if (Place != NULL)
    {
        Mode.dmPosition.x = Place->x;
        Mode.dmPosition.y = Place->y;
    }
    return ChangeDisplaySettingsExW(Name, &Mode, NULL, 0, NULL);
}

/* A display that changes alone leaves no gap and no overlap: the side display moves as little as it takes */
static void
TestChangedAlone(ARRANGE_SET *Set)
{
    static const struct
    {
        PCSTR Name;
        POINT From;
        BOOL Main;
        LONG Width;
        LONG Height;
        BOOL Moves;
        POINT To;
        POINT Found;
    } Tests[] =
    {
        { "gap", { 1024, 0 }, FALSE, 1024, 768, TRUE, { 1324, 40 }, { 1024, 40 } },
        { "overlap", { 1024, 0 }, FALSE, 1024, 768, TRUE, { 512, 40 }, { 1024, 40 } },
        { "below the corner", { 1024, 0 }, FALSE, 1024, 768, TRUE, { 1024, 900 }, { 1024, 768 } },
        { "far from the corner", { 1024, 0 }, FALSE, 800, 600, TRUE, { -3000, -2000 }, { -800, -600 } },
        { "far above", { 1024, 0 }, FALSE, 800, 600, TRUE, { -100, -3000 }, { -100, -600 } },
        { "main grows", { 1024, 40 }, TRUE, 1280, 1024, FALSE, { 0, 0 }, { 1280, 40 } },
        { "main shrinks", { 1024, 40 }, TRUE, 800, 600, FALSE, { 0, 0 }, { 800, 40 } },
        { "side grows on the right", { 1024, 40 }, FALSE, 1280, 1024, FALSE, { 0, 0 }, { 1024, 40 } },
        { "side grows on the left", { -1024, 40 }, FALSE, 1280, 1024, FALSE, { 0, 0 }, { -1280, 40 } },
        { "side shrinks on the left", { -1024, 40 }, FALSE, 800, 600, FALSE, { 0, 0 }, { -800, 40 } },
        { "side grows above", { 40, -768 }, FALSE, 1280, 1024, FALSE, { 0, 0 }, { 40, -1024 } },
        { "side shrinks above", { 40, -768 }, FALSE, 800, 600, FALSE, { 0, 0 }, { 40, -600 } },
        { "main grows above the side", { 40, 768 }, TRUE, 1280, 1024, FALSE, { 0, 0 }, { 40, 1024 } },
        { "main shrinks above the side", { 40, 768 }, TRUE, 800, 600, FALSE, { 0, 0 }, { 40, 600 } },
    };
    DEVMODEW Main, Side;
    ULONG Test;
    LONG Result;

    for (Test = 0; Test < ARRAYSIZE(Tests); Test++)
    {
        Result = ChangeAlone(Set->MainName, 1024, 768, NULL);
        if (Result == DISP_CHANGE_SUCCESSFUL)
            Result = ChangeAlone(Set->SideName, 1024, 768, &Tests[Test].From);
        if (Result == DISP_CHANGE_BADMODE)
        {
            skip("a display has no 1024x768 mode\n");
            return;
        }
        ok(Result == DISP_CHANGE_SUCCESSFUL, "alone, %s: the start returned %ld\n", Tests[Test].Name, Result);
        Result = ChangeAlone(Tests[Test].Main ? Set->MainName : Set->SideName, Tests[Test].Width, Tests[Test].Height,
                             Tests[Test].Moves ? &Tests[Test].To : NULL);
        if (Result == DISP_CHANGE_BADMODE)
        {
            skip("alone, %s: no %ldx%ld mode\n", Tests[Test].Name, Tests[Test].Width, Tests[Test].Height);
            continue;
        }
        ok(Result == DISP_CHANGE_SUCCESSFUL, "alone, %s: returned %ld\n", Tests[Test].Name, Result);
        ZeroMemory(&Main, sizeof(Main));
        ZeroMemory(&Side, sizeof(Side));
        Main.dmSize = Side.dmSize = sizeof(Main);
        ok(EnumDisplaySettingsW(Set->MainName, ENUM_CURRENT_SETTINGS, &Main) &&
           EnumDisplaySettingsW(Set->SideName, ENUM_CURRENT_SETTINGS, &Side), "alone, %s: no current mode\n", Tests[Test].Name);
        ok(Main.dmPosition.x == 0 && Main.dmPosition.y == 0, "alone, %s: the main display is at (%ld,%ld)\n", Tests[Test].Name,
           Main.dmPosition.x, Main.dmPosition.y);
        ok(Side.dmPosition.x == Tests[Test].Found.x && Side.dmPosition.y == Tests[Test].Found.y,
           "alone, %s: the side display is at (%ld,%ld) instead of (%ld,%ld)\n", Tests[Test].Name, Side.dmPosition.x,
           Side.dmPosition.y, Tests[Test].Found.x, Tests[Test].Found.y);
        ok((Tests[Test].Main ? Main : Side).dmPelsWidth == (DWORD)Tests[Test].Width &&
           (Tests[Test].Main ? Side : Main).dmPelsWidth == 1024, "alone, %s: the displays are %lu and %lu wide\n",
           Tests[Test].Name, Main.dmPelsWidth, Side.dmPelsWidth);
    }
    PumpMessages();
}

START_TEST(MonitorArrange)
{
    DESKTOP_STATE Before, After;
    ULONG Index;
    HMODULE User32 = GetModuleHandleW(L"user32.dll");
    DISPLAYCONFIG_PATH_INFO *Original;
    DISPLAYCONFIG_MODE_INFO *OriginalModes;
    UINT32 OriginalCount, OriginalModeCount;
    WNDCLASSW Class;
    ARRANGE_SET Set;
    POINT Saved;
    LONG Result, Half;

    pGetDisplayConfigBufferSizes = (void *)GetProcAddress(User32, "GetDisplayConfigBufferSizes");
    pQueryDisplayConfig = (void *)GetProcAddress(User32, "QueryDisplayConfig");
    pDisplayConfigGetDeviceInfo = (void *)GetProcAddress(User32, "DisplayConfigGetDeviceInfo");
    pSetDisplayConfig = (void *)GetProcAddress(User32, "SetDisplayConfig");
    pSetThreadDpiAwarenessContext = (void *)GetProcAddress(User32, "SetThreadDpiAwarenessContext");
    if (pGetDisplayConfigBufferSizes == NULL || pQueryDisplayConfig == NULL || pDisplayConfigGetDeviceInfo == NULL ||
        pSetDisplayConfig == NULL)
    {
        skip("no display configuration API\n");
        return;
    }
    if (pSetThreadDpiAwarenessContext != NULL)
        pSetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    ZeroMemory(&Class, sizeof(Class));
    Class.lpfnWndProc = CountDisplayChanges;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MonitorArrangeCounter";
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed with %lu\n", GetLastError());

    if (!QueryPaths(QDC_ONLY_ACTIVE_PATHS, &Original, &OriginalCount, &OriginalModes, &OriginalModeCount))
        return;
    TakeDesktopState(&Before);
    GetCursorPos(&Saved);
    if (BuildSet(&Set))
    {
        Half = min(Set.MainHeight, Set.SideHeight) / 2;
        TestArrangement(&Set, "above", 0, 0, 0, -Set.SideHeight);
        TestArrangement(&Set, "below", 0, 0, 0, Set.MainHeight);
        TestArrangement(&Set, "left and lower", 0, 0, -Set.SideWidth, Half);
        TestArrangement(&Set, "right and higher", 0, 0, Set.MainWidth, -Half);
        TestClosedLayout(&Set, "gap", Set.MainWidth + 64, 0, Set.MainWidth, 0);
        TestClosedLayout(&Set, "overlap", Set.MainWidth / 2, 0, Set.MainWidth, 0);
        TestChangedAlone(&Set);
        Result = ApplyCounted(&Set);
        ok(Result == ERROR_SUCCESS, "putting the sizes back returned %ld\n", Result);
        TestWindowsFollow(&Set);
        TestWindowsFollowOrigin(&Set);
        TestFollowLate(&Set);
        TestArrangement(&Set, "other display main", Set.SideWidth, 0, 0, 0);
        TestSideLeaves(&Set);
        TestDuplicatedMain(&Set);
        TestSourceOnOtherOutputs(&Set);
        TestTopologyIsKept(&Set);
    }
    FreePaths(Set.Paths, Set.Modes);

    Result = pSetDisplayConfig(OriginalCount, Original, OriginalModeCount, OriginalModes,
                               SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
    ok(Result == ERROR_SUCCESS, "restoring the displays returned %ld\n", Result);
    FreePaths(Original, OriginalModes);
    PumpMessages();
    TakeDesktopState(&After);
    ok(After.Count == Before.Count, "%lu displays on the desktop after the restore, %lu before\n", After.Count, Before.Count);
    for (Index = 0; Index < min(Before.Count, After.Count); Index++)
    {
        ok(!lstrcmpiW(After.Names[Index], Before.Names[Index]) && After.Flags[Index] == Before.Flags[Index] &&
           After.Positions[Index].x == Before.Positions[Index].x && After.Positions[Index].y == Before.Positions[Index].y,
           "restored %ls flags %#lx at (%ld,%ld), it was %ls flags %#lx at (%ld,%ld)\n", After.Names[Index],
           After.Flags[Index], After.Positions[Index].x, After.Positions[Index].y, Before.Names[Index], Before.Flags[Index],
           Before.Positions[Index].x, Before.Positions[Index].y);
    }
    SetCursorPos(Saved.x, Saved.y);
    PumpMessages();
}
