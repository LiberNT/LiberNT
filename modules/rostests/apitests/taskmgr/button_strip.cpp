/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Task Manager command buttons that do not fit in the header
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "app.h"
#include <apitest.h>
#undef S

AppState g_app;

static int
Click(BtnStrip &Strip, int DownX, int UpX, int Y)
{
    POINT Down = { DownX, Y }, Up = { UpX, Y };

    Strip.OnMouse(WM_LBUTTONDOWN, Down);
    return Strip.OnMouse(WM_LBUTTONUP, Up);
}

static int
Hover(BtnStrip &Strip, int X, int Y)
{
    POINT Point = { X, Y };

    Strip.OnMouse(WM_MOUSEMOVE, Point);
    return Strip.hot;
}

START_TEST(button_strip)
{
    BtnStrip Strip;
    RECT Header, Band, Visible;
    int Y;

    g_app.dpi = 480;
    SetRect(&Header, S(48), 0, 640, S(60));
    SetRect(&Band, Header.left, S(6), Header.right - S(14), S(46));
    Strip.Add(1, L"Hidden", IC_RUNTASK, BS_OUTLINE);
    Strip.Add(2, L"Partly visible", IC_ENDTASK, BS_ACCENT);
    Strip.Add(3, L"Visible", IC_RUNTASK, BS_OUTLINE);
    Strip.compact = TRUE;
    Strip.LayoutRight(Band, S(8));
    Y = (Strip.b[0].r.top + Strip.b[0].r.bottom) / 2;
    ok(Strip.b[0].r.left < 10 && Strip.b[0].r.right > 10 && Strip.b[0].r.right <= Header.left,
       "the first button is at %ld-%ld\n", Strip.b[0].r.left, Strip.b[0].r.right);
    ok(Strip.b[1].r.left < 200 && Strip.b[1].r.right > 300,
       "the second button is at %ld-%ld\n", Strip.b[1].r.left, Strip.b[1].r.right);

    ok_int(Click(Strip, 10, 10, Y), 1);
    ok_int(Hover(Strip, 10, Y), 0);
    Strip.ClearHot();

    Strip.ClipTo(Header);
    ok_int(Click(Strip, 10, 10, Y), 0);
    ok_int(Strip.pressed, -1);
    ok_int(Hover(Strip, 10, Y), -1);
    ok(!Strip.VisibleRect(0, &Visible), "the hidden button has a visible part\n");

    ok_int(Click(Strip, 200, 200, Y), 0);
    ok_int(Click(Strip, 200, 300, Y), 0);
    ok_int(Click(Strip, 300, 200, Y), 0);
    ok_int(Click(Strip, 300, 300, Y), 2);
    ok_int(Hover(Strip, 300, Y), 1);
    ok_int(Hover(Strip, 200, Y), -1);
    ok(Strip.VisibleRect(1, &Visible), "the second button has no visible part\n");
    ok(Visible.left == Header.left && Visible.right == Strip.b[1].r.right,
       "the second button is visible at %ld-%ld\n", Visible.left, Visible.right);

    ok_int(Click(Strip, 500, 500, Y), 3);
    ok_int(Hover(Strip, 500, Y), 2);
    ok(Strip.VisibleRect(2, &Visible) && EqualRect(&Visible, &Strip.b[2].r), "the third button is not fully visible\n");
}
