/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a maximized window comes back on the monitor it was minimized on
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

#define WM_DRAG (WM_APP + 1)

static INPUT g_Drag[3];
static BOOL g_Dropped;

static LRESULT CALLBACK
WndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    switch (Message)
    {
        case WM_ENTERSIZEMOVE:
            /* Dispatched by the move loop, which has the capture by then */
            PostMessageW(Window, WM_DRAG, 0, 0);
            break;
        case WM_DRAG:
            ok(SendInput(ARRAYSIZE(g_Drag), g_Drag, sizeof(INPUT)) == ARRAYSIZE(g_Drag), "SendInput failed: %lu\n", GetLastError());
            return 0;
        case WM_EXITSIZEMOVE:
            g_Dropped = TRUE;
            break;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static VOID
SetMouse(INPUT *Input, DWORD Flags, LONG X, LONG Y)
{
    ZeroMemory(Input, sizeof(*Input));
    Input->type = INPUT_MOUSE;
    Input->mi.dwFlags = Flags | MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    Input->mi.dx = MulDiv(X - GetSystemMetrics(SM_XVIRTUALSCREEN), 65536, GetSystemMetrics(SM_CXVIRTUALSCREEN)) + 1;
    Input->mi.dy = MulDiv(Y - GetSystemMetrics(SM_YVIRTUALSCREEN), 65536, GetSystemMetrics(SM_CYVIRTUALSCREEN)) + 1;
}

/* Drags the window by its caption to the top edge of a monitor, which maximizes it there */
static VOID
DragToTop(HWND Window, const MONITORINFO *To)
{
    RECT Rect;
    INPUT Press;
    LONG X, Y, ToX = (To->rcMonitor.left + To->rcMonitor.right) / 2;
    MSG Msg;

    GetWindowRect(Window, &Rect);
    X = (Rect.left + Rect.right) / 2;
    Y = Rect.top + GetSystemMetrics(SM_CYFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER) + GetSystemMetrics(SM_CYCAPTION) / 2;
    ok(SendMessageW(Window, WM_NCHITTEST, 0, MAKELPARAM(X, Y)) == HTCAPTION, "(%ld,%ld) is not on the caption\n", X, Y);
    SetMouse(&Press, MOUSEEVENTF_LEFTDOWN, X, Y);
    SetMouse(&g_Drag[0], 0, ToX, To->rcMonitor.top + 100);
    SetMouse(&g_Drag[1], 0, ToX, To->rcMonitor.top);
    SetMouse(&g_Drag[2], MOUSEEVENTF_LEFTUP, ToX, To->rcMonitor.top);
    g_Dropped = FALSE;
    SetCursorPos(X, Y);
    ok(SendInput(1, &Press, sizeof(INPUT)) == 1, "SendInput failed: %lu\n", GetLastError());
    while (!g_Dropped && GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
}

static VOID
CheckPlace(HWND Window, PCSTR How, PCSTR When, HMONITOR Expected, HMONITOR Saved, BOOL Zoomed, BOOL Iconic)
{
    WINDOWPLACEMENT Placement = { sizeof(Placement) };
    RECT Rect;

    GetWindowRect(Window, &Rect);
    ok(GetWindowPlacement(Window, &Placement), "%s, %s: GetWindowPlacement failed: %lu\n", How, When, GetLastError());
    ok(!!IsZoomed(Window) == Zoomed, "%s, %s: maximized is %d\n", How, When, IsZoomed(Window));
    ok(!!IsIconic(Window) == Iconic, "%s, %s: minimized is %d\n", How, When, IsIconic(Window));
    ok(MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST) == (Iconic ? Saved : Expected), "%s, %s: the window %s is on another monitor\n", How, When,
       wine_dbgstr_rect(&Rect));
    ok(MonitorFromRect(&Placement.rcNormalPosition, MONITOR_DEFAULTTONEAREST) == Saved,
       "%s, %s: the normal position %s is on another monitor\n", How, When, wine_dbgstr_rect(&Placement.rcNormalPosition));
    ok(Placement.rcNormalPosition.right - Placement.rcNormalPosition.left == 400 &&
       Placement.rcNormalPosition.bottom - Placement.rcNormalPosition.top == 300, "%s, %s: the normal position is %s\n", How, When,
       wine_dbgstr_rect(&Placement.rcNormalPosition));
}

typedef enum _WAY
{
    WayDrag,
    WayDragMaximized,
    WaySetWindowPos,
    WayShowWindow
} WAY;

static VOID
TestWay(WAY Way, PCSTR How, HMONITOR From, HMONITOR To)
{
    MONITORINFO FromInfo = { sizeof(FromInfo) }, ToInfo = { sizeof(ToInfo) };
    /* Windows 11 keeps the saved place of a window that a program moved while it was maximized */
    HMONITOR Saved = Way == WaySetWindowPos ? From : To;
    HWND Window;

    GetMonitorInfoW(From, &FromInfo);
    GetMonitorInfoW(To, &ToInfo);
    Window = CreateWindowExW(WS_EX_TOPMOST, L"MaximizedMonitor", L"MaximizedMonitor", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             FromInfo.rcWork.left + 100, FromInfo.rcWork.top + 100, 400, 300, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (Window == NULL)
        return;
    SetForegroundWindow(Window);
    switch (Way)
    {
        case WayDragMaximized:
            ShowWindow(Window, SW_SHOWMAXIMIZED);
            /* fall through */
        case WayDrag:
            DragToTop(Window, &ToInfo);
            break;
        case WaySetWindowPos:
            ShowWindow(Window, SW_SHOWMAXIMIZED);
            SetWindowPos(Window, NULL, ToInfo.rcWork.left, ToInfo.rcWork.top, ToInfo.rcWork.right - ToInfo.rcWork.left,
                         ToInfo.rcWork.bottom - ToInfo.rcWork.top, SWP_NOZORDER | SWP_NOACTIVATE);
            break;
        case WayShowWindow:
            SetWindowPos(Window, NULL, ToInfo.rcWork.left + 60, ToInfo.rcWork.top + 60, 0, 0, SWP_NOZORDER | SWP_NOSIZE);
            ShowWindow(Window, SW_SHOWMAXIMIZED);
            break;
    }
    CheckPlace(Window, How, "maximized", To, Saved, TRUE, FALSE);
    ShowWindow(Window, SW_MINIMIZE);
    CheckPlace(Window, How, "minimized", Saved, Saved, FALSE, TRUE);
    ShowWindow(Window, SW_RESTORE);
    CheckPlace(Window, How, "opened again", Saved, Saved, TRUE, FALSE);
    ShowWindow(Window, SW_RESTORE);
    CheckPlace(Window, How, "restored", Saved, Saved, FALSE, FALSE);
    DestroyWindow(Window);
}

static BOOL CALLBACK
FindOther(HMONITOR Monitor, HDC Dc, LPRECT Rect, LPARAM Param)
{
    MONITORINFO Info = { sizeof(Info) };

    if (!GetMonitorInfoW(Monitor, &Info) || (Info.dwFlags & MONITORINFOF_PRIMARY))
        return TRUE;
    *(HMONITOR *)Param = Monitor;
    return FALSE;
}

/* Windows 11 moves the saved place in proportion to the monitors and keeps it in the work area */
static VOID
TestSizes(HMONITOR Main, HMONITOR Other)
{
    static const struct
    {
        DWORD Width, Height;
        LONG Window[4], Saved[4];
    } Cases[] =
    {
        { 800, 600, { 0, 0, 400, 300 }, { -2, 0, 400, 300 } },
        { 800, 600, { 1, 1, 400, 300 }, { -1, 1, 400, 300 } },
        { 800, 600, { 100, 100, 400, 300 }, { 61, 76, 400, 300 } },
        { 800, 600, { 333, 211, 401, 303 }, { 206, 159, 401, 303 } },
        { 800, 600, { 700, 350, 400, 300 }, { 407, 259, 400, 300 } },
        { 800, 600, { 60, 50, 900, 300 }, { -7, 38, 814, 300 } },
        { 800, 600, { 60, 50, 400, 600 }, { 36, 0, 400, 559 } },
        { 800, 600, { 60, 50, 806, 559 }, { 1, 0, 806, 559 } },
        { 800, 600, { 50, 40, 1100, 650 }, { 1, 1, 798, 550 } },
        { 1024, 768, { -7, 0, 400, 300 }, { -7, 0, 400, 300 } },
        { 1024, 768, { 333, 211, 401, 303 }, { 266, 204, 401, 303 } },
        { 1920, 1080, { 100, 100, 400, 300 }, { 154, 135, 400, 300 } },
        { 1920, 1080, { 850, 420, 400, 300 }, { 1279, 567, 400, 300 } },
    };
    MONITORINFO MainInfo = { sizeof(MainInfo) };
    MONITORINFOEXW Info;
    WINDOWPLACEMENT Placement = { sizeof(Placement) };
    LONG Result = DISP_CHANGE_FAILED;
    DEVMODEW Mode = { 0 };
    RECT Expected, Before;
    HWND Window;
    ULONG i;

    Info.cbSize = sizeof(Info);
    GetMonitorInfoW(Main, &MainInfo);
    GetMonitorInfoW(Other, (MONITORINFO *)&Info);
    Before = Info.rcMonitor;
    if (MainInfo.rcMonitor.right != 1280 || MainInfo.rcMonitor.bottom != 800 || MainInfo.rcWork.bottom != 752 ||
        GetSystemMetrics(SM_CXFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER) != 8)
    {
        skip("the places were measured from a 1280x800 main monitor with a 48 pixel taskbar\n");
        return;
    }
    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        if (Mode.dmPelsWidth != Cases[i].Width)
        {
            Mode.dmSize = sizeof(Mode);
            Mode.dmPelsWidth = Cases[i].Width;
            Mode.dmPelsHeight = Cases[i].Height;
            Mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
            Result = ChangeDisplaySettingsExW(Info.szDevice, &Mode, NULL, CDS_FULLSCREEN, NULL);
            Other = NULL;
            EnumDisplayMonitors(NULL, NULL, FindOther, (LPARAM)&Other);
            ok(Other != NULL, "the other monitor is gone\n");
            if (Other == NULL)
                break;
            GetMonitorInfoW(Other, (MONITORINFO *)&Info);
        }
        if (Result != DISP_CHANGE_SUCCESSFUL)
        {
            skip("%lux%lu is not available: %ld\n", Cases[i].Width, Cases[i].Height, Result);
            continue;
        }
        Window = CreateWindowExW(WS_EX_TOPMOST, L"MaximizedMonitor", L"MaximizedMonitor", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                 Cases[i].Window[0], Cases[i].Window[1], Cases[i].Window[2], Cases[i].Window[3], NULL, NULL, NULL, NULL);
        SetForegroundWindow(Window);
        DragToTop(Window, (MONITORINFO *)&Info);
        ok(IsZoomed(Window), "%lu: the window is not maximized\n", i);
        ok(Info.rcMonitor.bottom - Info.rcWork.bottom == 48, "%lu: the work area ends at %ld\n", i, Info.rcWork.bottom);
        GetWindowPlacement(Window, &Placement);
        SetRect(&Expected, Cases[i].Saved[0], Cases[i].Saved[1], Cases[i].Saved[0] + Cases[i].Saved[2], Cases[i].Saved[1] + Cases[i].Saved[3]);
        OffsetRect(&Expected, Info.rcMonitor.left, Info.rcMonitor.top);
        ok(EqualRect(&Placement.rcNormalPosition, &Expected), "%lu: the normal position is %s instead of %s\n", i,
           wine_dbgstr_rect(&Placement.rcNormalPosition), wine_dbgstr_rect(&Expected));
        DestroyWindow(Window);
    }
    Result = ChangeDisplaySettingsExW(Info.szDevice, NULL, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "going back to the stored settings returned %ld\n", Result);
    Other = NULL;
    EnumDisplayMonitors(NULL, NULL, FindOther, (LPARAM)&Other);
    ok(Other != NULL, "the other monitor is off or shows the same as the main one\n");
    if (Other != NULL)
    {
        GetMonitorInfoW(Other, (MONITORINFO *)&Info);
        ok(EqualRect(&Info.rcMonitor, &Before), "the other monitor went back to %s instead of %s\n", wine_dbgstr_rect(&Info.rcMonitor),
           wine_dbgstr_rect(&Before));
    }
}

START_TEST(MaximizedMonitor)
{
    HMONITOR Main = MonitorFromPoint((POINT){ 0, 0 }, MONITOR_DEFAULTTOPRIMARY), Other = NULL;
    WNDCLASSW Class = { 0 };

    EnumDisplayMonitors(NULL, NULL, FindOther, (LPARAM)&Other);
    if (Other == NULL)
    {
        skip("the desktop has one monitor\n");
        return;
    }
    Class.lpfnWndProc = WndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpszClassName = L"MaximizedMonitor";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());

    TestWay(WayShowWindow, "maximized on the other monitor", Main, Other);
    TestWay(WayShowWindow, "maximized on the main monitor", Other, Main);
    TestWay(WayDrag, "dragged to the other monitor", Main, Other);
    TestWay(WayDrag, "dragged to the main monitor", Other, Main);
    TestWay(WayDragMaximized, "dragged maximized to the other monitor", Main, Other);
    TestWay(WayDragMaximized, "dragged maximized to the main monitor", Other, Main);
    TestWay(WaySetWindowPos, "moved maximized to the other monitor", Main, Other);
    TestWay(WaySetWindowPos, "moved maximized to the main monitor", Other, Main);
    TestSizes(Main, Other);
    UnregisterClassW(L"MaximizedMonitor", GetModuleHandleW(NULL));
}
