/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the DPI of each monitor
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <winreg.h>
#include "monitorscale.h"

static BOOL (WINAPI *pGetDpiForMonitorInternal)(HMONITOR, UINT, UINT *, UINT *);
static DPI_AWARENESS_CONTEXT (WINAPI *pSetThreadDpiAwarenessContext)(DPI_AWARENESS_CONTEXT);
static UINT (WINAPI *pGetDpiForSystem)(VOID);
static UINT (WINAPI *pGetDpiForWindow)(HWND);

static UINT DpiChangedCount;
static WPARAM DpiChangedWParam;
static RECT DpiChangedRect;
static UINT DpiInHandler;

static UINT
MonitorDpiAs(HMONITOR Monitor, DPI_AWARENESS_CONTEXT Context)
{
    DPI_AWARENESS_CONTEXT Old = pSetThreadDpiAwarenessContext(Context);
    UINT DpiX = 0, DpiY = 0;

    ok(Old != NULL, "setting the thread awareness failed\n");
    ok(pGetDpiForMonitorInternal(Monitor, 0, &DpiX, &DpiY), "the monitor DPI query failed: %lu\n", GetLastError());
    ok(DpiX == DpiY, "the monitor DPI is %ux%u\n", DpiX, DpiY);
    pSetThreadDpiAwarenessContext(Old);
    return DpiX;
}

static UINT
CurrentMonitorDpi(HMONITOR Monitor)
{
    return MonitorDpiAs(Monitor, DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
}

#define DPI_LOG_MAX 32

static struct
{
    HWND hWnd;
    UINT Msg;
    WPARAM wParam;
    LPARAM lParam;
} DpiLog[DPI_LOG_MAX];
static ULONG DpiLogCount;

static LONG
DpiLogIndex(HWND hWnd, UINT Msg)
{
    ULONG Index;

    for (Index = 0; Index < DpiLogCount; Index++)
    {
        if (DpiLog[Index].hWnd == hWnd && DpiLog[Index].Msg == Msg)
            return (LONG)Index;
    }
    return -1;
}

static LRESULT CALLBACK
DpiWndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if ((Msg == WM_DPICHANGED || Msg == WM_DPICHANGED_BEFOREPARENT || Msg == WM_DPICHANGED_AFTERPARENT) &&
        DpiLogCount < DPI_LOG_MAX)
    {
        DpiLog[DpiLogCount].hWnd = hWnd;
        DpiLog[DpiLogCount].Msg = Msg;
        DpiLog[DpiLogCount].wParam = wParam;
        DpiLog[DpiLogCount++].lParam = lParam;
    }
    if (Msg == WM_DPICHANGED)
    {
        DpiChangedCount++;
        DpiChangedWParam = wParam;
        DpiChangedRect = *(const RECT *)lParam;
        DpiInHandler = pGetDpiForWindow(hWnd);
        return 0;
    }
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static HWND
CreateDpiWindow(DPI_AWARENESS_CONTEXT Context, HWND Parent)
{
    DPI_AWARENESS_CONTEXT Old = pSetThreadDpiAwarenessContext(Context);
    HWND hWnd = CreateWindowExW(0, L"MonitorDpiTest", NULL,
                                Parent ? WS_CHILD | WS_VISIBLE : WS_POPUP | WS_VISIBLE,
                                0, 0, Parent ? 40 : 200, Parent ? 20 : 100, Parent, NULL,
                                GetModuleHandleW(NULL), NULL);

    ok(hWnd != NULL, "creating a window failed: %lu\n", GetLastError());
    pSetThreadDpiAwarenessContext(Old);
    return hWnd;
}

static VOID
TestDescendantDpi(HMONITOR Monitor, UINT Saved, UINT Chosen, DPI_AWARENESS_CONTEXT Context, BOOL Told)
{
    static const UINT Messages[2] = { WM_DPICHANGED_BEFOREPARENT, WM_DPICHANGED_AFTERPARENT };
    LONG First, Second, Grandchild, Top;
    WNDCLASSW Class = { 0 };
    HWND Windows[4] = { NULL };
    ULONG Index;

    Class.lpfnWndProc = DpiWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MonitorDpiTest";
    RegisterClassW(&Class);
    Windows[0] = CreateDpiWindow(Context, NULL);
    if (Windows[0])
        Windows[1] = CreateDpiWindow(Context, Windows[0]);
    if (Windows[1])
        Windows[2] = CreateDpiWindow(Context, Windows[1]);
    if (Windows[2])
        Windows[3] = CreateDpiWindow(Context, Windows[0]);
    if (Windows[3])
    {
        DpiLogCount = 0;
        ok(SetMonitorScale(Monitor, Chosen), "choosing %u DPI failed: %lu\n", Chosen, GetLastError());
        ok(DpiLogCount == (Told ? 7 : 1), "the windows got %lu DPI messages\n", DpiLogCount);
        Top = DpiLogIndex(Windows[0], WM_DPICHANGED);
        ok(Top == (Told ? 3 : 0), "the top-level window was told as number %ld\n", Top);
        for (Index = 0; Index < ARRAYSIZE(Messages); Index++)
        {
            First = DpiLogIndex(Windows[1], Messages[Index]);
            Grandchild = DpiLogIndex(Windows[2], Messages[Index]);
            Second = DpiLogIndex(Windows[3], Messages[Index]);
            ok(DpiLogIndex(Windows[0], Messages[Index]) == -1, "the top-level window got message %#x\n", Messages[Index]);
            if (!Told)
            {
                ok(First == -1 && Grandchild == -1 && Second == -1, "message %#x came as number %ld, %ld, %ld\n",
                   Messages[Index], First, Grandchild, Second);
                continue;
            }
            ok(First != -1 && Grandchild != -1 && Second != -1, "message %#x came as number %ld, %ld, %ld\n",
               Messages[Index], First, Grandchild, Second);
            if (Messages[Index] == WM_DPICHANGED_BEFOREPARENT)
                ok(Grandchild < First && First < Top && Second < Top, "before the parent the order is %ld, %ld, %ld, parent %ld\n",
                   Grandchild, First, Second, Top);
            else
                ok(Top < First && First < Grandchild && Top < Second, "after the parent the order is %ld, %ld, %ld, parent %ld\n",
                   First, Grandchild, Second, Top);
        }
        for (Index = 0; Index < DpiLogCount; Index++)
        {
            ok(DpiLog[Index].Msg == WM_DPICHANGED || (DpiLog[Index].wParam == 0 && DpiLog[Index].lParam == 0),
               "message %#x has the parameters %Ix, %Ix\n", DpiLog[Index].Msg, DpiLog[Index].wParam,
               (WPARAM)DpiLog[Index].lParam);
        }
        ok(SetMonitorScale(Monitor, Saved), "restoring %u DPI failed: %lu\n", Saved, GetLastError());
    }
    if (Windows[0])
        DestroyWindow(Windows[0]);
    UnregisterClassW(L"MonitorDpiTest", GetModuleHandleW(NULL));
}

static VOID
TestWindowDpi(HMONITOR Monitor, UINT Saved, UINT Chosen, UINT SystemDpi)
{
    WNDCLASSW Class = { 0 };
    HWND Aware, Child, SystemAware;

    Class.lpfnWndProc = DpiWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MonitorDpiTest";
    RegisterClassW(&Class);
    Aware = CreateDpiWindow(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2, NULL);
    Child = CreateDpiWindow(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2, Aware);
    SystemAware = CreateDpiWindow(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE, NULL);
    if (!Aware || !Child || !SystemAware)
        goto Done;
    ok(MonitorFromWindow(Aware, MONITOR_DEFAULTTONULL) == Monitor, "the window is not on the monitor whose scale changes\n");
    ok(pGetDpiForWindow(Aware) == Saved, "a per-monitor-aware window has %u DPI on a %u DPI monitor\n", pGetDpiForWindow(Aware), Saved);

    DpiChangedCount = 0;
    ok(SetMonitorScale(Monitor, Chosen), "choosing %u DPI failed: %lu\n", Chosen, GetLastError());
    ok(DpiChangedCount == 1, "the window was told %u times about the monitor's new scale\n", DpiChangedCount);
    ok(LOWORD(DpiChangedWParam) == Chosen && HIWORD(DpiChangedWParam) == Chosen,
       "WM_DPICHANGED gave %ux%u DPI, chose %u\n", LOWORD(DpiChangedWParam), HIWORD(DpiChangedWParam), Chosen);
    ok(DpiChangedRect.right - DpiChangedRect.left == MulDiv(200, Chosen, Saved) &&
       DpiChangedRect.bottom - DpiChangedRect.top == MulDiv(100, Chosen, Saved),
       "the suggested size is %ldx%ld\n", DpiChangedRect.right - DpiChangedRect.left, DpiChangedRect.bottom - DpiChangedRect.top);
    ok(DpiInHandler == Chosen, "during WM_DPICHANGED the window has %u DPI\n", DpiInHandler);
    ok(pGetDpiForWindow(Aware) == Chosen, "the window has %u DPI after the change to %u\n", pGetDpiForWindow(Aware), Chosen);
    ok(pGetDpiForWindow(Child) == Chosen, "a child window has %u DPI after the change to %u\n", pGetDpiForWindow(Child), Chosen);
    ok(pGetDpiForWindow(SystemAware) == SystemDpi, "a system-aware window has %u DPI\n", pGetDpiForWindow(SystemAware));

    DpiChangedCount = 0;
    ok(SetMonitorScale(Monitor, Saved), "restoring %u DPI failed: %lu\n", Saved, GetLastError());
    ok(DpiChangedCount == 1 && LOWORD(DpiChangedWParam) == Saved,
       "restoring told the window %u times, last %u DPI\n", DpiChangedCount, LOWORD(DpiChangedWParam));
    ok(pGetDpiForWindow(Aware) == Saved, "the window has %u DPI after restoring %u\n", pGetDpiForWindow(Aware), Saved);

    DpiChangedCount = 0;
    ok(SetMonitorScale(Monitor, Saved), "choosing the same %u DPI failed: %lu\n", Saved, GetLastError());
    ok(DpiChangedCount == 0, "the same scale told the window %u times\n", DpiChangedCount);

Done:
    if (SystemAware)
        DestroyWindow(SystemAware);
    if (Aware)
        DestroyWindow(Aware);
    UnregisterClassW(L"MonitorDpiTest", GetModuleHandleW(NULL));
}

typedef struct _MONITOR_PAIR
{
    HMONITOR Monitor[2];
    RECT Rect[2];
    WCHAR Device[2][CCHDEVICENAME];
    ULONG Count;
} MONITOR_PAIR;

static BOOL CALLBACK
FindApartMonitor(HMONITOR Monitor, HDC hdc, LPRECT Rect, LPARAM Param)
{
    MONITOR_PAIR *Pair = (MONITOR_PAIR *)Param;
    MONITORINFOEXW Info;
    RECT Overlap;

    Info.cbSize = sizeof(Info);
    if (!GetMonitorInfoW(Monitor, (MONITORINFO *)&Info))
        return TRUE;
    if (Pair->Count == 1 && (IntersectRect(&Overlap, &Pair->Rect[0], &Info.rcMonitor) || LargestMonitorScale(Monitor) < 120))
        return TRUE;
    Pair->Monitor[Pair->Count] = Monitor;
    Pair->Rect[Pair->Count] = Info.rcMonitor;
    lstrcpynW(Pair->Device[Pair->Count], Info.szDevice, CCHDEVICENAME);
    return ++Pair->Count < 2;
}

static BOOL
ResizeDisplay(LPCWSTR Device, const RECT *Current, DEVMODEW *Saved)
{
    DEVMODEW Mode;
    DWORD Index;

    ZeroMemory(Saved, sizeof(*Saved));
    Saved->dmSize = sizeof(*Saved);
    if (!EnumDisplaySettingsW(Device, ENUM_CURRENT_SETTINGS, Saved))
        return FALSE;
    for (Index = 0; ; Index++)
    {
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        if (!EnumDisplaySettingsW(Device, Index, &Mode))
            return FALSE;
        if (Mode.dmBitsPerPel == Saved->dmBitsPerPel &&
            (LONG)Mode.dmPelsWidth < Current->right - Current->left &&
            (LONG)Mode.dmPelsHeight < Current->bottom - Current->top &&
            Mode.dmPelsWidth >= 1024 && Mode.dmPelsHeight >= 768)
        {
            break;
        }
    }
    Mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    return ChangeDisplaySettingsExW(Device, &Mode, NULL, 0, NULL) == DISP_CHANGE_SUCCESSFUL;
}

static VOID
TestMoveAcrossMonitors(VOID)
{
    MONITOR_PAIR Pair = { 0 };
    WNDCLASSW Class = { 0 };
    DEVMODEW SavedMode;
    MONITORINFO Info = { sizeof(Info) };
    DPI_AWARENESS_CONTEXT Old;
    UINT Dpi[2], SavedDpi;
    BOOL Resized;
    HWND Aware = NULL;

    Old = pSetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    EnumDisplayMonitors(NULL, NULL, FindApartMonitor, (LPARAM)&Pair);
    if (Pair.Count < 2)
    {
        pSetThreadDpiAwarenessContext(Old);
        skip("no second monitor that offers a scale of 125 %%\n");
        return;
    }
    Resized = ResizeDisplay(Pair.Device[1], &Pair.Rect[1], &SavedMode);
    if (!Resized)
        skip("%ls has no smaller resolution\n", Pair.Device[1]);
    ok(GetMonitorInfoW(Pair.Monitor[1], &Info), "the second monitor went away: %lu\n", GetLastError());
    Pair.Rect[1] = Info.rcMonitor;
    Dpi[0] = CurrentMonitorDpi(Pair.Monitor[0]);
    SavedDpi = CurrentMonitorDpi(Pair.Monitor[1]);
    Dpi[1] = Dpi[0] == 120 ? 96 : 120;
    ok(SetMonitorScale(Pair.Monitor[1], Dpi[1]), "choosing %u DPI for the second monitor failed\n", Dpi[1]);

    Class.lpfnWndProc = DpiWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MonitorDpiTest";
    RegisterClassW(&Class);
    Aware = CreateDpiWindow(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2, NULL);
    if (!Aware)
        goto Done;
    SetWindowPos(Aware, NULL, Pair.Rect[0].left + 10, Pair.Rect[0].top + 10, 200, 100, SWP_NOZORDER | SWP_NOACTIVATE);
    ok(pGetDpiForWindow(Aware) == Dpi[0], "on the first monitor the window has %u DPI, not %u\n", pGetDpiForWindow(Aware), Dpi[0]);

    DpiChangedCount = 0;
    SetWindowPos(Aware, NULL, Pair.Rect[1].left + 10, Pair.Rect[1].top + 10, 200, 100, SWP_NOZORDER | SWP_NOACTIVATE);
    ok(MonitorFromWindow(Aware, MONITOR_DEFAULTTONULL) == Pair.Monitor[1], "the window did not reach the second monitor\n");
    ok(DpiChangedCount == 1 && LOWORD(DpiChangedWParam) == Dpi[1],
       "moving to a %u DPI monitor told the window %u times, last %u DPI\n", Dpi[1], DpiChangedCount, LOWORD(DpiChangedWParam));
    ok(DpiChangedRect.left == Pair.Rect[1].left + 10 && DpiChangedRect.top == Pair.Rect[1].top + 10,
       "the suggested rectangle starts at %ld,%ld\n", DpiChangedRect.left, DpiChangedRect.top);
    ok(pGetDpiForWindow(Aware) == Dpi[1], "on the second monitor the window has %u DPI, not %u\n", pGetDpiForWindow(Aware), Dpi[1]);

    DpiChangedCount = 0;
    SetWindowPos(Aware, NULL, Pair.Rect[1].left + 20, Pair.Rect[1].top + 20, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    ok(DpiChangedCount == 0, "moving within one monitor told the window %u times\n", DpiChangedCount);

    DpiChangedCount = 0;
    SetWindowPos(Aware, NULL, Pair.Rect[0].left + 10, Pair.Rect[0].top + 10, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    ok(DpiChangedCount == 1 && LOWORD(DpiChangedWParam) == Dpi[0],
       "moving back told the window %u times, last %u DPI\n", DpiChangedCount, LOWORD(DpiChangedWParam));
    ok(pGetDpiForWindow(Aware) == Dpi[0], "back on the first monitor the window has %u DPI\n", pGetDpiForWindow(Aware));

Done:
    if (Aware)
        DestroyWindow(Aware);
    UnregisterClassW(L"MonitorDpiTest", GetModuleHandleW(NULL));
    ok(SetMonitorScale(Pair.Monitor[1], SavedDpi), "restoring %u DPI failed\n", SavedDpi);
    if (Resized)
        ok(ChangeDisplaySettingsExW(Pair.Device[1], &SavedMode, NULL, 0, NULL) == DISP_CHANGE_SUCCESSFUL,
           "restoring the resolution of %ls failed\n", Pair.Device[1]);
    pSetThreadDpiAwarenessContext(Old);
}

typedef struct _OTHER_THREAD
{
    HANDLE Ready, Told;
    HWND hWnd;
    UINT Setting, Dpi, Display;
    UINT Next;
    WPARAM Bits;
    LPARAM Size;
} OTHER_THREAD;

static OTHER_THREAD Other;

static LRESULT CALLBACK
OtherThreadWndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_SETTINGCHANGE && wParam == SPI_SETLOGICALDPIOVERRIDE && !Other.Setting)
        Other.Setting = ++Other.Next;
    if (Msg == WM_DPICHANGED && !Other.Dpi)
        Other.Dpi = ++Other.Next;
    if (Msg == WM_DISPLAYCHANGE && !Other.Display)
    {
        Other.Display = ++Other.Next;
        Other.Bits = wParam;
        Other.Size = lParam;
        SetEvent(Other.Told);
    }
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static DWORD WINAPI
OtherThread(LPVOID Unused)
{
    MSG Msg;

    pSetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Other.hWnd = CreateWindowExW(0, L"MonitorDpiOther", NULL, WS_POPUP | WS_VISIBLE, 0, 0, 200, 100, NULL, NULL, GetModuleHandleW(NULL), NULL);
    SetEvent(Other.Ready);
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    if (Other.hWnd != NULL)
        DestroyWindow(Other.hWnd);
    return 0;
}

/* A window of another thread hears of the setting, then of its new DPI, then of the display */
static VOID
TestOtherThread(HMONITOR Monitor, UINT Saved, UINT Chosen)
{
    WNDCLASSW Class = { 0 };
    HDC Screen = GetDC(NULL);
    DPI_AWARENESS_CONTEXT Old;
    HANDLE Thread;
    DWORD Id;

    ZeroMemory(&Other, sizeof(Other));
    Class.lpfnWndProc = OtherThreadWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MonitorDpiOther";
    RegisterClassW(&Class);
    Other.Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    Other.Told = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, OtherThread, NULL, 0, &Id);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread != NULL)
    {
        WaitForSingleObject(Other.Ready, INFINITE);
        ok(Other.hWnd != NULL, "creating a window failed\n");
        if (Other.hWnd != NULL)
        {
            ok(SetMonitorScale(Monitor, Chosen), "choosing %u DPI failed: %lu\n", Chosen, GetLastError());
            WaitForSingleObject(Other.Told, INFINITE);
            ok(Other.Setting == 1 && Other.Dpi == 2 && Other.Display == 3,
               "the window heard of the setting as number %u, of its DPI as %u, of the display as %u\n", Other.Setting,
               Other.Dpi, Other.Display);
            ok(Other.Bits == (WPARAM)GetDeviceCaps(Screen, BITSPIXEL), "WM_DISPLAYCHANGE gave %Iu bits per pixel\n", Other.Bits);
            Old = pSetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            ok(LOWORD(Other.Size) == GetSystemMetrics(SM_CXSCREEN) && HIWORD(Other.Size) == GetSystemMetrics(SM_CYSCREEN),
               "WM_DISPLAYCHANGE gave %ux%u\n", LOWORD(Other.Size), HIWORD(Other.Size));
            pSetThreadDpiAwarenessContext(Old);
            ok(pGetDpiForWindow(Other.hWnd) == Chosen, "the window has %u DPI\n", pGetDpiForWindow(Other.hWnd));
            ok(SetMonitorScale(Monitor, Saved), "restoring %u DPI failed: %lu\n", Saved, GetLastError());
        }
        PostThreadMessageW(Id, WM_QUIT, 0, 0);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
    CloseHandle(Other.Told);
    CloseHandle(Other.Ready);
    ReleaseDC(NULL, Screen);
    UnregisterClassW(L"MonitorDpiOther", GetModuleHandleW(NULL));
}

static VOID
CheckDpiWindow(HWND hWnd, const char *Name, UINT Dpi, UINT Told, LONG Width, LONG Height)
{
    RECT Rect;

    ok(GetWindowRect(hWnd, &Rect), "%s: GetWindowRect failed: %lu\n", Name, GetLastError());
    ok(pGetDpiForWindow(hWnd) == Dpi, "%s: %u DPI, expected %u\n", Name, pGetDpiForWindow(hWnd), Dpi);
    ok(DpiChangedCount == Told, "%s: told %u times of a DPI, expected %u\n", Name, DpiChangedCount, Told);
    ok(Rect.right - Rect.left == Width && Rect.bottom - Rect.top == Height, "%s: %ldx%ld, expected %ldx%ld\n", Name,
       Rect.right - Rect.left, Rect.bottom - Rect.top, Width, Height);
    if (Told)
    {
        ok(DpiInHandler == Dpi && DpiChangedWParam == MAKEWPARAM(Dpi, Dpi), "%s: told of %Ix at %u DPI\n", Name,
           DpiChangedWParam, DpiInHandler);
        ok(EqualRect(&DpiChangedRect, &Rect), "%s: suggested %s, the window is at %s\n", Name,
           wine_dbgstr_rect(&DpiChangedRect), wine_dbgstr_rect(&Rect));
    }
    DpiChangedCount = 0;
}

/* A window that does not show keeps its DPI until it does */
static VOID
TestHiddenWindowDpi(HMONITOR Monitor, UINT Saved, UINT Chosen)
{
    LONG Width = MulDiv(200, Chosen, Saved), Height = MulDiv(100, Chosen, Saved);
    HWND hWnd, Other;

    hWnd = CreateWindowExW(0, L"MonitorDpiTest", NULL, WS_POPUP, 50, 50, 200, 100, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(hWnd != NULL, "creating a window failed: %lu\n", GetLastError());
    if (hWnd == NULL)
        return;
    DpiChangedCount = 0;
    CheckDpiWindow(hWnd, "hidden", Saved, 0, 200, 100);
    ok(SetMonitorScale(Monitor, Chosen), "choosing %u DPI failed: %lu\n", Chosen, GetLastError());
    CheckDpiWindow(hWnd, "hidden, new scale", Saved, 0, 200, 100);
    Other = CreateWindowExW(0, L"MonitorDpiTest", NULL, WS_POPUP, 50, 50, 200, 100, NULL, NULL, GetModuleHandleW(NULL), NULL);
    CheckDpiWindow(Other, "created hidden", Chosen, 0, 200, 100);
    DestroyWindow(Other);
    ShowWindow(hWnd, SW_SHOWNA);
    CheckDpiWindow(hWnd, "shown", Chosen, 1, Width, Height);
    ShowWindow(hWnd, SW_HIDE);
    CheckDpiWindow(hWnd, "hidden again", Chosen, 0, Width, Height);
    ok(SetMonitorScale(Monitor, Saved), "restoring %u DPI failed: %lu\n", Saved, GetLastError());
    CheckDpiWindow(hWnd, "hidden, old scale", Chosen, 0, Width, Height);
    ShowWindow(hWnd, SW_SHOWNA);
    CheckDpiWindow(hWnd, "shown again", Saved, 1, 200, 100);
    DestroyWindow(hWnd);
}

static VOID
TestMinimizedWindowDpi(HMONITOR Monitor, UINT Saved, UINT Chosen)
{
    LONG Width = MulDiv(300, Chosen, Saved), Height = MulDiv(200, Chosen, Saved);
    HWND hWnd;
    RECT Icon;

    hWnd = CreateWindowExW(0, L"MonitorDpiTest", NULL, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 60, 60, 300, 200, NULL, NULL,
                           GetModuleHandleW(NULL), NULL);
    ok(hWnd != NULL, "creating a window failed: %lu\n", GetLastError());
    if (hWnd == NULL)
        return;
    ShowWindow(hWnd, SW_MINIMIZE);
    GetWindowRect(hWnd, &Icon);
    DpiChangedCount = 0;
    ok(SetMonitorScale(Monitor, Chosen), "choosing %u DPI failed: %lu\n", Chosen, GetLastError());
    CheckDpiWindow(hWnd, "minimized, new scale", Saved, 0, Icon.right - Icon.left, Icon.bottom - Icon.top);
    ShowWindow(hWnd, SW_RESTORE);
    CheckDpiWindow(hWnd, "restored", Chosen, 1, Width, Height);
    ShowWindow(hWnd, SW_MINIMIZE);
    ok(SetMonitorScale(Monitor, Saved), "restoring %u DPI failed: %lu\n", Saved, GetLastError());
    CheckDpiWindow(hWnd, "minimized, old scale", Chosen, 0, Icon.right - Icon.left, Icon.bottom - Icon.top);
    ShowWindow(hWnd, SW_RESTORE);
    CheckDpiWindow(hWnd, "restored again", Saved, 1, 300, 200);
    DestroyWindow(hWnd);
}

static VOID
CheckMaximized(HMONITOR Monitor, const RECT *Rect, const char *Name)
{
    MONITORINFO Info = { sizeof(Info) };

    ok(GetMonitorInfoW(Monitor, &Info), "GetMonitorInfoW failed: %lu\n", GetLastError());
    ok(Rect->left <= Info.rcWork.left && Rect->right >= Info.rcWork.right && Rect->left >= Info.rcWork.left - 32 &&
       Rect->right <= Info.rcWork.right + 32 && Rect->top >= Info.rcMonitor.top - 32 && Rect->bottom <= Info.rcMonitor.bottom + 32,
       "%s: %s in the work area %s\n", Name, wine_dbgstr_rect(Rect), wine_dbgstr_rect(&Info.rcWork));
}

/* A maximized window stays as large as its monitor, and the size it returns to is scaled */
static VOID
TestMaximizedWindowDpi(HMONITOR Monitor, UINT Saved, UINT Chosen)
{
    LONG Width = MulDiv(300, Chosen, Saved), Height = MulDiv(200, Chosen, Saved);
    HWND hWnd;
    RECT Rect;

    hWnd = CreateWindowExW(0, L"MonitorDpiTest", NULL, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 60, 60, 300, 200, NULL, NULL,
                           GetModuleHandleW(NULL), NULL);
    ok(hWnd != NULL, "creating a window failed: %lu\n", GetLastError());
    if (hWnd == NULL)
        return;
    ShowWindow(hWnd, SW_MAXIMIZE);
    DpiChangedCount = 0;
    ok(SetMonitorScale(Monitor, Chosen), "choosing %u DPI failed: %lu\n", Chosen, GetLastError());
    ok(IsZoomed(hWnd), "the window is no longer maximized\n");
    ok(pGetDpiForWindow(hWnd) == Chosen, "maximized: %u DPI, expected %u\n", pGetDpiForWindow(hWnd), Chosen);
    ok(DpiChangedCount == 1, "maximized: told %u times of a DPI\n", DpiChangedCount);
    CheckMaximized(Monitor, &DpiChangedRect, "suggested");
    GetWindowRect(hWnd, &Rect);
    CheckMaximized(Monitor, &Rect, "maximized");
    DpiChangedCount = 0;
    ShowWindow(hWnd, SW_RESTORE);
    CheckDpiWindow(hWnd, "restored from maximized", Chosen, 0, Width, Height);
    ShowWindow(hWnd, SW_MAXIMIZE);
    ok(SetMonitorScale(Monitor, Saved), "restoring %u DPI failed: %lu\n", Saved, GetLastError());
    GetWindowRect(hWnd, &Rect);
    CheckMaximized(Monitor, &Rect, "maximized at the old scale");
    DpiChangedCount = 0;
    ShowWindow(hWnd, SW_RESTORE);
    CheckDpiWindow(hWnd, "restored at the old scale", Saved, 0, 300, 200);
    DestroyWindow(hWnd);
}

static VOID
TestWindowStates(HMONITOR Monitor, UINT Saved, UINT Chosen)
{
    DPI_AWARENESS_CONTEXT Old = pSetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW Class = { 0 };

    Class.lpfnWndProc = DpiWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MonitorDpiTest";
    RegisterClassW(&Class);
    TestHiddenWindowDpi(Monitor, Saved, Chosen);
    TestMinimizedWindowDpi(Monitor, Saved, Chosen);
    TestMaximizedWindowDpi(Monitor, Saved, Chosen);
    UnregisterClassW(L"MonitorDpiTest", GetModuleHandleW(NULL));
    pSetThreadDpiAwarenessContext(Old);
}

/* A monitor keeps its scale step in a key of its own, named after its model and its serial number */
static BOOL
SavedScale(DWORD Serial, DWORD *Step)
{
    WCHAR Name[256], Text[16];
    DWORD Index, NameLength, Size;
    BOOL Found = FALSE;
    HKEY Key;

    wsprintfW(Text, L"%lu_", Serial);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop\\PerMonitorSettings", 0, KEY_READ | KEY_WRITE, &Key) != ERROR_SUCCESS)
        return FALSE;
    for (Index = 0; !Found; Index++)
    {
        NameLength = ARRAYSIZE(Name);
        if (RegEnumKeyExW(Key, Index, Name, &NameLength, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        Size = sizeof(*Step);
        Found = wcsstr(Name, Text) != NULL &&
                RegGetValueW(Key, Name, L"DpiValue", RRF_RT_REG_DWORD, NULL, Step, &Size) == ERROR_SUCCESS;
    }
    if (Found)
        RegDeleteKeyW(Key, Name);
    RegCloseKey(Key);
    return Found;
}

/* Two monitors of one model that take turns on an output keep a scale each */
static VOID
TestIdenticalMonitors(HMONITOR Monitor, UINT Saved, UINT Chosen)
{
    static const BYTE Header[8] = { 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00 };
    static const DWORD Serials[2] = { 0x4C4E5401, 0x4C4E5402 };
    const UINT Dpis[2] = { Chosen, Saved };
    DISPLAYCONFIG_GET_SOURCE_DPI_SCALE Get;
    DWORD Steps[2];
    MONITORINFOEXW Info;
    DISPLAY_DEVICEW Device;
    WCHAR Path[MAX_PATH], *Cut;
    BYTE Edid[1024], Changed[1024];
    DWORD Size = sizeof(Edid), OldSize, Type = 0, Dpi, Index;
    LONG Error;
    HKEY Key;

    Info.cbSize = sizeof(Info);
    ZeroMemory(&Device, sizeof(Device));
    Device.cb = sizeof(Device);
    if (!GetMonitorInfoW(Monitor, (MONITORINFO *)&Info) ||
        !EnumDisplayDevicesW(Info.szDevice, 0, &Device, EDD_GET_DEVICE_INTERFACE_NAME) || wcslen(Device.DeviceID) < 5)
    {
        skip("the display has no monitor device\n");
        return;
    }
    if (wcslen(Device.DeviceID) > ARRAYSIZE(Path) - 64)
    {
        skip("the monitor device has the long name %ls\n", Device.DeviceID);
        return;
    }
    lstrcpyW(Path, L"SYSTEM\\CurrentControlSet\\Enum\\");
    lstrcatW(Path, Device.DeviceID + 4);
    Cut = wcsrchr(Path, L'#');
    if (Cut != NULL)
        *Cut = UNICODE_NULL;
    for (Cut = Path; *Cut; Cut++)
    {
        if (*Cut == L'#')
            *Cut = L'\\';
    }
    lstrcatW(Path, L"\\Device Parameters");
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_READ | KEY_SET_VALUE, &Key);
    if (Error != ERROR_SUCCESS)
    {
        skip("%ls does not open: %ld\n", Path, Error);
        return;
    }
    Error = RegQueryValueExW(Key, L"EDID", NULL, &Type, Edid, &Size);
    OldSize = Error == ERROR_SUCCESS ? Size : 0;
    ZeroMemory(Changed, sizeof(Changed));
    CopyMemory(Changed, Edid, OldSize);
    CopyMemory(Changed, Header, sizeof(Header));
    for (Index = 0; Index < ARRAYSIZE(Serials); Index++)
    {
        CopyMemory(&Changed[12], &Serials[Index], sizeof(Serials[Index]));
        Error = RegSetValueExW(Key, L"EDID", 0, REG_BINARY, Changed, max(OldSize, 128));
        ok(Error == ERROR_SUCCESS, "writing the EDID failed with %ld\n", Error);
        ok(SetMonitorScale(Monitor, Dpis[Index]), "choosing %u DPI failed: %lu\n", Dpis[Index], GetLastError());
        Error = GetMonitorScaleSteps(Monitor, &Get);
        ok(Error == ERROR_SUCCESS, "asking for the scale steps failed with %ld\n", Error);
        Steps[Index] = Get.curRelativeScaleStep;
    }
    for (Index = 0; Index < ARRAYSIZE(Serials); Index++)
    {
        Dpi = 0;
        ok(SavedScale(Serials[Index], &Dpi), "no scale is kept for the monitor with the serial number %08lX\n", Serials[Index]);
        ok(Dpi == Steps[Index], "the monitor with the serial number %08lX keeps step %ld, chose %ld\n", Serials[Index], Dpi, Steps[Index]);
    }
    if (OldSize != 0)
        RegSetValueExW(Key, L"EDID", 0, Type, Edid, OldSize);
    else
        RegDeleteValueW(Key, L"EDID");
    RegCloseKey(Key);
    ok(SetMonitorScale(Monitor, Saved), "restoring %u DPI failed: %lu\n", Saved, GetLastError());
}

/* A step beyond the ends of the range is kept as asked, and the monitor takes the scale at that end */
static VOID
TestScaleSteps(HMONITOR Monitor, UINT Saved)
{
    DISPLAYCONFIG_GET_SOURCE_DPI_SCALE Get, Now, Bad;
    DISPLAYCONFIG_SET_SOURCE_DPI_SCALE Set = { { 0 } };
    INT Steps[4], Clamped;
    ULONG Index;
    LONG Error;

    Error = GetMonitorScaleSteps(Monitor, &Get);
    ok(Error == ERROR_SUCCESS, "asking for the scale steps failed with %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    ok(Get.minRelativeScaleStep <= 0 && Get.maxRelativeScaleStep >= 0, "the steps go from %d to %d\n",
       Get.minRelativeScaleStep, Get.maxRelativeScaleStep);
    Steps[0] = Get.minRelativeScaleStep - 1;
    Steps[1] = Get.maxRelativeScaleStep;
    Steps[2] = Get.maxRelativeScaleStep + 1;
    Steps[3] = Get.minRelativeScaleStep;
    for (Index = 0; Index < ARRAYSIZE(Steps); Index++)
    {
        Error = SetMonitorScaleStep(&Get, Steps[Index]);
        ok(Error == ERROR_SUCCESS, "step %d failed with %ld\n", Steps[Index], Error);
        Error = GetMonitorScaleSteps(Monitor, &Now);
        ok(Error == ERROR_SUCCESS, "asking for the scale steps failed with %ld\n", Error);
        ok(Now.curRelativeScaleStep == Steps[Index], "step %d is kept as %d\n", Steps[Index], Now.curRelativeScaleStep);
        ok(Now.minRelativeScaleStep == Get.minRelativeScaleStep && Now.maxRelativeScaleStep == Get.maxRelativeScaleStep,
           "after step %d the steps go from %d to %d\n", Steps[Index], Now.minRelativeScaleStep, Now.maxRelativeScaleStep);
        Clamped = min(max(Steps[Index], Get.minRelativeScaleStep), Get.maxRelativeScaleStep) - Get.minRelativeScaleStep;
        ok(CurrentMonitorDpi(Monitor) == MonitorScaleSteps[Clamped], "with step %d the monitor has %u DPI, expected %u\n",
           Steps[Index], CurrentMonitorDpi(Monitor), MonitorScaleSteps[Clamped]);
    }

    Bad = Get;
    Bad.header.size--;
    Error = DisplayConfigGetDeviceInfo(&Bad.header);
    ok(Error == ERROR_INVALID_PARAMETER, "a short query gave %ld\n", Error);
    Bad = Get;
    Bad.header.id = 77;
    Error = DisplayConfigGetDeviceInfo(&Bad.header);
    ok(Error == ERROR_INVALID_PARAMETER, "a query for an unknown source gave %ld\n", Error);
    Set.header = Bad.header;
    Set.header.type = DISPLAYCONFIG_DEVICE_INFO_SET_SOURCE_DPI_SCALE;
    Set.header.size = sizeof(Set);
    Error = DisplayConfigSetDeviceInfo(&Set.header);
    ok(Error == ERROR_INVALID_PARAMETER, "a scale for an unknown source gave %ld\n", Error);
    ok(SetMonitorScaleStep(&Get, Get.curRelativeScaleStep) == ERROR_SUCCESS, "restoring step %d failed\n", Get.curRelativeScaleStep);
    ok(CurrentMonitorDpi(Monitor) == Saved, "restoring gave %u DPI, expected %u\n", CurrentMonitorDpi(Monitor), Saved);
}

/* A scale is offered as long as the screen keeps 600 lines of it */
static VOID
TestScaleRange(HMONITOR Monitor)
{
    static const UINT Percent[] = { 100, 125, 150, 175, 200, 225, 250, 300, 350, 400, 450, 500 };
    MONITORINFO Info = { sizeof(Info) };
    UINT Expected = 0, Largest = LargestMonitorScale(Monitor);
    LONG Lines;

    ok(GetMonitorInfoW(Monitor, &Info), "GetMonitorInfoW failed: %lu\n", GetLastError());
    Lines = Info.rcMonitor.bottom - Info.rcMonitor.top;
    while (Expected + 1 < ARRAYSIZE(Percent) && Lines * 100 / (LONG)Percent[Expected + 1] >= 600)
        Expected++;
    ok(Largest == MonitorScaleSteps[Expected], "a screen of %ld lines offers up to %u DPI, expected %u\n", Lines, Largest,
       MonitorScaleSteps[Expected]);
}

START_TEST(MonitorDpi)
{
    HMODULE User32 = GetModuleHandleW(L"user32.dll");
    POINT Origin = { 0, 0 };
    HMONITOR Monitor = MonitorFromPoint(Origin, MONITOR_DEFAULTTOPRIMARY);
    UINT SystemDpi, Saved, Chosen;

    pGetDpiForMonitorInternal = (void *)GetProcAddress(User32, "GetDpiForMonitorInternal");
    pSetThreadDpiAwarenessContext = (void *)GetProcAddress(User32, "SetThreadDpiAwarenessContext");
    pGetDpiForSystem = (void *)GetProcAddress(User32, "GetDpiForSystem");
    pGetDpiForWindow = (void *)GetProcAddress(User32, "GetDpiForWindow");
    if (!pGetDpiForMonitorInternal || !pSetThreadDpiAwarenessContext || !pGetDpiForSystem || !pGetDpiForWindow)
    {
        skip("no monitor DPI query\n");
        return;
    }
    if (MonitorDpiAs(Monitor, DPI_AWARENESS_CONTEXT_SYSTEM_AWARE) != USER_DEFAULT_SCREEN_DPI)
    {
        skip("The scales are changed from a desktop at 96 DPI\n");
        return;
    }
    ok(GetProcAddress(User32, "LiberSetDpiForMonitor") == NULL, "user32 exports a function Windows does not have\n");
    SystemDpi = pGetDpiForSystem();
    ok(MonitorDpiAs(Monitor, DPI_AWARENESS_CONTEXT_SYSTEM_AWARE) == SystemDpi, "a system-aware caller does not get the system DPI\n");
    if (SystemDpi == USER_DEFAULT_SCREEN_DPI)
        ok(MonitorDpiAs(Monitor, DPI_AWARENESS_CONTEXT_UNAWARE) == USER_DEFAULT_SCREEN_DPI, "an unaware caller does not get 96\n");
    Saved = CurrentMonitorDpi(Monitor);
    TestScaleRange(Monitor);
    TestScaleSteps(Monitor, Saved);
    if (LargestMonitorScale(Monitor) < 120)
    {
        skip("the screen is too small for a larger scale\n");
        return;
    }
    Chosen = Saved == 120 ? 96 : 120;

    ok(SetMonitorScale(Monitor, Chosen), "choosing %u DPI failed: %lu\n", Chosen, GetLastError());
    ok(CurrentMonitorDpi(Monitor) == Chosen, "a per-monitor-aware caller gets %u DPI, chose %u\n", CurrentMonitorDpi(Monitor), Chosen);
    ok(MonitorDpiAs(Monitor, DPI_AWARENESS_CONTEXT_SYSTEM_AWARE) == SystemDpi, "a system-aware caller sees the monitor's own DPI\n");
    if (SystemDpi == USER_DEFAULT_SCREEN_DPI)
        ok(MonitorDpiAs(Monitor, DPI_AWARENESS_CONTEXT_UNAWARE) == USER_DEFAULT_SCREEN_DPI, "an unaware caller sees the monitor's own DPI\n");
    ok(pGetDpiForSystem() == SystemDpi, "the system DPI followed one monitor's scale\n");

    ok(SetMonitorScale(Monitor, Saved), "restoring %u DPI failed: %lu\n", Saved, GetLastError());
    ok(CurrentMonitorDpi(Monitor) == Saved, "the monitor kept %u DPI after restoring %u\n", CurrentMonitorDpi(Monitor), Saved);

    TestWindowDpi(Monitor, Saved, Chosen, SystemDpi);
    TestDescendantDpi(Monitor, Saved, Chosen, DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2, TRUE);
    TestDescendantDpi(Monitor, Saved, Chosen, DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE, FALSE);
    TestOtherThread(Monitor, Saved, Chosen);
    TestWindowStates(Monitor, Saved, Chosen);
    if (is_reactos())
        TestIdenticalMonitors(Monitor, Saved, Chosen);
    TestMoveAcrossMonitors();
}
