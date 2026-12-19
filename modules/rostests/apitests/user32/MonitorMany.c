/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Rows, columns and subsets of three or more displays, each of them as the main one
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <strsafe.h>

#define MAX_DISPLAYS 4
#define PAINT_COLOR RGB(0xA0, 0x40, 0x20)

typedef enum _ARRANGEMENT
{
    ArrangeRow,
    ArrangeColumn,
    ArrangeStairs,
    ArrangementCount
} ARRANGEMENT;

typedef struct _MONITOR_SET
{
    ULONG Count;
    HMONITOR Handles[2 * MAX_DISPLAYS];
    MONITORINFOEXW Infos[2 * MAX_DISPLAYS];
} MONITOR_SET;

static const SIZE Sizes[MAX_DISPLAYS] = { { 1280, 1024 }, { 800, 600 }, { 1920, 1080 }, { 1024, 768 } };
static const CHAR *const ArrangementNames[ArrangementCount] = { "row", "column", "stairs" };

static LONG (WINAPI *pGetDisplayConfigBufferSizes)(UINT32, UINT32 *, UINT32 *);
static LONG (WINAPI *pQueryDisplayConfig)(UINT32, UINT32 *, DISPLAYCONFIG_PATH_INFO *, UINT32 *,
                                          DISPLAYCONFIG_MODE_INFO *, DISPLAYCONFIG_TOPOLOGY_ID *);
static LONG (WINAPI *pDisplayConfigGetDeviceInfo)(DISPLAYCONFIG_DEVICE_INFO_HEADER *);
static LONG (WINAPI *pSetDisplayConfig)(UINT32, DISPLAYCONFIG_PATH_INFO *, UINT32, DISPLAYCONFIG_MODE_INFO *, UINT32);
static DPI_AWARENESS_CONTEXT (WINAPI *pSetThreadDpiAwarenessContext)(DPI_AWARENESS_CONTEXT);

static DISPLAYCONFIG_PATH_INFO DisplayPaths[MAX_DISPLAYS];
static WCHAR DisplayNames[MAX_DISPLAYS][CCHDEVICENAME];
static ULONG DisplayCount;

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
AlreadyFound(const DISPLAYCONFIG_PATH_INFO *Path)
{
    ULONG Index;

    for (Index = 0; Index < DisplayCount; Index++)
    {
        if (SameEnd(Path->sourceInfo.adapterId, Path->sourceInfo.id, DisplayPaths[Index].sourceInfo.adapterId,
                    DisplayPaths[Index].sourceInfo.id) ||
            SameEnd(Path->targetInfo.adapterId, Path->targetInfo.id, DisplayPaths[Index].targetInfo.adapterId,
                    DisplayPaths[Index].targetInfo.id))
            return TRUE;
    }
    return FALSE;
}

static void
FindDisplays(void)
{
    DISPLAYCONFIG_SOURCE_DEVICE_NAME Source;
    DISPLAYCONFIG_PATH_INFO *Paths;
    DISPLAYCONFIG_MODE_INFO *Modes;
    UINT32 PathCount, ModeCount, Path;
    ULONG Pass;

    if (!QueryPaths(QDC_ALL_PATHS, &Paths, &PathCount, &Modes, &ModeCount))
        return;
    for (Pass = 0; Pass < 2; Pass++)
    {
        for (Path = 0; Path < PathCount && DisplayCount < MAX_DISPLAYS; Path++)
        {
            BOOL Active = (Paths[Path].flags & DISPLAYCONFIG_PATH_ACTIVE) != 0;

            if (Active != (Pass == 0) || !Paths[Path].targetInfo.targetAvailable || AlreadyFound(&Paths[Path]))
                continue;
            ZeroMemory(&Source, sizeof(Source));
            Source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
            Source.header.size = sizeof(Source);
            Source.header.adapterId = Paths[Path].sourceInfo.adapterId;
            Source.header.id = Paths[Path].sourceInfo.id;
            if (pDisplayConfigGetDeviceInfo(&Source.header) != ERROR_SUCCESS)
                continue;
            lstrcpynW(DisplayNames[DisplayCount], Source.viewGdiDeviceName, CCHDEVICENAME);
            DisplayPaths[DisplayCount++] = Paths[Path];
        }
    }
    FreePaths(Paths, Modes);
}

static void
PlaceDisplays(ULONG Mask, ULONG Main, ARRANGEMENT Arrangement, RECT *Places)
{
    LONG x = 0, y = 0;
    ULONG Index;

    for (Index = 0; Index < DisplayCount; Index++)
    {
        SetRectEmpty(&Places[Index]);
        if (!(Mask & (1u << Index)))
            continue;
        SetRect(&Places[Index], x, y, x + Sizes[Index].cx, y + Sizes[Index].cy);
        if (Arrangement == ArrangeRow)
            x += Sizes[Index].cx;
        else if (Arrangement == ArrangeColumn)
            y += Sizes[Index].cy;
        else
        {
            x += Sizes[Index].cx;
            y += Sizes[Index].cy / 2;
        }
    }
    x = Places[Main].left;
    y = Places[Main].top;
    for (Index = 0; Index < DisplayCount; Index++)
    {
        if (Mask & (1u << Index))
            OffsetRect(&Places[Index], -x, -y);
    }
}

static LONG
ApplyPlaces(ULONG Mask, ULONG Main, const RECT *Places)
{
    DISPLAYCONFIG_PATH_INFO Paths[MAX_DISPLAYS];
    DISPLAYCONFIG_MODE_INFO Modes[MAX_DISPLAYS];
    UINT32 Count = 0;
    ULONG Turn;
    LONG Result;

    ZeroMemory(Modes, sizeof(Modes));
    for (Turn = 0; Turn < DisplayCount; Turn++)
    {
        ULONG Index = (Main + Turn) % DisplayCount;

        if (!(Mask & (1u << Index)))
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
        Modes[Count].sourceMode.width = Sizes[Index].cx;
        Modes[Count].sourceMode.height = Sizes[Index].cy;
        Modes[Count].sourceMode.pixelFormat = DISPLAYCONFIG_PIXELFORMAT_32BPP;
        Modes[Count].sourceMode.position.x = Places[Index].left;
        Modes[Count].sourceMode.position.y = Places[Index].top;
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
CheckPainting(PCSTR Step, const MONITORINFOEXW *Info)
{
    const RECT *Place = &Info->rcMonitor;
    COLORREF Color;
    HBRUSH Brush;
    RECT Client;
    HWND Wnd;
    HDC Dc;

    Wnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", NULL, WS_POPUP,
                          Place->right - 64, Place->top, 64, 64, NULL, NULL, NULL, NULL);
    ok(Wnd != NULL, "%s: CreateWindowEx failed with %lu\n", Step, GetLastError());
    if (Wnd == NULL)
        return;
    ShowWindow(Wnd, SW_SHOWNOACTIVATE);
    Dc = GetDC(Wnd);
    Brush = CreateSolidBrush(PAINT_COLOR);
    GetClientRect(Wnd, &Client);
    FillRect(Dc, &Client, Brush);
    DeleteObject(Brush);
    Color = GetPixel(Dc, 63, 0);
    ok(Color == PAINT_COLOR, "%s: a window in the corner of %ls at %s reads %#lx\n", Step, Info->szDevice,
       wine_dbgstr_rect(Place), Color);
    ReleaseDC(Wnd, Dc);
    DestroyWindow(Wnd);
}

static void
CheckDesktop(PCSTR Step, ULONG Mask, ULONG Main, const RECT *Places, HWND Window)
{
    MONITOR_SET Set = { 0 };
    ULONG Index, Display, Expected = 0, Seen = 0;
    RECT Virtual = { 0 }, Place;

    EnumDisplayMonitors(NULL, NULL, CollectMonitor, (LPARAM)&Set);
    for (Display = 0; Display < DisplayCount; Display++)
        Expected += (Mask >> Display) & 1;
    ok(Set.Count == Expected, "%s: %lu monitors, expected %lu\n", Step, Set.Count, Expected);
    ok(GetSystemMetrics(SM_CMONITORS) == (INT)Expected, "%s: SM_CMONITORS is %d\n", Step, GetSystemMetrics(SM_CMONITORS));
    for (Index = 0; Index < Set.Count; Index++)
    {
        const MONITORINFOEXW *Info = &Set.Infos[Index];
        POINT Cursor = { (Info->rcMonitor.left + Info->rcMonitor.right) / 2,
                         (Info->rcMonitor.top + Info->rcMonitor.bottom) / 2 }, Now = { 0 };

        for (Display = 0; Display < DisplayCount && lstrcmpiW(Info->szDevice, DisplayNames[Display]); Display++)
            ;
        ok(Display < DisplayCount && (Mask & (1u << Display)), "%s: %ls should have no monitor\n", Step, Info->szDevice);
        if (Display == DisplayCount)
            continue;
        ok(!(Seen & (1u << Display)), "%s: %ls has two monitors\n", Step, Info->szDevice);
        Seen |= 1u << Display;
        ok(EqualRect(&Info->rcMonitor, &Places[Display]), "%s: %ls is at %s, expected %s\n", Step, Info->szDevice,
           wine_dbgstr_rect(&Info->rcMonitor), wine_dbgstr_rect(&Places[Display]));
        ok(((Info->dwFlags & MONITORINFOF_PRIMARY) != 0) == (Display == Main), "%s: %ls has the monitor flags %#lx\n",
           Step, Info->szDevice, Info->dwFlags);
        UnionRect(&Virtual, &Virtual, &Info->rcMonitor);
        ok(MonitorFromPoint(Cursor, MONITOR_DEFAULTTONULL) == Set.Handles[Index], "%s: the middle of %ls is elsewhere\n",
           Step, Info->szDevice);
        ok(SetCursorPos(Cursor.x, Cursor.y) && GetCursorPos(&Now) && Now.x == Cursor.x && Now.y == Cursor.y,
           "%s: the pointer sent to (%ld,%ld) is at (%ld,%ld)\n", Step, Cursor.x, Cursor.y, Now.x, Now.y);
        CheckPainting(Step, Info);
    }
    ok(GetSystemMetrics(SM_XVIRTUALSCREEN) == Virtual.left && GetSystemMetrics(SM_YVIRTUALSCREEN) == Virtual.top &&
       GetSystemMetrics(SM_CXVIRTUALSCREEN) == Virtual.right - Virtual.left &&
       GetSystemMetrics(SM_CYVIRTUALSCREEN) == Virtual.bottom - Virtual.top, "%s: the virtual screen is %dx%d at (%d,%d)\n",
       Step, GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN),
       GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN));
    GetWindowRect(Window, &Place);
    ok(MonitorFromWindow(Window, MONITOR_DEFAULTTONULL) != NULL, "%s: the window at %s is on no monitor\n", Step,
       wine_dbgstr_rect(&Place));
    PumpMessages();
}

START_TEST(MonitorMany)
{
    HMODULE User32 = GetModuleHandleW(L"user32.dll");
    DISPLAYCONFIG_PATH_INFO *Original;
    DISPLAYCONFIG_MODE_INFO *OriginalModes;
    UINT32 OriginalCount, OriginalModeCount;
    RECT Places[MAX_DISPLAYS];
    ULONG Mask, Main, All, Last;
    ARRANGEMENT Arrangement;
    POINT Pointer;
    CHAR Step[64];
    HWND Window;
    LONG Result;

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
    FindDisplays();
    if (DisplayCount < 3)
    {
        skip("the test needs three connected displays, there are %lu\n", DisplayCount);
        return;
    }
    if (!QueryPaths(QDC_ONLY_ACTIVE_PATHS, &Original, &OriginalCount, &OriginalModes, &OriginalModeCount))
        return;
    GetCursorPos(&Pointer);
    Window = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 60, 60, 300, 200, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowEx failed with %lu\n", GetLastError());

    All = (1u << DisplayCount) - 1;
    for (Arrangement = 0; Arrangement < ArrangementCount; Arrangement++)
    {
        for (Mask = All; Mask > 0; Mask--)
        {
            for (Main = 0; Main < DisplayCount; Main++)
            {
                if (!(Mask & (1u << Main)) || (Arrangement != ArrangeRow && (Mask & (Mask - 1)) == 0))
                    continue;
                StringCchPrintfA(Step, ARRAYSIZE(Step), "%s of displays %#lx, main %lu", ArrangementNames[Arrangement],
                                 Mask, Main);
                PlaceDisplays(Mask, Main, Arrangement, Places);
                Result = ApplyPlaces(Mask, Main, Places);
                ok(Result == ERROR_SUCCESS, "%s: SetDisplayConfig returned %ld\n", Step, Result);
                if (Result != ERROR_SUCCESS)
                    continue;
                CheckDesktop(Step, Mask, Main, Places, Window);
                for (Last = DisplayCount; Last-- > 0 && !(Mask & (1u << Last));)
                    ;
                SetWindowPos(Window, NULL, Places[Last].left + 60, Places[Last].top + 60, 0, 0,
                             SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
        }
    }

    if (Window != NULL)
        DestroyWindow(Window);
    Result = pSetDisplayConfig(OriginalCount, Original, OriginalModeCount, OriginalModes,
                               SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
    ok(Result == ERROR_SUCCESS, "restoring the displays returned %ld\n", Result);
    FreePaths(Original, OriginalModes);
    PumpMessages();
    SetCursorPos(Pointer.x, Pointer.y);
}
