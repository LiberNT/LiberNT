/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exclusive mode makes a window cover the screen, also when another window is in the foreground
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <windows.h>
#include <ddraw.h>
#include <wine/test.h>

START_TEST(FullscreenWindow)
{
    static const struct
    {
        const char *name;
        DWORD style;
        BOOL visible;
        BOOL foreground;
        DWORD flags;
    }
    tests[] =
    {
        { "hidden", WS_OVERLAPPEDWINDOW, FALSE, FALSE, 0 },
        { "hidden, no changes", WS_OVERLAPPEDWINDOW, FALSE, FALSE, DDSCL_NOWINDOWCHANGES },
        { "background", WS_OVERLAPPEDWINDOW, TRUE, FALSE, 0 },
        { "background, no changes", WS_OVERLAPPEDWINDOW, TRUE, FALSE, DDSCL_NOWINDOWCHANGES },
        { "foreground", WS_OVERLAPPEDWINDOW, TRUE, TRUE, 0 },
        { "foreground, no changes", WS_OVERLAPPEDWINDOW, TRUE, TRUE, DDSCL_NOWINDOWCHANGES },
        { "hidden popup", WS_POPUP, FALSE, FALSE, 0 },
        { "background popup", WS_POPUP, TRUE, FALSE, 0 },
        { "foreground popup", WS_POPUP, TRUE, TRUE, 0 },
    };
    INPUT input = { INPUT_MOUSE };
    RECT screen, start, rect, *expected;
    LONG style, exstyle, topmost;
    IDirectDraw7 *ddraw;
    HWND window, other, first, above;
    HRESULT hr;
    UINT i;

    SetRect(&screen, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    SetRect(&start, 40, 50, 240, 200);

    /* The process that sent the last input may call SetForegroundWindow */
    SendInput(1, &input, sizeof(input));
    first = CreateWindowW(L"static", L"first", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 300, 300, 200, 150, NULL, NULL, NULL,
                          NULL);
    SetForegroundWindow(first);
    ok(GetForegroundWindow() == first, "the test isn't in the foreground\n");

    for (i = 0; i < ARRAYSIZE(tests); i++)
    {
        window = CreateWindowW(L"static", L"window", tests[i].style | (tests[i].visible ? WS_VISIBLE : 0), 40, 50,
                               200, 150, NULL, NULL, NULL, NULL);
        other = CreateWindowW(L"static", L"other", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 300, 300, 200, 150, NULL, NULL,
                              NULL, NULL);
        SetForegroundWindow(tests[i].foreground ? window : other);
        ok(GetForegroundWindow() == (tests[i].foreground ? window : other), "%s: wrong foreground window\n",
           tests[i].name);
        style = GetWindowLongW(window, GWL_STYLE);
        exstyle = GetWindowLongW(window, GWL_EXSTYLE);

        ddraw = NULL;
        hr = DirectDrawCreateEx(NULL, (void **)&ddraw, &IID_IDirectDraw7, NULL);
        ok(hr == DD_OK, "%s: DirectDrawCreateEx %#lx\n", tests[i].name, hr);
        if (ddraw)
        {
            expected = (tests[i].flags & DDSCL_NOWINDOWCHANGES) ? &start : &screen;
            topmost = tests[i].foreground && !(tests[i].flags & DDSCL_NOWINDOWCHANGES) ? WS_EX_TOPMOST : 0;

            hr = IDirectDraw7_SetCooperativeLevel(ddraw, window, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN | tests[i].flags);
            ok(hr == DD_OK, "%s: exclusive %#lx\n", tests[i].name, hr);
            GetWindowRect(window, &rect);
            ok(EqualRect(&rect, expected), "%s: exclusive %s\n", tests[i].name, wine_dbgstr_rect(&rect));
            ok(GetForegroundWindow() == window, "%s: not in the foreground\n", tests[i].name);
            ok(IsWindowVisible(window) == tests[i].visible, "%s: visible %d\n", tests[i].name, IsWindowVisible(window));
            for (above = GetWindow(window, GW_HWNDPREV); above && above != other; above = GetWindow(above, GW_HWNDPREV));
            ok(!above, "%s: still behind the other window\n", tests[i].name);
            ok(GetWindowLongW(window, GWL_STYLE) == style, "%s: style %#lx, was %#lx\n", tests[i].name,
               GetWindowLongW(window, GWL_STYLE), style);
            ok(GetWindowLongW(window, GWL_EXSTYLE) == (exstyle | topmost), "%s: extended style %#lx, was %#lx\n",
               tests[i].name, GetWindowLongW(window, GWL_EXSTYLE), exstyle);

            hr = IDirectDraw7_SetCooperativeLevel(ddraw, window, DDSCL_NORMAL | tests[i].flags);
            ok(hr == DD_OK, "%s: normal %#lx\n", tests[i].name, hr);
            GetWindowRect(window, &rect);
            ok(EqualRect(&rect, expected), "%s: normal %s\n", tests[i].name, wine_dbgstr_rect(&rect));
            ok(GetWindowLongW(window, GWL_STYLE) == style, "%s: normal style %#lx, was %#lx\n", tests[i].name,
               GetWindowLongW(window, GWL_STYLE), style);
            ok(GetWindowLongW(window, GWL_EXSTYLE) == exstyle, "%s: normal extended style %#lx, was %#lx\n",
               tests[i].name, GetWindowLongW(window, GWL_EXSTYLE), exstyle);
            IDirectDraw7_Release(ddraw);
        }
        DestroyWindow(other);
        DestroyWindow(window);
    }
    DestroyWindow(first);
}
