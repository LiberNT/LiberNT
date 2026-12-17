/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A maximized window larger than its monitor stays on that monitor
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

#define REACH 200

static SIZE MinTrack;
static WINDOWPOS Changed;
static MONITORINFO Own, Other;
static POINT Outside;
static BOOL HasOther;

static LRESULT CALLBACK
ClipProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_GETMINMAXINFO && MinTrack.cx)
    {
        ((MINMAXINFO *)LParam)->ptMinTrackSize.x = MinTrack.cx;
        ((MINMAXINFO *)LParam)->ptMinTrackSize.y = MinTrack.cy;
        return 0;
    }
    if (Message == WM_WINDOWPOSCHANGED)
        Changed = *(WINDOWPOS *)LParam;
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static BOOL CALLBACK
PickMonitors(HMONITOR Monitor, HDC Dc, LPRECT Rect, LPARAM Param)
{
    MONITORINFO Info = { sizeof(Info) };

    if (!GetMonitorInfoW(Monitor, &Info))
        return TRUE;
    if (Info.dwFlags & MONITORINFOF_PRIMARY)
        Other = Info;
    else if (!HasOther)
    {
        Own = Info;
        HasOther = TRUE;
    }
    return TRUE;
}

static HWND
CreateMaximized(DWORD Style, const RECT *Work)
{
    HWND Window = CreateWindowExW(WS_EX_TOPMOST, L"MaximizedMonitorClip", L"clip", Style,
                                  Work->left + 20, Work->top + 20, 300, 200,
                                  NULL, NULL, GetModuleHandleW(NULL), NULL);

    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    ShowWindow(Window, SW_MAXIMIZE);
    ok(IsZoomed(Window), "the window is not maximized\n");
    return Window;
}

static void
Place(HWND Window, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    ok(SetWindowPos(Window, NULL, Left, Top, Right - Left, Bottom - Top, SWP_NOZORDER | SWP_NOACTIVATE),
       "SetWindowPos failed, error %lu\n", GetLastError());
}

static void
CheckRect(const char *Name, HWND Window, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    RECT Rect;

    GetWindowRect(Window, &Rect);
    ok(Rect.left == Left && Rect.top == Top && Rect.right == Right && Rect.bottom == Bottom,
       "%s: the window is (%ld,%ld)-(%ld,%ld), expected (%ld,%ld)-(%ld,%ld)\n", Name,
       Rect.left, Rect.top, Rect.right, Rect.bottom, Left, Top, Right, Bottom);
}

static void
CheckHits(const char *Name, HWND Window, BOOL Crosses)
{
    POINT Inside = { (Own.rcWork.left + Own.rcWork.right) / 2, (Own.rcWork.top + Own.rcWork.bottom) / 2 };
    HRGN Region = CreateRectRgn(0, 0, 0, 0);

    ok(WindowFromPoint(Inside) == Window, "%s: the window misses a click on its own monitor\n", Name);
    ok((WindowFromPoint(Outside) == Window) == Crosses, "%s: a click on the other monitor %s the window\n", Name,
       Crosses ? "misses" : "reaches");
    ok_int(GetWindowRgn(Window, Region), ERROR);
    DeleteObject(Region);
}

static void
TestSize(void)
{
    RECT Work = Other.rcWork, Full;
    LONG Border;
    HWND Window = CreateMaximized(WS_OVERLAPPEDWINDOW, &Work);

    GetWindowRect(Window, &Full);
    Border = Work.left - Full.left;
    ok(Border > 0, "no border outside the work area\n");
    CheckRect("maximized", Window, Work.left - Border, Work.top - Border, Work.right + Border, Work.bottom + Border);

    Place(Window, Work.left, Work.top, Work.right, Work.bottom);
    CheckRect("work area", Window, Full.left, Full.top, Full.right, Full.bottom);
    ok(Changed.x == Full.left && Changed.y == Full.top && Changed.cx == Full.right - Full.left &&
       Changed.cy == Full.bottom - Full.top, "WM_WINDOWPOSCHANGED told %d,%d %dx%d\n",
       Changed.x, Changed.y, Changed.cx, Changed.cy);
    Place(Window, Other.rcMonitor.left, Other.rcMonitor.top, Other.rcMonitor.right, Other.rcMonitor.bottom);
    CheckRect("monitor", Window, Full.left, Full.top, Full.right, Full.bottom);
    Place(Window, Full.left, Full.top, Full.right + 44, Full.bottom);
    CheckRect("wider", Window, Full.left, Full.top, Full.right, Full.bottom);
    Place(Window, Work.left - 1, Work.top, Work.right - 1, Work.bottom);
    CheckRect("one column to the left", Window, Full.left, Full.top, Full.right, Full.bottom);
    Place(Window, Work.left + 1, Work.top, Work.right + 1, Work.bottom);
    CheckRect("one column to the right", Window, Work.left + 1, Work.top, Work.right + 1, Work.bottom);
    Place(Window, Work.left + 1, Work.top, Work.right, Work.bottom);
    CheckRect("one column less", Window, Work.left + 1, Work.top, Work.right, Work.bottom);
    Place(Window, Work.left, Work.top, Work.right, Work.bottom - 1);
    CheckRect("one row less", Window, Work.left, Work.top, Work.right, Work.bottom - 1);
    DestroyWindow(Window);

    MinTrack.cx = Full.right - Full.left + REACH;
    MinTrack.cy = 100;
    Window = CreateMaximized(WS_OVERLAPPEDWINDOW, &Work);
    CheckRect("minimum wider than the monitor", Window, Full.left, Full.top, Full.right, Full.bottom);
    DestroyWindow(Window);
    MinTrack.cx = 0;

    Window = CreateMaximized(WS_POPUP, &Work);
    Place(Window, Work.left, Work.top, Work.right + 30, Work.bottom);
    CheckRect("popup", Window, Work.left, Work.top, Work.right + 30, Work.bottom);
    DestroyWindow(Window);
}

static void
TestClip(void)
{
    RECT Work = Own.rcWork, Wide = Own.rcMonitor, Common;
    HRGN Region;
    HWND Window;

    if (!HasOther)
    {
        skip("the clicks need a second monitor\n");
        return;
    }
    InflateRect(&Wide, REACH, REACH);
    Outside.y = (Work.top + Work.bottom) / 2;
    if (!IntersectRect(&Common, &Wide, &Other.rcMonitor) ||
        (Common.right > Own.rcMonitor.left && Common.left < Own.rcMonitor.right) ||
        Outside.y < Common.top || Outside.y >= Common.bottom)
    {
        skip("the two monitors are not side by side\n");
        return;
    }
    Outside.x = (Common.left + Common.right) / 2;

    Window = CreateMaximized(WS_POPUP, &Own.rcWork);
    Place(Window, Wide.left, Wide.top, Wide.right, Wide.bottom);
    CheckRect("wide", Window, Wide.left, Wide.top, Wide.right, Wide.bottom);
    CheckHits("wide", Window, FALSE);
    ok(SetWindowPos(Window, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED),
       "SetWindowPos failed, error %lu\n", GetLastError());
    CheckHits("frame change", Window, FALSE);
    ok(SetWindowPos(Window, NULL, Wide.left + 10, Wide.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER),
       "SetWindowPos failed, error %lu\n", GetLastError());
    CheckHits("moved", Window, FALSE);

    Place(Window, Wide.left, Work.top + 10, Wide.right, Work.bottom + 10);
    CheckHits("as large as the work area", Window, FALSE);
    Place(Window, Wide.left, Work.top, Wide.right, Work.bottom - 1);
    CheckHits("lower than the work area", Window, TRUE);
    Place(Window, Wide.left, Wide.top, Wide.right, Wide.bottom);
    CheckHits("large again", Window, TRUE);
    ShowWindow(Window, SW_RESTORE);
    ShowWindow(Window, SW_MAXIMIZE);
    Place(Window, Wide.left, Wide.top, Wide.right, Wide.bottom);
    CheckHits("maximized again", Window, FALSE);

    ShowWindow(Window, SW_RESTORE);
    Place(Window, Wide.left, Wide.top, Wide.right, Wide.bottom);
    CheckHits("restored", Window, TRUE);
    DestroyWindow(Window);

    Window = CreateMaximized(WS_POPUP, &Own.rcWork);
    Place(Window, Wide.left, Wide.top, Wide.right, Wide.bottom);
    ok(SetWindowRgn(Window, CreateRectRgn(0, 0, 10000, 10000), TRUE), "SetWindowRgn failed\n");
    ok(WindowFromPoint(Outside) == Window, "the window's own region does not replace the clip\n");
    Region = CreateRectRgn(0, 0, 0, 0);
    ok_int(GetWindowRgn(Window, Region), SIMPLEREGION);
    DeleteObject(Region);
    ok(SetWindowRgn(Window, NULL, TRUE), "SetWindowRgn failed\n");
    CheckHits("region removed", Window, TRUE);
    DestroyWindow(Window);
}

START_TEST(MaximizedMonitorClip)
{
    WNDCLASSW Class = { 0 };

    SetProcessDPIAware();
    EnumDisplayMonitors(NULL, NULL, PickMonitors, 0);
    Class.lpfnWndProc = ClipProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MaximizedMonitorClip";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    TestSize();
    TestClip();
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
