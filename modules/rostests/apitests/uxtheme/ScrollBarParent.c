/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A window draws its scroll bars without asking its parent to paint
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>
#include <vssym32.h>

#define POISON RGB(1, 2, 3)

static UINT ParentErases, ParentPrints;

static LRESULT CALLBACK
ParentProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_ERASEBKGND)
        ParentErases++;
    else if (Message == WM_PRINTCLIENT)
        ParentPrints++;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void
CheckParent(const char *Action)
{
    ok(ParentErases == 0, "%s: the parent got %u WM_ERASEBKGND\n", Action, ParentErases);
    ok(ParentPrints == 0, "%s: the parent got %u WM_PRINTCLIENT\n", Action, ParentPrints);
    ParentErases = ParentPrints = 0;
}

/* The arrow buttons are the parts that the style declares partially transparent */
static UINT
CountUndrawnArrowPixels(HDC Dc, const RECT *Bar, int Length, BOOL Vertical)
{
    int Extent = Vertical ? Bar->bottom - Bar->top : Bar->right - Bar->left;
    UINT Undrawn = 0;
    int x, y;

    for (y = Bar->top; y < Bar->bottom; y++)
    {
        for (x = Bar->left; x < Bar->right; x++)
        {
            int Along = Vertical ? y - Bar->top : x - Bar->left;

            if ((Along < Length || Along >= Extent - Length) && GetPixel(Dc, x, y) == POISON)
                Undrawn++;
        }
    }
    return Undrawn;
}

static void
TestBar(HWND Parent, DWORD ExStyle, DWORD Style, int Bar, LONG Object)
{
    SCROLLINFO Info = { sizeof(Info), SIF_ALL, 0, 99, 20, 0 };
    SCROLLBARINFO Geometry = { sizeof(Geometry) };
    HBRUSH Brush;
    RECT Rect, Window;
    HWND Child;
    UINT Undrawn;
    HDC Dc;

    winetest_push_context("style %08lx/%lx, bar %d", Style, ExStyle, Bar);
    Child = CreateWindowExW(ExStyle, L"ScrollBarChild", L"", WS_CHILD | WS_VISIBLE | Style, 10, 10, 120, 120, Parent,
                            NULL, GetModuleHandleW(NULL), NULL);
    ok(Child != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Child)
    {
        winetest_pop_context();
        return;
    }
    SetScrollInfo(Child, Bar, &Info, FALSE);
    UpdateWindow(Parent);
    UpdateWindow(Child);
    ok(GetScrollBarInfo(Child, Object, &Geometry), "GetScrollBarInfo failed with %lu\n", GetLastError());
    GetWindowRect(Child, &Window);
    Rect = Geometry.rcScrollBar;
    OffsetRect(&Rect, -Window.left, -Window.top);
    ok(Geometry.dxyLineButton > 0, "the bar has no arrow buttons\n");

    Brush = CreateSolidBrush(POISON);
    Dc = GetWindowDC(Child);
    FillRect(Dc, &Rect, Brush);
    ok(GetPixel(Dc, Rect.left, Rect.top) == POISON, "the bar is not visible\n");
    ParentErases = ParentPrints = 0;
    RedrawWindow(Child, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
    CheckParent("frame");
    Undrawn = CountUndrawnArrowPixels(Dc, &Rect, Geometry.dxyLineButton, Object == OBJID_VSCROLL);
    ok(Undrawn == 0, "%u pixels of the arrow buttons were not drawn\n", Undrawn);
    ReleaseDC(Child, Dc);
    DeleteObject(Brush);

    Info.nPos = 40;
    SetScrollInfo(Child, Bar, &Info, TRUE);
    CheckParent("SetScrollInfo");
    SendMessageW(Child, WM_NCPAINT, 1, 0);
    CheckParent("WM_NCPAINT");

    ShowWindow(Parent, SW_HIDE);
    ParentErases = ParentPrints = 0;
    SendMessageW(Child, WM_NCPAINT, 1, 0);
    CheckParent("WM_NCPAINT, hidden parent");
    ShowWindow(Parent, SW_SHOWNOACTIVATE);
    DestroyWindow(Child);
    winetest_pop_context();
}

START_TEST(ScrollBarParent)
{
    static const DWORD Edges[] = { 0, WS_EX_CLIENTEDGE };
    WNDCLASSW Class = { 0 };
    BOOL Transparent;
    HTHEME Theme;
    HWND Parent;
    UINT i;

    if (!IsThemeActive())
    {
        skip("Visual styles are not active\n");
        return;
    }
    Theme = OpenThemeData(NULL, L"ScrollBar");
    ok(Theme != NULL, "OpenThemeData failed with %lu\n", GetLastError());
    if (!Theme)
        return;
    Transparent = IsThemeBackgroundPartiallyTransparent(Theme, SBP_ARROWBTN, ABS_UPNORMAL) &&
                  IsThemeBackgroundPartiallyTransparent(Theme, SBP_ARROWBTN, ABS_LEFTNORMAL);
    CloseThemeData(Theme);
    if (!Transparent)
    {
        skip("The arrow buttons of this visual style are opaque, nothing is drawn behind them\n");
        return;
    }
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    Class.lpfnWndProc = ParentProc;
    Class.lpszClassName = L"ScrollBarParent";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed with %lu\n", GetLastError());
    Class.lpfnWndProc = DefWindowProcW;
    Class.lpszClassName = L"ScrollBarChild";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed with %lu\n", GetLastError());
    Parent = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"ScrollBarParent", L"", WS_POPUP | WS_VISIBLE, 100, 100,
                             200, 200, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Parent != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    for (i = 0; Parent && i < ARRAYSIZE(Edges); i++)
    {
        TestBar(Parent, Edges[i], WS_VSCROLL, SB_VERT, OBJID_VSCROLL);
        TestBar(Parent, Edges[i], WS_HSCROLL, SB_HORZ, OBJID_HSCROLL);
        TestBar(Parent, Edges[i], WS_VSCROLL | WS_HSCROLL, SB_VERT, OBJID_VSCROLL);
    }
    if (Parent)
        DestroyWindow(Parent);
    UnregisterClassW(L"ScrollBarChild", GetModuleHandleW(NULL));
    UnregisterClassW(L"ScrollBarParent", GetModuleHandleW(NULL));
}
