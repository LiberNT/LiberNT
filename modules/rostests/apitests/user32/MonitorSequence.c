/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Every switch between extended, duplicated, single, swapped and resized displays with windows open
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <libernt/monitordpi.h>
#include <tlhelp32.h>
#include <strsafe.h>

#define DISPLAY_A 0
#define DISPLAY_B 1
#define PAINT_COLOR RGB(0x20, 0xA0, 0x60)

typedef struct _LAYOUT_DISPLAY
{
    BOOL On;
    LONG x;
    LONG y;
    LONG Width;
    LONG Height;
} LAYOUT_DISPLAY;

typedef struct _LAYOUT
{
    PCSTR Name;
    ULONG Main;
    BOOL Duplicated;
    BOOL Usable;
    LAYOUT_DISPLAY Displays[2];
} LAYOUT;

typedef struct _MONITOR_SET
{
    ULONG Count;
    HMONITOR Handles[8];
    MONITORINFOEXW Infos[8];
} MONITOR_SET;

typedef struct _OTHER_THREAD
{
    HANDLE Ready;
    HWND Window;
    RECT Place;
} OTHER_THREAD;

static LONG (WINAPI *pGetDisplayConfigBufferSizes)(UINT32, UINT32 *, UINT32 *);
static LONG (WINAPI *pQueryDisplayConfig)(UINT32, UINT32 *, DISPLAYCONFIG_PATH_INFO *, UINT32 *,
                                          DISPLAYCONFIG_MODE_INFO *, DISPLAYCONFIG_TOPOLOGY_ID *);
static LONG (WINAPI *pDisplayConfigGetDeviceInfo)(DISPLAYCONFIG_DEVICE_INFO_HEADER *);
static LONG (WINAPI *pSetDisplayConfig)(UINT32, DISPLAYCONFIG_PATH_INFO *, UINT32, DISPLAYCONFIG_MODE_INFO *, UINT32);
static DPI_AWARENESS_CONTEXT (WINAPI *pSetThreadDpiAwarenessContext)(DPI_AWARENESS_CONTEXT);

static BOOL (WINAPI *pGetDpiForMonitorInternal)(HMONITOR, UINT, UINT *, UINT *);
static UINT (WINAPI *pGetDpiForWindow)(HWND);

static BOOL
SetMonitorScale(HMONITOR Monitor, UINT Dpi)
{
    return (BOOL)NtUserCallTwoParam((DWORD_PTR)Monitor, Dpi, ROS_SET_MONITOR_DPI);
}

static DISPLAYCONFIG_PATH_INFO DisplayPaths[2];
static WCHAR DisplayNames[2][CCHDEVICENAME];
static UINT ChosenDpi[2];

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
    *Paths = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, *PathCount * sizeof(**Paths));
    *Modes = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, *ModeCount * sizeof(**Modes));
    Result = (*Paths == NULL || *Modes == NULL) ? ERROR_NOT_ENOUGH_MEMORY :
             pQueryDisplayConfig(Flags, PathCount, *Paths, ModeCount, *Modes, NULL);
    ok(Result == ERROR_SUCCESS, "QueryDisplayConfig(%#x) returned %ld\n", Flags, Result);
    if (Result == ERROR_SUCCESS)
        return TRUE;
    HeapFree(GetProcessHeap(), 0, *Paths);
    HeapFree(GetProcessHeap(), 0, *Modes);
    return FALSE;
}

static void
FreePaths(DISPLAYCONFIG_PATH_INFO *Paths, DISPLAYCONFIG_MODE_INFO *Modes)
{
    HeapFree(GetProcessHeap(), 0, Paths);
    HeapFree(GetProcessHeap(), 0, Modes);
}

static BOOL
SameEnd(LUID AdapterA, UINT32 IdA, LUID AdapterB, UINT32 IdB)
{
    return AdapterA.LowPart == AdapterB.LowPart && AdapterA.HighPart == AdapterB.HighPart && IdA == IdB;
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

static BOOL
FindDisplays(void)
{
    DISPLAYCONFIG_PATH_INFO *Paths;
    DISPLAYCONFIG_MODE_INFO *Modes;
    UINT32 PathCount, ModeCount, Path;
    ULONG Found = 0, Pass;

    if (!QueryPaths(QDC_ALL_PATHS, &Paths, &PathCount, &Modes, &ModeCount))
        return FALSE;
    for (Pass = 0; Pass < 2; Pass++)
    {
        for (Path = 0; Path < PathCount && Found < 2; Path++)
        {
            BOOL Active = (Paths[Path].flags & DISPLAYCONFIG_PATH_ACTIVE) != 0;

            if (Active != (Pass == 0) || !Paths[Path].targetInfo.targetAvailable)
                continue;
            if (Found == 1 &&
                (SameEnd(Paths[Path].sourceInfo.adapterId, Paths[Path].sourceInfo.id,
                         DisplayPaths[0].sourceInfo.adapterId, DisplayPaths[0].sourceInfo.id) ||
                 SameEnd(Paths[Path].targetInfo.adapterId, Paths[Path].targetInfo.id,
                         DisplayPaths[0].targetInfo.adapterId, DisplayPaths[0].targetInfo.id)))
                continue;
            DisplayPaths[Found] = Paths[Path];
            if (SourceName(&Paths[Path], DisplayNames[Found]))
                Found++;
        }
    }
    FreePaths(Paths, Modes);
    return Found == 2;
}

static LONG
ApplyLayout(const LAYOUT *Layout)
{
    DISPLAYCONFIG_PATH_INFO Paths[2];
    DISPLAYCONFIG_MODE_INFO Modes[2];
    UINT32 Count = 0;
    ULONG Turn;
    LONG Result;

    ZeroMemory(Modes, sizeof(Modes));
    for (Turn = 0; Turn < 2; Turn++)
    {
        ULONG Index = Turn == 0 ? Layout->Main : 1 - Layout->Main;
        const LAYOUT_DISPLAY *Display = &Layout->Displays[Index];

        if (!Display->On)
            continue;
        Paths[Count] = DisplayPaths[Index];
        Paths[Count].flags |= DISPLAYCONFIG_PATH_ACTIVE;
        Paths[Count].sourceInfo.modeInfoIdx = Count;
        Paths[Count].targetInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
        Paths[Count].targetInfo.refreshRate.Numerator = 0;
        Paths[Count].targetInfo.refreshRate.Denominator = 0;
        Modes[Count].infoType = DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE;
        Modes[Count].id = Paths[Count].sourceInfo.id;
        Modes[Count].adapterId = Paths[Count].sourceInfo.adapterId;
        Modes[Count].sourceMode.width = Display->Width;
        Modes[Count].sourceMode.height = Display->Height;
        Modes[Count].sourceMode.pixelFormat = DISPLAYCONFIG_PIXELFORMAT_32BPP;
        Modes[Count].sourceMode.position.x = Display->x;
        Modes[Count].sourceMode.position.y = Display->y;
        Count++;
    }
    Result = pSetDisplayConfig(Count, Paths, Count, Modes, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
    PumpMessages();
    return Result;
}

static BOOL CALLBACK
CollectMonitor(HMONITOR Monitor, HDC Dc, LPRECT Rect, LPARAM Context)
{
    MONITOR_SET *Set = (MONITOR_SET *)Context;

    if (Set->Count == ARRAYSIZE(Set->Handles))
        return FALSE;
    Set->Handles[Set->Count] = Monitor;
    Set->Infos[Set->Count].cbSize = sizeof(Set->Infos[0]);
    ok(GetMonitorInfoW(Monitor, (MONITORINFO *)&Set->Infos[Set->Count]), "an enumerated monitor has no information\n");
    Set->Count++;
    return TRUE;
}

static void
CheckMonitors(PCSTR Step, const LAYOUT *Layout, MONITOR_SET *Set)
{
    ULONG Index, Display, Primaries = 0, Expected;
    RECT Virtual = { 0 };

    ZeroMemory(Set, sizeof(*Set));
    EnumDisplayMonitors(NULL, NULL, CollectMonitor, (LPARAM)Set);
    Expected = (Layout->Displays[DISPLAY_A].On ? 1 : 0) + (Layout->Displays[DISPLAY_B].On ? 1 : 0);
    /* Windows 11 shows a duplicated pair as one monitor, LiberNT as two that cover the same area */
    ok(Set->Count == Expected || (Layout->Duplicated && Set->Count == 1), "%s: %lu monitors, expected %lu\n", Step,
       Set->Count, Expected);
    ok(GetSystemMetrics(SM_CMONITORS) == (INT)Set->Count || Layout->Duplicated, "%s: SM_CMONITORS is %d of %lu\n", Step,
       GetSystemMetrics(SM_CMONITORS), Set->Count);

    for (Index = 0; Index < Set->Count; Index++)
    {
        const MONITORINFOEXW *Info = &Set->Infos[Index];
        RECT Place = { 0 }, Inside;

        if (Info->dwFlags & MONITORINFOF_PRIMARY)
        {
            Primaries++;
            ok(Info->rcMonitor.left == 0 && Info->rcMonitor.top == 0, "%s: the main monitor is at %s\n", Step,
               wine_dbgstr_rect(&Info->rcMonitor));
            ok(Info->rcMonitor.right == GetSystemMetrics(SM_CXSCREEN) &&
               Info->rcMonitor.bottom == GetSystemMetrics(SM_CYSCREEN), "%s: the main monitor is %s, the screen %dx%d\n",
               Step, wine_dbgstr_rect(&Info->rcMonitor), GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
        }
        ok(IntersectRect(&Inside, &Info->rcWork, &Info->rcMonitor) && EqualRect(&Inside, &Info->rcWork),
           "%s: the work area %s leaves its monitor %s\n", Step, wine_dbgstr_rect(&Info->rcWork),
           wine_dbgstr_rect(&Info->rcMonitor));
        UnionRect(&Virtual, &Virtual, &Info->rcMonitor);
        for (Display = 0; Display < 2; Display++)
        {
            if (lstrcmpiW(Info->szDevice, DisplayNames[Display]))
                continue;
            SetRect(&Place, Layout->Displays[Display].x, Layout->Displays[Display].y,
                    Layout->Displays[Display].x + Layout->Displays[Display].Width,
                    Layout->Displays[Display].y + Layout->Displays[Display].Height);
            ok(Layout->Displays[Display].On, "%s: %ls is off and still has a monitor\n", Step, Info->szDevice);
            ok(EqualRect(&Place, &Info->rcMonitor), "%s: %ls is at %s, expected %s\n", Step, Info->szDevice,
               wine_dbgstr_rect(&Info->rcMonitor), wine_dbgstr_rect(&Place));
            ok(((Info->dwFlags & MONITORINFOF_PRIMARY) != 0) == (Display == Layout->Main),
               "%s: %ls has the monitor flags %#lx\n", Step, Info->szDevice, Info->dwFlags);
        }
    }
    ok(Primaries == 1, "%s: %lu main monitors\n", Step, Primaries);
    ok(GetSystemMetrics(SM_XVIRTUALSCREEN) == Virtual.left && GetSystemMetrics(SM_YVIRTUALSCREEN) == Virtual.top &&
       GetSystemMetrics(SM_CXVIRTUALSCREEN) == Virtual.right - Virtual.left &&
       GetSystemMetrics(SM_CYVIRTUALSCREEN) == Virtual.bottom - Virtual.top,
       "%s: the virtual screen is %dx%d at (%d,%d), expected %s\n", Step, GetSystemMetrics(SM_CXVIRTUALSCREEN),
       GetSystemMetrics(SM_CYVIRTUALSCREEN), GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN),
       wine_dbgstr_rect(&Virtual));
}

/* Setting a size without DM_POSITION leaves the display where it is, whatever position is stored for it */
static void
CheckSizeOnly(PCSTR Step, const LAYOUT *Layout, ULONG Display)
{
    DEVMODEW Mode;
    MONITOR_SET Set;
    LONG Result;

    Result = ApplyLayout(Layout);
    ok(Result == ERROR_SUCCESS, "%s: SetDisplayConfig returned %ld\n", Step, Result);
    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
    Mode.dmPelsWidth = Layout->Displays[Display].Width;
    Mode.dmPelsHeight = Layout->Displays[Display].Height;
    Result = ChangeDisplaySettingsExW(DisplayNames[Display], &Mode, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "%s: ChangeDisplaySettingsEx returned %ld\n", Step, Result);
    PumpMessages();
    CheckMonitors(Step, Layout, &Set);
}

static void
CheckPainting(PCSTR Step, const MONITOR_SET *Set)
{
    ULONG Index;

    for (Index = 0; Index < Set->Count; Index++)
    {
        const RECT *Place = &Set->Infos[Index].rcMonitor;
        COLORREF Color;
        HBRUSH Brush;
        RECT Client;
        HWND Wnd;
        HDC Dc;

        Wnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", NULL, WS_POPUP,
                              Place->right - 90, Place->bottom - 90, 64, 64, NULL, NULL, NULL, NULL);
        ok(Wnd != NULL, "%s: CreateWindowEx failed with %lu\n", Step, GetLastError());
        if (Wnd == NULL)
            continue;
        ShowWindow(Wnd, SW_SHOWNOACTIVATE);
        Dc = GetDC(Wnd);
        Brush = CreateSolidBrush(PAINT_COLOR);
        GetClientRect(Wnd, &Client);
        FillRect(Dc, &Client, Brush);
        DeleteObject(Brush);
        Color = GetPixel(Dc, 32, 32);
        ok(Color == PAINT_COLOR, "%s: a window near the corner of %ls at %s reads %#lx\n", Step,
           Set->Infos[Index].szDevice, wine_dbgstr_rect(Place), Color);
        ReleaseDC(Wnd, Dc);
        DestroyWindow(Wnd);
    }
    PumpMessages();
}

/* A sent message is answered even while the taskbar is in the middle of a display change, a posted one only after it */
static void
WaitForShell(void)
{
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL);
    LRESULT State, Wanted;

    if (Tray == NULL)
        return;
    State = SendMessageW(Tray, WM_QUERYUISTATE, 0, 0);
    Wanted = State ^ UISF_HIDEACCEL;
    PostMessageW(Tray, WM_UPDATEUISTATE, MAKEWPARAM((Wanted & UISF_HIDEACCEL) ? UIS_SET : UIS_CLEAR, UISF_HIDEACCEL), 0);
    while (IsWindow(Tray) && SendMessageW(Tray, WM_QUERYUISTATE, 0, 0) != Wanted)
        PumpMessages();
    PumpMessages();
}

static void
CheckWindow(PCSTR Step, PCSTR What, HWND Wnd, const MONITOR_SET *Set)
{
    RECT Window, Client;
    HMONITOR Monitor;
    ULONG Index;

    ok(IsWindow(Wnd), "%s: the %s window is gone\n", Step, What);
    GetWindowRect(Wnd, &Window);
    Monitor = MonitorFromWindow(Wnd, MONITOR_DEFAULTTONULL);
    ok(Monitor != NULL, "%s: the %s window at %s is on no monitor\n", Step, What, wine_dbgstr_rect(&Window));
    for (Index = 0; Index < Set->Count && Set->Handles[Index] != Monitor; Index++)
        ;
    ok(Monitor == NULL || Index < Set->Count, "%s: the %s window is on a monitor nobody enumerates\n", Step, What);
    if (!IsZoomed(Wnd) || Index == Set->Count)
        return;
    GetClientRect(Wnd, &Client);
    ok(Window.left <= Set->Infos[Index].rcWork.left && Window.top <= Set->Infos[Index].rcWork.top &&
       Window.right >= Set->Infos[Index].rcWork.right && Window.bottom >= Set->Infos[Index].rcWork.bottom &&
       Client.right <= Set->Infos[Index].rcMonitor.right - Set->Infos[Index].rcMonitor.left,
       "%s: the %s window covers %s, the work area is %s\n", Step, What, wine_dbgstr_rect(&Window),
       wine_dbgstr_rect(&Set->Infos[Index].rcWork));
}

static UINT
MonitorDpi(HMONITOR Monitor)
{
    UINT DpiX = 0, DpiY = 0;

    return pGetDpiForMonitorInternal(Monitor, 0, &DpiX, &DpiY) && DpiX == DpiY ? DpiX : 0;
}

static ULONG
DisplayOf(const MONITORINFOEXW *Info)
{
    return !lstrcmpiW(Info->szDevice, DisplayNames[DISPLAY_A]) ? DISPLAY_A : DISPLAY_B;
}

static void
CheckScales(PCSTR Step, const LAYOUT *Layout, const MONITOR_SET *Set, HWND Normal, HWND Maximized, HWND Other)
{
    HWND Windows[] = { Normal, Maximized, Other };
    ULONG Index;

    if (ChosenDpi[DISPLAY_A] == 0)
        return;
    for (Index = 0; Index < Set->Count; Index++)
    {
        UINT Chosen = ChosenDpi[DisplayOf(&Set->Infos[Index])], Dpi = MonitorDpi(Set->Handles[Index]);

        ok(Dpi == Chosen, "%s: %ls has %u DPI, its scale was set to %u\n", Step, Set->Infos[Index].szDevice, Dpi, Chosen);
    }
    for (Index = 0; Index < ARRAYSIZE(Windows) && !Layout->Duplicated; Index++)
    {
        UINT Dpi = MonitorDpi(MonitorFromWindow(Windows[Index], MONITOR_DEFAULTTONULL));

        ok(pGetDpiForWindow(Windows[Index]) == Dpi, "%s: window %lu has %u DPI on a monitor with %u\n", Step, Index,
           pGetDpiForWindow(Windows[Index]), Dpi);
    }
}

static void
ChooseScales(UINT DpiA, UINT DpiB)
{
    MONITOR_SET Set = { 0 };
    ULONG Index;

    EnumDisplayMonitors(NULL, NULL, CollectMonitor, (LPARAM)&Set);
    for (Index = 0; Index < Set.Count; Index++)
    {
        UINT Dpi = DisplayOf(&Set.Infos[Index]) == DISPLAY_A ? DpiA : DpiB;

        ok(SetMonitorScale(Set.Handles[Index], Dpi), "%ls refused %u DPI: %lu\n", Set.Infos[Index].szDevice, Dpi,
           GetLastError());
    }
    PumpMessages();
}

static void
CheckPointer(PCSTR Step, const MONITOR_SET *Set)
{
    POINT Cursor = { 0 }, Center;
    ULONG Index;

    ok(GetCursorPos(&Cursor) && MonitorFromPoint(Cursor, MONITOR_DEFAULTTONULL) != NULL,
       "%s: the pointer is at (%ld,%ld), on no monitor\n", Step, Cursor.x, Cursor.y);
    for (Index = 0; Index < Set->Count; Index++)
    {
        Center.x = (Set->Infos[Index].rcMonitor.left + Set->Infos[Index].rcMonitor.right) / 2;
        Center.y = (Set->Infos[Index].rcMonitor.top + Set->Infos[Index].rcMonitor.bottom) / 2;
        ok(SetCursorPos(Center.x, Center.y) && GetCursorPos(&Cursor) && Cursor.x == Center.x && Cursor.y == Center.y,
           "%s: the pointer sent to (%ld,%ld) is at (%ld,%ld)\n", Step, Center.x, Center.y, Cursor.x, Cursor.y);
    }
}

static DWORD WINAPI
OtherThread(LPVOID Context)
{
    OTHER_THREAD *Other = Context;
    MSG Msg;

    if (pSetThreadDpiAwarenessContext != NULL)
        pSetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Other->Window = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW, Other->Place.left + 160,
                                    Other->Place.top + 160, 300, 200, NULL, NULL, NULL, NULL);
    if (Other->Window != NULL)
        ShowWindow(Other->Window, SW_SHOWNOACTIVATE);
    SetEvent(Other->Ready);
    while (Other->Window != NULL && GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    if (Other->Window != NULL)
        DestroyWindow(Other->Window);
    return 0;
}

static DWORD
ProcessOf(PCWSTR Image)
{
    PROCESSENTRY32W Entry;
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    DWORD Id = 0;

    if (Snapshot == INVALID_HANDLE_VALUE)
        return 0;
    Entry.dwSize = sizeof(Entry);
    if (Process32FirstW(Snapshot, &Entry))
    {
        do
        {
            if (!lstrcmpiW(Entry.szExeFile, Image))
                Id = Entry.th32ProcessID;
        } while (Id == 0 && Process32NextW(Snapshot, &Entry));
    }
    CloseHandle(Snapshot);
    return Id;
}

static void
SwitchTo(const LAYOUT *From, const LAYOUT *To, HWND Normal, HWND Maximized, HWND Other)
{
    MONITOR_SET Set;
    CHAR Step[96];
    LONG Result;

    StringCchPrintfA(Step, ARRAYSIZE(Step), "%s -> %s", From->Name, To->Name);
    Result = ApplyLayout(To);
    ok(Result == ERROR_SUCCESS, "%s: SetDisplayConfig returned %ld\n", Step, Result);
    if (Result != ERROR_SUCCESS)
        return;
    WaitForShell();
    SendMessageW(Other, WM_NULL, 0, 0);
    CheckMonitors(Step, To, &Set);
    CheckWindow(Step, "normal", Normal, &Set);
    CheckWindow(Step, "maximized", Maximized, &Set);
    CheckWindow(Step, "other thread's", Other, &Set);
    ok(IsZoomed(Maximized), "%s: the maximized window is no longer maximized\n", Step);
    CheckScales(Step, To, &Set, Normal, Maximized, Other);
    CheckPainting(Step, &Set);
    CheckPointer(Step, &Set);
}

static void
RunSequence(LAYOUT *Layouts, ULONG Count, UINT DpiA, UINT DpiB)
{
    HMODULE User32 = GetModuleHandleW(L"user32.dll");
    DISPLAYCONFIG_PATH_INFO *Original;
    DISPLAYCONFIG_MODE_INFO *OriginalModes;
    UINT32 OriginalCount, OriginalModeCount;
    DWORD Compositor, Shell, GdiBefore = 0, UserBefore = 0, GdiAfter = 0, UserAfter = 0, ThreadId;
    HWND Normal = NULL, Maximized = NULL, Tray;
    OTHER_THREAD Other = { 0 };
    HANDLE Thread = NULL;
    const LAYOUT *At = &Layouts[0];
    const LAYOUT_DISPLAY *Start = &Layouts[0].Displays[DISPLAY_B];
    UINT SavedDpi[2] = { 0 };
    ULONG Round, First, Second;
    POINT Pointer;
    LONG Result;

    pGetDisplayConfigBufferSizes = (void *)GetProcAddress(User32, "GetDisplayConfigBufferSizes");
    pQueryDisplayConfig = (void *)GetProcAddress(User32, "QueryDisplayConfig");
    pDisplayConfigGetDeviceInfo = (void *)GetProcAddress(User32, "DisplayConfigGetDeviceInfo");
    pSetDisplayConfig = (void *)GetProcAddress(User32, "SetDisplayConfig");
    pSetThreadDpiAwarenessContext = (void *)GetProcAddress(User32, "SetThreadDpiAwarenessContext");
    pGetDpiForMonitorInternal = (void *)GetProcAddress(User32, "GetDpiForMonitorInternal");
    pGetDpiForWindow = (void *)GetProcAddress(User32, "GetDpiForWindow");
    if (DpiA != 0 && (!pGetDpiForMonitorInternal || !is_reactos() || !pGetDpiForWindow))
    {
        skip("no way to choose a monitor's scale\n");
        return;
    }
    if (pGetDisplayConfigBufferSizes == NULL || pQueryDisplayConfig == NULL || pDisplayConfigGetDeviceInfo == NULL ||
        pSetDisplayConfig == NULL)
    {
        skip("no display configuration API\n");
        return;
    }
    if (pSetThreadDpiAwarenessContext != NULL)
        pSetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (!FindDisplays())
    {
        skip("the test needs two connected displays\n");
        return;
    }
    if (!QueryPaths(QDC_ONLY_ACTIVE_PATHS, &Original, &OriginalCount, &OriginalModes, &OriginalModeCount))
        return;
    GetCursorPos(&Pointer);
    Compositor = ProcessOf(L"dwm.exe");
    Shell = ProcessOf(L"explorer.exe");
    Tray = FindWindowW(L"Shell_TrayWnd", NULL);

    for (First = Count; First-- > 0;)
    {
        Result = ApplyLayout(&Layouts[First]);
        Layouts[First].Usable = Result == ERROR_SUCCESS;
        if (Layouts[First].Duplicated && !Layouts[First].Usable)
            skip("the displays cannot be duplicated from two sources: %ld\n", Result);
        else
            ok(Result == ERROR_SUCCESS, "%s: SetDisplayConfig returned %ld\n", Layouts[First].Name, Result);
    }
    if (!Layouts[0].Usable)
        goto Restore;
    if (DpiA != 0)
    {
        MONITOR_SET Set = { 0 };

        EnumDisplayMonitors(NULL, NULL, CollectMonitor, (LPARAM)&Set);
        for (First = 0; First < Set.Count; First++)
            SavedDpi[DisplayOf(&Set.Infos[First])] = MonitorDpi(Set.Handles[First]);
        ChooseScales(DpiA, DpiB);
        ChosenDpi[DISPLAY_A] = DpiA;
        ChosenDpi[DISPLAY_B] = DpiB;
    }

    SetRect(&Other.Place, Start->x, Start->y, Start->x + Start->Width, Start->y + Start->Height);
    Other.Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, OtherThread, &Other, 0, &ThreadId);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (Thread == NULL)
        goto Restore;
    WaitForSingleObject(Other.Ready, INFINITE);
    Normal = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, Start->x + 100,
                             Start->y + 100, 300, 200, NULL, NULL, NULL, NULL);
    Maximized = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW, Start->x + 120, Start->y + 120, 300, 200,
                                NULL, NULL, NULL, NULL);
    ok(Normal != NULL && Maximized != NULL && Other.Window != NULL, "CreateWindowEx failed with %lu\n", GetLastError());
    if (Normal == NULL || Maximized == NULL || Other.Window == NULL)
        goto Restore;
    ShowWindow(Maximized, SW_SHOWMAXIMIZED);
    PumpMessages();

    SwitchTo(At, At, Normal, Maximized, Other.Window);
    /* The first round also loads what the windows draw with, so only the second one shows what a switch leaves */
    for (Round = 0; Round < 2; Round++)
    {
        GdiBefore = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
        UserBefore = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
        for (First = 0; First < Count; First++)
        {
            if (!Layouts[First].Usable)
                continue;
            if (At != &Layouts[First])
                SwitchTo(At, &Layouts[First], Normal, Maximized, Other.Window);
            At = &Layouts[First];
            for (Second = First + 1; Second < Count; Second++)
            {
                if (!Layouts[Second].Usable)
                    continue;
                SwitchTo(At, &Layouts[Second], Normal, Maximized, Other.Window);
                SwitchTo(&Layouts[Second], At, Normal, Maximized, Other.Window);
            }
        }
        SwitchTo(At, &Layouts[0], Normal, Maximized, Other.Window);
        At = &Layouts[0];
        GdiAfter = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
        UserAfter = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
    }
    ok(GdiAfter == GdiBefore, "%lu GDI objects after the switches, %lu before\n", GdiAfter, GdiBefore);
    ok(UserAfter == UserBefore, "%lu user objects after the switches, %lu before\n", UserAfter, UserBefore);
    CheckSizeOnly("size of B on the left", &Layouts[1], DISPLAY_B);
    CheckSizeOnly("size of A beside the main B", &Layouts[3], DISPLAY_A);

Restore:
    if (ChosenDpi[DISPLAY_A] != 0)
    {
        ApplyLayout(&Layouts[0]);
        ChosenDpi[DISPLAY_A] = ChosenDpi[DISPLAY_B] = 0;
        ChooseScales(SavedDpi[DISPLAY_A], SavedDpi[DISPLAY_B]);
    }
    if (Normal != NULL)
        DestroyWindow(Normal);
    if (Maximized != NULL)
        DestroyWindow(Maximized);
    if (Thread != NULL)
    {
        PostThreadMessageW(ThreadId, WM_QUIT, 0, 0);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
    if (Other.Ready != NULL)
        CloseHandle(Other.Ready);
    Result = pSetDisplayConfig(OriginalCount, Original, OriginalModeCount, OriginalModes,
                               SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
    ok(Result == ERROR_SUCCESS, "restoring the displays returned %ld\n", Result);
    FreePaths(Original, OriginalModes);
    PumpMessages();
    SetCursorPos(Pointer.x, Pointer.y);
    ok(ProcessOf(L"dwm.exe") == Compositor, "the compositor %lu was replaced by %lu\n", Compositor, ProcessOf(L"dwm.exe"));
    ok(ProcessOf(L"explorer.exe") == Shell, "the shell %lu was replaced by %lu\n", Shell, ProcessOf(L"explorer.exe"));
    ok(FindWindowW(L"Shell_TrayWnd", NULL) == Tray, "the taskbar %p was replaced by %p\n", Tray,
       FindWindowW(L"Shell_TrayWnd", NULL));
}

START_TEST(MonitorSequence)
{
    LAYOUT Layouts[] =
    {
        { "B right", DISPLAY_A, FALSE, TRUE, { { TRUE, 0, 0, 1024, 768 }, { TRUE, 1024, 0, 1024, 768 } } },
        { "B left", DISPLAY_A, FALSE, TRUE, { { TRUE, 0, 0, 1024, 768 }, { TRUE, -1024, 0, 1024, 768 } } },
        { "B above", DISPLAY_A, FALSE, TRUE, { { TRUE, 0, 0, 1024, 768 }, { TRUE, 0, -768, 1024, 768 } } },
        { "B main", DISPLAY_B, FALSE, TRUE, { { TRUE, 1024, 0, 1024, 768 }, { TRUE, 0, 0, 1024, 768 } } },
        { "duplicated", DISPLAY_A, TRUE, TRUE, { { TRUE, 0, 0, 1024, 768 }, { TRUE, 0, 0, 1024, 768 } } },
        { "only A", DISPLAY_A, FALSE, TRUE, { { TRUE, 0, 0, 1024, 768 }, { FALSE } } },
        { "only B", DISPLAY_B, FALSE, TRUE, { { FALSE }, { TRUE, 0, 0, 1024, 768 } } },
        { "B smaller", DISPLAY_A, FALSE, TRUE, { { TRUE, 0, 0, 1024, 768 }, { TRUE, 1024, 0, 800, 600 } } },
        { "A smaller", DISPLAY_A, FALSE, TRUE, { { TRUE, 0, 0, 800, 600 }, { TRUE, 800, 0, 1024, 768 } } },
    };

    RunSequence(Layouts, ARRAYSIZE(Layouts), 0, 0);
}

START_TEST(MonitorMixedModes)
{
    LAYOUT Layouts[] =
    {
        { "small B low right", DISPLAY_A, FALSE, TRUE, { { TRUE, 0, 0, 1920, 1080 }, { TRUE, 1920, 360, 1280, 720 } } },
        { "tall B high left", DISPLAY_A, FALSE, TRUE, { { TRUE, 0, 0, 1280, 800 }, { TRUE, -1280, -224, 1280, 1024 } } },
        { "wide B above", DISPLAY_A, FALSE, TRUE, { { TRUE, 0, 0, 1024, 768 }, { TRUE, -448, -1080, 1920, 1080 } } },
        { "small A low right", DISPLAY_B, FALSE, TRUE, { { TRUE, 1920, 480, 800, 600 }, { TRUE, 0, 0, 1920, 1080 } } },
        { "wide B below", DISPLAY_A, FALSE, TRUE, { { TRUE, 0, 0, 1280, 1024 }, { TRUE, 200, 1024, 1600, 900 } } },
        { "duplicated", DISPLAY_A, TRUE, TRUE, { { TRUE, 0, 0, 1280, 800 }, { TRUE, 0, 0, 1280, 800 } } },
        { "only a wide A", DISPLAY_A, FALSE, TRUE, { { TRUE, 0, 0, 1920, 1080 }, { FALSE } } },
        { "only a small B", DISPLAY_B, FALSE, TRUE, { { FALSE }, { TRUE, 0, 0, 800, 600 } } },
    };

    RunSequence(Layouts, ARRAYSIZE(Layouts), 0, 0);
}

START_TEST(MonitorMixedScales)
{
    LAYOUT Layouts[] =
    {
        { "small B low right", DISPLAY_A, FALSE, TRUE, { { TRUE, 0, 0, 1920, 1080 }, { TRUE, 1920, 360, 1280, 720 } } },
        { "tall B high left", DISPLAY_A, FALSE, TRUE, { { TRUE, 0, 0, 1280, 800 }, { TRUE, -1280, -224, 1280, 1024 } } },
        { "wide B above", DISPLAY_A, FALSE, TRUE, { { TRUE, 0, 0, 1024, 768 }, { TRUE, -448, -1080, 1920, 1080 } } },
        { "small A low right", DISPLAY_B, FALSE, TRUE, { { TRUE, 1920, 480, 800, 600 }, { TRUE, 0, 0, 1920, 1080 } } },
        { "wide B below", DISPLAY_A, FALSE, TRUE, { { TRUE, 0, 0, 1280, 1024 }, { TRUE, 200, 1024, 1600, 900 } } },
        { "duplicated", DISPLAY_A, TRUE, TRUE, { { TRUE, 0, 0, 1280, 800 }, { TRUE, 0, 0, 1280, 800 } } },
        { "only a wide A", DISPLAY_A, FALSE, TRUE, { { TRUE, 0, 0, 1920, 1080 }, { FALSE } } },
        { "only a small B", DISPLAY_B, FALSE, TRUE, { { FALSE }, { TRUE, 0, 0, 800, 600 } } },
    };

    RunSequence(Layouts, ARRAYSIZE(Layouts), 144, 96);
}
