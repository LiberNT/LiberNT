/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The zones a dragged window is arranged from and the place each arrangement gives, over one and two monitors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/userp.h"
#include "subsystems/win/win32k/win32kfull/arrange.h"
#include <hostrt.h>

#define LEFT W32K_ARRANGE_LEFT
#define RIGHT W32K_ARRANGE_RIGHT
#define TOP W32K_ARRANGE_TOP
#define BOTTOM W32K_ARRANGE_BOTTOM

static const RECT One[] = { { 0, 0, 1280, 800 } };
static const RECT OneWork[] = { { 0, 0, 1280, 752 } };
static const RECT Two[] = { { 0, 0, 1280, 800 }, { 1280, 0, 2560, 800 } };
static const RECT TwoWork[] = { { 0, 0, 1280, 752 }, { 1280, 0, 2560, 752 } };
static const RECT Stacked[] = { { 0, 0, 1280, 800 }, { 0, -800, 1280, 0 } };
static const RECT StackedWork[] = { { 0, 0, 1280, 752 }, { 0, -800, 1280, -48 } };

static VOID Zone(const RECT *Monitors, const RECT *Work, ULONG Count, ULONG Dpi, LONG X, LONG Y, ULONG Expected, ULONG Monitor)
{
    POINT Point = { X, Y };
    RECT Area;
    ULONG Result = W32kArrangeZone(Monitors, Work, Count, Point, Dpi, &Area);

    HOST_CHECK_MSG(Result == Expected, "%ld,%ld at %lu dpi gives %lx, expected %lx", (long)X, (long)Y, (unsigned long)Dpi,
                   (unsigned long)Result, (unsigned long)Expected);
    HOST_CHECK_MSG(Area.left == Work[Monitor].left && Area.top == Work[Monitor].top && Area.right == Work[Monitor].right &&
                   Area.bottom == Work[Monitor].bottom, "%ld,%ld is on another monitor", (long)X, (long)Y);
}

static VOID TestOneMonitor(VOID)
{
    POINT Outside = { 1280, 10 };
    RECT Area;

    Zone(One, OneWork, 1, 96, 0, 400, LEFT, 0);
    Zone(One, OneWork, 1, 96, 63, 400, LEFT, 0);
    Zone(One, OneWork, 1, 96, 64, 400, 0, 0);
    Zone(One, OneWork, 1, 96, 1215, 400, 0, 0);
    Zone(One, OneWork, 1, 96, 1216, 400, RIGHT, 0);
    Zone(One, OneWork, 1, 96, 1279, 400, RIGHT, 0);
    Zone(One, OneWork, 1, 96, 640, 0, TOP, 0);
    Zone(One, OneWork, 1, 96, 640, 7, TOP, 0);
    Zone(One, OneWork, 1, 96, 640, 8, 0, 0);
    Zone(One, OneWork, 1, 96, 640, 751, 0, 0);
    Zone(One, OneWork, 1, 96, 10, 138, LEFT | TOP, 0);
    Zone(One, OneWork, 1, 96, 10, 139, LEFT, 0);
    Zone(One, OneWork, 1, 96, 138, 0, LEFT | TOP, 0);
    Zone(One, OneWork, 1, 96, 139, 0, TOP, 0);
    Zone(One, OneWork, 1, 96, 1141, 0, RIGHT | TOP, 0);
    Zone(One, OneWork, 1, 96, 1140, 0, TOP, 0);
    Zone(One, OneWork, 1, 96, 10, 612, LEFT, 0);
    Zone(One, OneWork, 1, 96, 10, 613, LEFT | BOTTOM, 0);
    Zone(One, OneWork, 1, 96, 1279, 799, RIGHT | BOTTOM, 0);
    Zone(One, OneWork, 1, 192, 127, 400, LEFT, 0);
    Zone(One, OneWork, 1, 192, 128, 400, 0, 0);
    Zone(One, OneWork, 1, 192, 640, 15, TOP, 0);
    Zone(One, OneWork, 1, 192, 640, 16, 0, 0);

    HOST_CHECK(W32kArrangeZone(One, OneWork, 1, Outside, 96, &Area) == 0);
    HOST_CHECK(Area.left == 0 && Area.top == 0 && Area.right == 0 && Area.bottom == 0);
    HOST_CHECK(W32kArrangeZone(One, OneWork, 0, Outside, 96, &Area) == 0);
}

static VOID TestSharedEdges(VOID)
{
    Zone(Two, TwoWork, 2, 96, 0, 400, LEFT, 0);
    Zone(Two, TwoWork, 2, 96, 1279, 400, 0, 0);
    Zone(Two, TwoWork, 2, 96, 1280, 400, 0, 1);
    Zone(Two, TwoWork, 2, 96, 2559, 400, RIGHT, 1);
    Zone(Two, TwoWork, 2, 96, 1279, 0, TOP, 0);
    Zone(Two, TwoWork, 2, 96, 1280, 0, TOP, 1);
    Zone(Stacked, StackedWork, 2, 96, 640, 0, 0, 0);
    Zone(Stacked, StackedWork, 2, 96, 640, -800, TOP, 1);
}

static VOID Place(ULONG Arrangement, LONG MinX, LONG MinY, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    POINT Min = { MinX, MinY };
    RECT Rect = { 200, 150, 700, 550 };

    HOST_CHECK(W32kIsArrangement(Arrangement));
    W32kArrangeRect(&OneWork[0], Arrangement, &Min, &Rect);
    HOST_CHECK_MSG(Rect.left == Left && Rect.top == Top && Rect.right == Right && Rect.bottom == Bottom,
                   "%lx with %ld,%ld gives %ld,%ld-%ld,%ld", (unsigned long)Arrangement, (long)MinX, (long)MinY, (long)Rect.left,
                   (long)Rect.top, (long)Rect.right, (long)Rect.bottom);
}

static VOID TestPlaces(VOID)
{
    static const ULONG Bad[] = { 0, TOP, BOTTOM, LEFT | RIGHT, LEFT | TOP | BOTTOM, RIGHT | TOP | BOTTOM, 0xf, 0x10, LEFT | 0x10 };
    ULONG Index;

    Place(LEFT, 136, 39, 0, 0, 640, 752);
    Place(RIGHT, 136, 39, 640, 0, 1280, 752);
    Place(LEFT | TOP, 136, 39, 0, 0, 640, 376);
    Place(LEFT | BOTTOM, 136, 39, 0, 376, 640, 752);
    Place(RIGHT | TOP, 136, 39, 640, 0, 1280, 376);
    Place(RIGHT | BOTTOM, 136, 39, 640, 376, 1280, 752);
    Place(LEFT | RIGHT | TOP, 136, 39, 0, 0, 1280, 376);
    Place(LEFT | RIGHT | BOTTOM, 136, 39, 0, 376, 1280, 752);
    Place(TOP | BOTTOM, 136, 39, 200, 0, 700, 752);
    Place(LEFT, 900, 39, 0, 0, 900, 752);
    Place(RIGHT, 900, 39, 380, 0, 1280, 752);
    Place(LEFT | BOTTOM, 136, 500, 0, 252, 640, 752);
    for (Index = 0; Index < RTL_NUMBER_OF(Bad); Index++)
        HOST_CHECK_MSG(!W32kIsArrangement(Bad[Index]), "%lx is taken", (unsigned long)Bad[Index]);
}

int main(void)
{
    TestOneMonitor();
    TestSharedEdges();
    TestPlaces();
    return HOST_CHECK_DONE();
}
