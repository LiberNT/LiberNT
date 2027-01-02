/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A window that gave its whole area to the client has no outline and no shadow
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <apitest.h>
#include <dwmapi.h>

static LRESULT CALLBACK
FramelessProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_NCCALCSIZE)
        return 0;
    if (Message == WM_ERASEBKGND)
        return 1;
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static void
TestOutline(HWND Back, DWORD ExStyle, DWORD Style, PCSTR Name)
{
    RECT Outer = { 0 }, Client = { 0 };
    LONG Covered = 0, First = 0, Distance, Side;
    COLORREF Color, FirstColor = 0;
    BOOL NoTransition = TRUE;
    HWND Window;
    POINT Point;
    HDC Screen;

    Window = CreateWindowExW(WS_EX_TOPMOST | ExStyle, L"LiberNTFrameless", L"", Style, 200, 180, 240, 160, NULL, NULL,
                             GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "%s: no window: %lu\n", Name, GetLastError());
    if (!Window)
        return;
    DwmSetWindowAttribute(Window, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransition, sizeof(NoTransition));
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    UpdateWindow(Window);
    RedrawWindow(Back, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    DwmFlush();
    DwmFlush();
    ok(GetWindowRect(Window, &Outer) && GetClientRect(Window, &Client), "%s: no rectangles\n", Name);
    ok(Client.right == Outer.right - Outer.left && Client.bottom == Outer.bottom - Outer.top,
       "%s: the client area is %ldx%ld\n", Name, Client.right, Client.bottom);

    Screen = GetDC(NULL);
    ok(Screen != NULL, "%s: no screen\n", Name);
    for (Side = 0; Screen && Side < 4; Side++)
    {
        for (Distance = -8; Distance < 4; Distance++)
        {
            Point.x = Side == 0 ? Outer.left + Distance : Side == 1 ? Outer.right - 1 - Distance : (Outer.left + Outer.right) / 2;
            Point.y = Side == 2 ? Outer.top + Distance : Side == 3 ? Outer.bottom - 1 - Distance : (Outer.top + Outer.bottom) / 2;
            Color = GetPixel(Screen, Point.x, Point.y);
            if (Color == RGB(255, 255, 255))
                continue;
            if (Covered++ == 0)
            {
                First = Side * 100 + Distance;
                FirstColor = Color;
            }
        }
    }
    ok(Covered == 0, "%s: %ld pixels at the edges are covered, the first at %ld with 0x%06lx\n", Name, Covered, First,
       FirstColor);
    if (Screen)
        ReleaseDC(NULL, Screen);
    DestroyWindow(Window);
}

START_TEST(frameless_outline)
{
    WNDCLASSW Class = { 0 };
    BOOL Composed = FALSE;
    HWND Back;

    if (FAILED(DwmIsCompositionEnabled(&Composed)) || !Composed)
    {
        skip("There is no compositor\n");
        return;
    }
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpfnWndProc = DefWindowProcW;
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = L"LiberNTFramelessBack";
    ok(RegisterClassW(&Class) != 0, "The class could not be registered: %lu\n", GetLastError());
    Class.lpfnWndProc = FramelessProc;
    Class.hbrBackground = NULL;
    Class.lpszClassName = L"LiberNTFrameless";
    ok(RegisterClassW(&Class) != 0, "The class could not be registered: %lu\n", GetLastError());
    Back = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"LiberNTFramelessBack", NULL,
                           WS_POPUP | WS_VISIBLE, 120, 100, 400, 320, NULL, NULL, Class.hInstance, NULL);
    ok(Back != NULL, "No background window: %lu\n", GetLastError());
    if (Back)
    {
        TestOutline(Back, WS_EX_NOREDIRECTIONBITMAP, WS_POPUP, "plain popup");
        TestOutline(Back, WS_EX_NOREDIRECTIONBITMAP | WS_EX_WINDOWEDGE | WS_EX_DLGMODALFRAME, WS_POPUP | WS_SYSMENU,
                    "dialog popup");
        TestOutline(Back, WS_EX_NOREDIRECTIONBITMAP, WS_POPUP | WS_BORDER, "popup with a border style");
        DestroyWindow(Back);
    }
    UnregisterClassW(L"LiberNTFrameless", Class.hInstance);
    UnregisterClassW(L"LiberNTFramelessBack", Class.hInstance);
}
