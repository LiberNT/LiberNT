/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A child window with WS_EX_STATICEDGE draws a sunken edge under a theme
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>

static LRESULT CALLBACK
EdgeProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void
ExpectEdge(HWND Child, const char *Name)
{
    RECT Rect;
    HDC Dc;
    COLORREF Top, Left, Bottom, Right;
    int Width, Height;

    RedrawWindow(GetParent(Child), NULL, NULL,
                 RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
    GetWindowRect(Child, &Rect);
    Width = Rect.right - Rect.left;
    Height = Rect.bottom - Rect.top;
    Dc = GetWindowDC(Child);
    ok(Dc != NULL, "%s: GetWindowDC failed\n", Name);
    if (!Dc)
        return;
    Top = GetPixel(Dc, Width / 2, 0);
    Left = GetPixel(Dc, 0, Height / 2);
    Bottom = GetPixel(Dc, Width / 2, Height - 1);
    Right = GetPixel(Dc, Width - 1, Height / 2);
    ReleaseDC(Child, Dc);
    if (Top == CLR_INVALID)
    {
        skip("%s: the window is not on a visible desktop\n", Name);
        return;
    }
    ok(Top == GetSysColor(COLOR_BTNSHADOW), "%s: the top edge is 0x%06lx\n", Name, Top);
    ok(Bottom == GetSysColor(COLOR_BTNHIGHLIGHT), "%s: the bottom edge is 0x%06lx\n", Name, Bottom);
    if (Height > 2)
    {
        ok(Left == GetSysColor(COLOR_BTNSHADOW), "%s: the left edge is 0x%06lx\n", Name, Left);
        ok(Right == GetSysColor(COLOR_BTNHIGHLIGHT), "%s: the right edge is 0x%06lx\n", Name, Right);
    }
}

START_TEST(NonClientStaticEdge)
{
    WNDCLASSW Class = { 0 };
    HWND Parent, Child, Line;

    if (!IsThemeActive())
    {
        skip("No theme is active\n");
        return;
    }
    Class.lpfnWndProc = EdgeProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    Class.lpszClassName = L"NonClientStaticEdge";
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed: %lu\n", GetLastError());
    Parent = CreateWindowExW(0, Class.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 100, 100, 300, 100, NULL, NULL,
                             Class.hInstance, NULL);
    ok(Parent != NULL, "CreateWindowEx failed: %lu\n", GetLastError());
    if (!Parent)
        return;
    Child = CreateWindowExW(WS_EX_STATICEDGE, Class.lpszClassName, L"", WS_CHILD | WS_VISIBLE, 10, 10, 80, 20, Parent,
                            NULL, Class.hInstance, NULL);
    Line = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_ETCHEDHORZ, 10, 50, 100, 4, Parent, NULL,
                           Class.hInstance, NULL);
    ok(Child != NULL && Line != NULL, "CreateWindowEx failed: %lu\n", GetLastError());
    if (Child)
        ExpectEdge(Child, "WS_EX_STATICEDGE");
    if (Line)
        ExpectEdge(Line, "SS_ETCHEDHORZ");
    DestroyWindow(Parent);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
