/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A tab page texture matches its pane and a group box is one line
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>
#include <vssym32.h>

#define SENTINEL RGB(0xFF, 0x00, 0xFF)

typedef int (WINAPI *PFN_SET_PREFERRED_APP_MODE)(int);

enum { AppModeDefault, AppModeAllowDark, AppModeForceDark, AppModeForceLight };

static COLORREF
DrawPart(HTHEME Theme, int Part, int State, int Width, int Height, int x, int y)
{
    HDC ScreenDc = GetDC(NULL), Dc = CreateCompatibleDC(ScreenDc);
    HBITMAP Bitmap = CreateCompatibleBitmap(ScreenDc, Width, Height);
    HGDIOBJ Old = SelectObject(Dc, Bitmap);
    HBRUSH Brush = CreateSolidBrush(SENTINEL);
    RECT Rect = { 0, 0, Width, Height };
    COLORREF Color;
    HRESULT hr;

    FillRect(Dc, &Rect, Brush);
    hr = DrawThemeBackground(Theme, Dc, Part, State, &Rect, NULL);
    ok_hr(hr, S_OK);
    Color = GetPixel(Dc, x, y);
    SelectObject(Dc, Old);
    DeleteObject(Brush);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
    ReleaseDC(NULL, ScreenDc);
    return Color;
}

static void
TestParts(const char *Mode)
{
    HTHEME Tab = OpenThemeData(NULL, L"Tab"), Button = OpenThemeData(NULL, L"Button");
    COLORREF Body, Pane, Outline;

    ok(Tab != NULL && Button != NULL, "%s: OpenThemeData failed with %lu\n", Mode, GetLastError());
    if (Tab)
    {
        Body = DrawPart(Tab, TABP_BODY, 0, 10, 600, 5, 300);
        Pane = DrawPart(Tab, TABP_PANE, 0, 100, 100, 50, 50);
        ok(Body == Pane, "%s: the tab body is %06lx, its pane %06lx\n", Mode, Body, Pane);
        CloseThemeData(Tab);
    }
    if (Button)
    {
        Outline = DrawPart(Button, BP_GROUPBOX, GBS_NORMAL, 40, 40, 0, 20);
        ok(Outline != SENTINEL, "%s: the group box has no outline\n", Mode);
        ok(DrawPart(Button, BP_GROUPBOX, GBS_NORMAL, 40, 40, 1, 20) == SENTINEL,
           "%s: the group box has a second line on its left\n", Mode);
        ok(DrawPart(Button, BP_GROUPBOX, GBS_NORMAL, 40, 40, 20, 1) == SENTINEL,
           "%s: the group box has a second line on its top\n", Mode);
        ok(DrawPart(Button, BP_GROUPBOX, GBS_NORMAL, 40, 40, 38, 20) == SENTINEL,
           "%s: the group box has a second line on its right\n", Mode);
        ok(DrawPart(Button, BP_GROUPBOX, GBS_NORMAL, 40, 40, 20, 38) == SENTINEL,
           "%s: the group box has a second line on its bottom\n", Mode);
        CloseThemeData(Button);
    }
}

START_TEST(TabPageParts)
{
    PFN_SET_PREFERRED_APP_MODE pSetPreferredAppMode;
    int Previous;

    if (!IsThemeActive())
    {
        skip("Visual styles are not active\n");
        return;
    }
    pSetPreferredAppMode = (PFN_SET_PREFERRED_APP_MODE)GetProcAddress(GetModuleHandleW(L"uxtheme.dll"),
                                                                       MAKEINTRESOURCEA(135));
    if (!pSetPreferredAppMode)
    {
        TestParts("default");
        return;
    }
    Previous = pSetPreferredAppMode(AppModeForceDark);
    TestParts("dark");
    pSetPreferredAppMode(AppModeForceLight);
    TestParts("light");
    pSetPreferredAppMode(Previous);
}
