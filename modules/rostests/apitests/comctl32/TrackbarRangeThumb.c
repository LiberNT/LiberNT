/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Position of the trackbar thumb after a range change
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <commctrl.h>

static HWND
CreateBar(HWND Parent, DWORD Style)
{
    HWND Bar = CreateWindowExW(0, TRACKBAR_CLASSW, L"", WS_CHILD | Style | TBS_HORZ | TBS_NOTICKS,
                               0, 0, 300, 30, Parent, NULL, GetModuleHandleW(NULL), NULL);

    ok(Bar != NULL, "No trackbar, error %lu\n", GetLastError());
    return Bar;
}

static int
ThumbCenter(HWND Bar)
{
    RECT Thumb = { 0 };

    SendMessageW(Bar, TBM_GETTHUMBRECT, 0, (LPARAM)&Thumb);
    return (Thumb.left + Thumb.right) / 2;
}

static int
PaintedCenter(HWND Bar)
{
    UpdateWindow(Bar);
    return ThumbCenter(Bar);
}

static void
TestRange(HWND Parent, int Low, int High, int Position, BOOL Pair, DWORD Style)
{
    HWND Bar = CreateBar(Parent, Style), Fresh = CreateBar(Parent, WS_VISIBLE);
    int Wanted, Got;

    SendMessageW(Fresh, TBM_SETRANGEMAX, TRUE, High);
    SendMessageW(Fresh, TBM_SETRANGEMIN, TRUE, Low);
    SendMessageW(Fresh, TBM_SETPOS, TRUE, Position == Low ? High : Low);
    SendMessageW(Fresh, TBM_SETPOS, TRUE, Position);
    Wanted = PaintedCenter(Fresh);

    UpdateWindow(Bar);
    if (Pair)
    {
        SendMessageW(Bar, TBM_SETRANGE, TRUE, MAKELPARAM(Low, High));
    }
    else
    {
        SendMessageW(Bar, TBM_SETRANGEMIN, TRUE, Low);
        SendMessageW(Bar, TBM_SETRANGEMAX, TRUE, High);
    }
    SendMessageW(Bar, TBM_SETPOS, TRUE, Position);
    ok_int((int)SendMessageW(Bar, TBM_GETPOS, 0, 0), Position);
    Got = ThumbCenter(Bar);
    ok(Got == Wanted, "%d..%d at %d, pair %d, style %lx: thumb at %d, expected %d\n", Low, High, Position, Pair, Style,
       Got, Wanted);
    ShowWindow(Bar, SW_SHOWNA);
    InvalidateRect(Bar, NULL, FALSE);
    Got = PaintedCenter(Bar);
    ok(Got == Wanted, "%d..%d at %d, pair %d, style %lx: painted thumb at %d, expected %d\n", Low, High, Position, Pair,
       Style, Got, Wanted);
    DestroyWindow(Bar);
    DestroyWindow(Fresh);
}

START_TEST(TrackbarRangeThumb)
{
    INITCOMMONCONTROLSEX Controls = { sizeof(Controls), ICC_BAR_CLASSES };
    HWND Parent;

    InitCommonControlsEx(&Controls);
    Parent = CreateWindowExW(0, L"STATIC", L"", WS_POPUP | WS_VISIBLE, 0, 0, 320, 60, NULL, NULL,
                             GetModuleHandleW(NULL), NULL);
    ok(Parent != NULL, "No window, error %lu\n", GetLastError());
    for (int Mode = 0; Mode < 4; Mode++)
    {
        BOOL Pair = Mode & 1;
        DWORD Style = Mode & 2 ? 0 : WS_VISIBLE;

        TestRange(Parent, -100, 100, 0, Pair, Style);
        TestRange(Parent, -100, 300, 0, Pair, Style);
        TestRange(Parent, -100, 0, 0, Pair, Style);
        TestRange(Parent, 0, 10, 0, Pair, Style);
        TestRange(Parent, -50, 50, 25, Pair, Style);
    }
    DestroyWindow(Parent);
}
