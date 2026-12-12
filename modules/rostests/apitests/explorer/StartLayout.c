/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start screen layout at different desktop sizes and DPI settings
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include <apitest.h>
#include <windows.h>
#include <limits.h>
#include <stdlib.h>
#include <libernt/desktoppeek.h>
#include "../../../../base/shell/explorer/startlayout.h"

#include "../../../../base/shell/explorer/desktoplayout.h"

static VOID TestShowDesktop(void)
{
    static const RECT Taskbar[] = {{-1280,580,0,620}, {-1280,-180,0,-140},
                                   {-1280,-180,-1240,620}, {-40,-180,0,620}};
    static const RECT Button[] = {{-15,582,0,618}, {-15,-178,0,-142},
                                  {-1278,605,-1242,620}, {-38,605,-2,620}};
    static const POINT Inside[] = {{-1,619}, {-1,-180}, {-1280,619}, {-1,619}};
    static const POINT Neighbor[] = {{0,619}, {-1,-181}, {-1281,619}, {0,619}};
    static const POINT OffAxis[] = {{-1,200}, {-1,60}, {-400,619}, {-100,619}};
    RECT Empty = {0, 0, 0, 0};
    INT i;

    for (i = 0; i < 4; ++i)
    {
        ok(DwmDesktopButtonHit(&Button[i], &Taskbar[i], Inside[i], 2, 2), "Missed corner %d\n", i);
        ok(!DwmDesktopButtonHit(&Button[i], &Taskbar[i], Neighbor[i], 2, 2), "Cross-monitor hit %d\n", i);
        ok(!DwmDesktopButtonHit(&Button[i], &Taskbar[i], OffAxis[i], 2, 2), "Off-axis hit %d\n", i);
        ok(!DwmDesktopButtonHit(&Empty, &Taskbar[i], Inside[i], 2, 2), "Hit hidden strip %d\n", i);
    }
}

static VOID TestShellEdges(void)
{
    RECT Monitor = {-1280, -180, 0, 620};
    POINT Top = {-1, -180}, Bottom = {-2, 619}, Middle = {-1, 200}, Outside = {0, 619};
    INT i;

    RECT Search = { 964, 86, 1256, 122 };
    RECT MainEdit = ShellStartEditRect(Search, 24, 20, FALSE);
    RECT SearchEdit = ShellStartEditRect(Search, 24, 20, TRUE);

    ok_eq_int(MainEdit.right - MainEdit.left, SearchEdit.right - SearchEdit.left);
    ok(MainEdit.right < 0 && SearchEdit.left == 970 && SearchEdit.right == 1220,
       "Edit field lost the first character or covered Search\n");
    ok_eq_int(ShellClockWidth(DesktopDefault, 60, 8, 16), 100);
    ok_eq_int(ShellClockWidth(DesktopSeven, 60, 8, 16), 76);
    ok_eq_int(ShellClockWidth(DesktopMetro, 60, 8, 16), 76);
    TestShowDesktop();
    {
        BOOL Armed = FALSE;
        POINT NearTop = {-1,-176}, Inward = {-18,210};
        ok(!ShellArmCharms(&Monitor, Middle, 2, &Armed) && !Armed, "Accidental activation\n");
        ok(!ShellArmCharms(&Monitor, Bottom, 2, &Armed) && Armed, "Corner consumed desktop click\n");
        ok(!ShellArmCharms(&Monitor, Outside, 2, &Armed) && !Armed, "Switched monitors while armed\n");
        ok(!ShellArmCharms(&Monitor, Top, 2, &Armed) && Armed, "Top edge not armed\n");
        ok(!ShellArmCharms(&Monitor, NearTop, 2, &Armed) && Armed, "Triggered during minor motion\n");
        ok(ShellArmCharms(&Monitor, Middle, 2, &Armed) && !Armed, "Missed edge swipe\n");
        ShellArmCharms(&Monitor, Bottom, 2, &Armed);
        ok(!ShellArmCharms(&Monitor, Inward, 2, &Armed) && !Armed, "Dragged into application\n");
    }
    ok_eq_int(ShellDesktopButtonWidth(DesktopVista), 0);
    ok_eq_int(ShellDesktopButtonWidth(DesktopSeven), 15);
    ok_eq_int(ShellDesktopButtonWidth(DesktopMetro), 7);
    ok_eq_int(ShellDesktopButtonWidth(DesktopDefault), 12);
    ok_eq_int(ShellTaskButtonLimit(DesktopVista, TRUE, 96, 142), 160);
    ok_eq_int(ShellTaskButtonLimit(DesktopSeven, TRUE, 144, 142), 93);
    ok_eq_int(ShellTaskButtonLimit(DesktopMetro, TRUE, 192, 142), 124);
    ok_eq_int(ShellTaskButtonLimit(DesktopDefault, FALSE, 144, 142), 142);
    ok(ShellInCharmCorner(&Monitor, Top, 2), "Missing top corner\n");
    ok(ShellInCharmCorner(&Monitor, Bottom, 2), "Missing bottom corner\n");
    ok(!ShellInCharmCorner(&Monitor, Middle, 2), "Activated along edge\n");
    ok(!ShellInCharmCorner(&Monitor, Outside, 2), "Activated on another monitor\n");
    for (i = 0; i < 5; ++i)
    {
        RECT Small = ShellCharmButton(172, 480, i), Normal = ShellCharmButton(86, 800, i);
        ok_eq_int(Small.top, 96 * i);
        ok_eq_int(Small.bottom, 96 * (i + 1));
        ok_eq_int(Normal.top, 185 + 86 * i);
        ok_eq_int(Normal.bottom, 185 + 86 * (i + 1));
    }
}

START_TEST(StartLayout)
{
    static const INT Cases[][3] =
    {
        {640, 480, 96}, {800, 600, 144}, {1024, 768, 192}, {1280, 800, 96},
        {1080, 1920, 120}, {1366, 768, 96}, {1920, 1080, 120}, {3840, 2160, 192}
    };
    START_GRID Grid = StartGridLayout(1280, 800, 96);
    RECT Desktop = StartGridTile(&Grid, 0, TRUE);
    RECT Date = StartGridTile(&Grid, 2, TRUE);
    RECT Document = StartGridTile(&Grid, 4, FALSE);
    INT i, j;
    UINT k;

    TestShellEdges();
    ok_eq_int(Desktop.left, 120);
    ok_eq_int(Desktop.right - Desktop.left, 250);
    ok_eq_int(Desktop.bottom - Desktop.top, 120);
    ok_eq_int(Date.left - Desktop.right, 10);
    ok_eq_int(Document.top - Desktop.bottom, 10);
    ok(StartGridDistance(&Desktop, &Date, VK_RIGHT) < StartGridDistance(&Desktop, &Document, VK_RIGHT),
       "Right arrow skipped the adjacent wide tile\n");
    ok(StartGridDistance(&Desktop, &Document, VK_DOWN) < StartGridDistance(&Desktop, &Date, VK_DOWN),
       "Down arrow did not stay in the group\n");
    ok_eq_int(StartGridDistance(&Desktop, &Date, VK_LEFT), INT_MAX);

    for (k = 0; k < ARRAYSIZE(Cases); ++k)
    {
        INT Width = Cases[k][0], Height = Cases[k][1];
        Grid = StartGridLayout(Width, Height, Cases[k][2]);
        RECT Track = {Grid.Gap, Height - 18, Width - Grid.Gap, Height};
        RECT First = StartGridThumb(&Track, 0, 1000, 20);
        RECT Last = StartGridThumb(&Track, 1001, 1000, 20);
        RECT Same = StartGridThumb(&Track, 0, 0, 20);
        ok_eq_int(First.left, Track.left);
        ok_eq_int(Last.right, Track.right);
        ok_eq_int(Last.right - Last.left, First.right - First.left);
        ok(Last.left > First.left && First.right - First.left >= 20, "Unusable thumb\n");
        ok(EqualRect(&Same, &Track), "Scrollbar shown for short content\n");
        ok(StartGridPage(Width, &Grid) <= Width && StartGridPage(Width, &Grid) > 0,
           "Invalid page width at %d\n", Width);
        ok(Grid.Rows >= 2 && Grid.Rows <= 6, "Invalid tile row count %d\n", Grid.Rows);
        for (i = 0; i < 80; ++i)
        {
            RECT Tile = StartGridTile(&Grid, i, FALSE);
            INT Offset = StartGridScroll(0, INT_MAX, &Tile, Width, Grid.Left);
            ok(Tile.top >= Grid.Top && Tile.bottom <= Height, "Tile %d outside %dx%d\n", i, Width, Height);
            ok(Tile.left - Offset >= 0 && Tile.right - Offset <= Width, "Tile %d is unreachable\n", i);
            for (j = 0; j < i; ++j)
            {
                RECT Other = StartGridTile(&Grid, j, FALSE), Overlap;
                ok(!IntersectRect(&Overlap, &Tile, &Other), "Overlapping tiles %d, %d\n", i, j);
            }
            OffsetRect(&Tile, -Offset, 0);
            ok_eq_int(StartGridScroll(Offset, INT_MAX, &Tile, Width, Grid.Left), Offset);
        }
    }
    ok(!StartGridKey(VK_RIGHT, TRUE) && StartGridKey(VK_RIGHT, FALSE), "Lost caret navigation\n");
    ok(!StartGridKey(VK_END, TRUE) && StartGridKey(VK_END, FALSE), "Lost end key\n");
    ok(StartGridKey(VK_UP, TRUE) && StartGridKey(VK_NEXT, TRUE), "Cannot navigate search results\n");
    ok(!StartGridKey('A', FALSE), "Lost type-to-search\n");
    ok_eq_int(StartGridScroll(0, 0, &Date, 320, 10), 0);
}
