/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Window placements while the work area does not start at the monitor's origin
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

static POINT Offset;

static void
Pump(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static HWND
Create(DWORD ExStyle, DWORD Style, HWND Parent)
{
    HWND Window = CreateWindowExW(ExStyle, L"WindowPlacementWorkArea", NULL, Style, 100, 110, 300, 200,
                                  Parent, NULL, GetModuleHandleW(NULL), NULL);

    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    Pump();
    return Window;
}

static void
CheckRect(const char *What, const RECT *Rect, LONG Left, LONG Top)
{
    ok(Rect->left == Left && Rect->top == Top && Rect->right == Left + 300 && Rect->bottom == Top + 200,
       "offset %ld,%ld, %s: (%ld,%ld)-(%ld,%ld), expected (%ld,%ld)-(%ld,%ld)\n", Offset.x, Offset.y, What,
       Rect->left, Rect->top, Rect->right, Rect->bottom, Left, Top, Left + 300, Top + 200);
}

static void
Check(const char *What, HWND Window, LONG Left, LONG Top, BOOL Workspace)
{
    WINDOWPLACEMENT Placement = { sizeof(Placement) };
    RECT Rect;

    Pump();
    GetWindowRect(Window, &Rect);
    CheckRect(What, &Rect, Left, Top);
    ok(GetWindowPlacement(Window, &Placement), "%s: GetWindowPlacement failed, error %lu\n", What, GetLastError());
    CheckRect(What, &Placement.rcNormalPosition, Left - (Workspace ? Offset.x : 0), Top - (Workspace ? Offset.y : 0));
}

static void
Set(HWND Window, LONG Left, LONG Top, UINT Show)
{
    WINDOWPLACEMENT Placement = { sizeof(Placement) };

    Placement.showCmd = Show;
    Placement.ptMaxPosition.x = Placement.ptMaxPosition.y = -1;
    SetRect(&Placement.rcNormalPosition, Left, Top, Left + 300, Top + 200);
    ok(SetWindowPlacement(Window, &Placement), "SetWindowPlacement failed, error %lu\n", GetLastError());
}

static void
TestTopLevel(DWORD ExStyle, DWORD Style, const char *Name)
{
    BOOL Workspace = !(ExStyle & WS_EX_TOOLWINDOW);
    LONG x = Workspace ? Offset.x : 0, y = Workspace ? Offset.y : 0;
    WINDOWPLACEMENT Placement = { sizeof(Placement) };
    HWND Window = Create(ExStyle, Style, NULL);

    if (!Window)
        return;
    trace("%s\n", Name);
    Check("created", Window, 100, 110, Workspace);
    ok(GetWindowPlacement(Window, &Placement), "GetWindowPlacement failed, error %lu\n", GetLastError());
    Placement.showCmd = SW_HIDE;
    ok(SetWindowPlacement(Window, &Placement), "SetWindowPlacement failed, error %lu\n", GetLastError());
    Check("set to what it was", Window, 100, 110, Workspace);

    Set(Window, 10, 20, SW_HIDE);
    Check("set while hidden", Window, 10 + x, 20 + y, Workspace);
    Set(Window, 30, 50, SW_SHOWNOACTIVATE);
    Check("set and shown", Window, 30 + x, 50 + y, Workspace);

    ShowWindow(Window, SW_MAXIMIZE);
    Pump();
    ok(IsZoomed(Window), "the window is not maximized\n");
    ShowWindow(Window, SW_RESTORE);
    Check("restored from maximized", Window, 30 + x, 50 + y, Workspace);

    ShowWindow(Window, SW_SHOWMINNOACTIVE);
    Pump();
    ok(IsIconic(Window), "the window is not minimized\n");
    ok(GetWindowPlacement(Window, &Placement), "GetWindowPlacement failed, error %lu\n", GetLastError());
    CheckRect("minimized", &Placement.rcNormalPosition, 30, 50);
    if (Workspace)
    {
        ok(Placement.ptMinPosition.x == -32000 - x && Placement.ptMinPosition.y == -32000 - y,
           "minimized at (%ld,%ld)\n", Placement.ptMinPosition.x, Placement.ptMinPosition.y);
        Placement.flags = WPF_SETMINPOSITION;
        Placement.showCmd = SW_SHOWMINNOACTIVE;
        ok(SetWindowPlacement(Window, &Placement), "SetWindowPlacement failed, error %lu\n", GetLastError());
        Pump();
        ok(GetWindowPlacement(Window, &Placement), "GetWindowPlacement failed, error %lu\n", GetLastError());
        ok(Placement.ptMinPosition.x == -32000 - x && Placement.ptMinPosition.y == -32000 - y,
           "minimized at (%ld,%ld) after it was set\n", Placement.ptMinPosition.x, Placement.ptMinPosition.y);
    }
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    Check("restored from minimized", Window, 30 + x, 50 + y, Workspace);

    ShowWindow(Window, SW_MAXIMIZE);
    Pump();
    Set(Window, 40, 60, SW_SHOWNORMAL);
    Check("set while maximized", Window, 40 + x, 60 + y, Workspace);
    DestroyWindow(Window);
    Pump();
}

static void
TestChild(void)
{
    HWND Parent = Create(0, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, NULL);
    WINDOWPLACEMENT Placement = { sizeof(Placement) };
    HWND Window;
    RECT Rect;

    if (!Parent)
        return;
    trace("child\n");
    Window = Create(0, WS_CHILD | WS_CAPTION, Parent);
    if (Window)
    {
        Set(Window, 110, 70, SW_SHOWNA);
        Pump();
        GetWindowRect(Window, &Rect);
        MapWindowPoints(NULL, Parent, (POINT *)&Rect, 2);
        CheckRect("child", &Rect, 110, 70);
        ok(GetWindowPlacement(Window, &Placement), "GetWindowPlacement failed, error %lu\n", GetLastError());
        CheckRect("child", &Placement.rcNormalPosition, 110, 70);
    }
    DestroyWindow(Parent);
    Pump();
}

static void
TestWorkArea(LONG x, LONG y)
{
    RECT Work, Current;

    SetRect(&Work, x, y, GetSystemMetrics(SM_CXSCREEN) - 30, GetSystemMetrics(SM_CYSCREEN) - 60);
    ok(SystemParametersInfoW(SPI_SETWORKAREA, 0, &Work, 0), "SPI_SETWORKAREA failed, error %lu\n", GetLastError());
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &Current, 0);
    if (!EqualRect(&Work, &Current))
    {
        skip("the work area is (%ld,%ld)-(%ld,%ld)\n", Current.left, Current.top, Current.right, Current.bottom);
        return;
    }
    Offset.x = x;
    Offset.y = y;
    TestTopLevel(0, WS_OVERLAPPEDWINDOW, "overlapped");
    TestTopLevel(0, WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX, "popup");
    TestTopLevel(WS_EX_TOOLWINDOW, WS_OVERLAPPEDWINDOW, "tool window");
    TestChild();
}

START_TEST(WindowPlacementWorkArea)
{
    WNDCLASSW Class = { 0 };
    RECT Work;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"WindowPlacementWorkArea";
    RegisterClassW(&Class);
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0);

    TestWorkArea(0, 0);
    TestWorkArea(80, 40);

    ok(SystemParametersInfoW(SPI_SETWORKAREA, 0, &Work, 0), "SPI_SETWORKAREA failed, error %lu\n", GetLastError());
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
