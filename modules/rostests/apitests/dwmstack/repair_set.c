/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the parts of the screen a frame draws again are disjoint and leave nothing out
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <libernt/dwmframe.h>
#include "../../../../base/system/dwm/gpugeometry.h"
#include "../../../../base/system/dwm/gpurepair.h"

#define GRID 48

static ULONG Seed = 1;

static LONG
Next(LONG Limit)
{
    Seed = Seed * 1103515245 + 12345;
    return (LONG)((Seed >> 16) % (ULONG)Limit);
}

static VOID
TestRandomSets(VOID)
{
    ULONG Round, Index, Count, Missing = 0, Twice = 0, Empty = 0;
    static BYTE Wanted[GRID][GRID], Held[GRID][GRID];

    for (Round = 0; Round < 4000; ++Round)
    {
        DWM_REPAIR_SET Set = {0};
        LONG X, Y;

        ZeroMemory(Wanted, sizeof(Wanted));
        ZeroMemory(Held, sizeof(Held));
        Count = 1 + Next(40);
        for (Index = 0; Index < Count; ++Index)
        {
            RECT Rect;

            Rect.left = Next(GRID);
            Rect.top = Next(GRID);
            Rect.right = Rect.left + Next(min(GRID - Rect.left, (Round & 1) ? 6 : GRID) + 1);
            Rect.bottom = Rect.top + Next(min(GRID - Rect.top, (Round & 2) ? 6 : GRID) + 1);
            for (Y = Rect.top; Y < Rect.bottom; ++Y)
                for (X = Rect.left; X < Rect.right; ++X)
                    Wanted[Y][X] = 1;
            DwmRepairAdd(&Set, Rect);
        }
        for (Index = 0; Index < Set.Count; ++Index)
        {
            const RECT *Part = &Set.Parts[Index];

            Empty += IsRectEmpty(Part);
            for (Y = Part->top; Y < Part->bottom; ++Y)
                for (X = Part->left; X < Part->right; ++X)
                    ++Held[Y][X];
        }
        for (Y = 0; Y < GRID; ++Y)
        {
            for (X = 0; X < GRID; ++X)
            {
                Missing += Wanted[Y][X] && !Held[Y][X];
                Twice += Held[Y][X] > 1;
            }
        }
    }
    ok(Missing == 0, "%lu changed pixels are in no part\n", Missing);
    ok(Twice == 0, "%lu pixels are in more than one part\n", Twice);
    ok(Empty == 0, "%lu parts are empty\n", Empty);
}

static LONGLONG
SetArea(const DWM_REPAIR_SET *Set)
{
    LONGLONG Area = 0;
    ULONG Index;

    for (Index = 0; Index < Set->Count; ++Index)
        Area += DwmRepairArea(&Set->Parts[Index]);
    return Area;
}

static VOID
TestBlurRegions(VOID)
{
    const RECTL Rects[] = {{0, 0, 1920, 1080}, {0, 0, 100, 100}, {120, 40, 160, 80}};
    const RECT Cursor = {1800, 900, 1832, 932}, Edge = {123, 10, 124, 11};
    const BOOL Cached[] = {TRUE};
    DWM_REPAIR_SET Set = {0};
    DWM_WIN Windows[2] = {0};
    DWM_WIN *Window = Windows;

    Window->cx = 1920;
    Window->cy = 1080;
    Window->BlurFlags = DWM_BLUR_ENABLE;
    Window->BlurRectBase = 1;
    Window->BlurRectCount = 1;
    DwmRepairAdd(&Set, Cursor);
    DwmRepairExpandBlur(&Set, 1920, 1080, Windows, 1, 0, 0, 24, Rects, 3, NULL);
    ok(SetArea(&Set) == 1024, "Distant pointer repaired %ld pixels\n", (LONG)SetArea(&Set));

    Set.Count = 0;
    DwmRepairAdd(&Set, Edge);
    DwmRepairExpandBlur(&Set, 1920, 1080, Windows, 1, 0, 0, 24, Rects, 3, Cached);
    ok(SetArea(&Set) == 1, "Pinned capture expanded damage\n");
    DwmRepairExpandBlur(&Set, 1920, 1080, Windows, 1, 0, 0, 24, Rects, 3, NULL);
    ok(SetArea(&Set) == 124 * 124, "Missing sampling border\n");

    Window->BlurRectCount = 2;
    Window->x = -60;
    DwmRepairExpandBlur(&Set, 1920, 1080, Windows, 1, -50, 0, 24, Rects, 3, NULL);
    ok(SetArea(&Set) == 174 * 124, "Wrong clipped region union\n");

    Windows[1] = *Window;
    Windows[1].x = 80;
    Set.Count = 0;
    DwmRepairAdd(&Set, Cursor);
    Window->BlurRectBase = 2;
    Window->x = 0;
    DwmRepairExpandBlur(&Set, 1920, 1080, Windows, 1, 0, 0, 24, Rects, 3, NULL);
    ok(SetArea(&Set) == 1920 * 1080, "Truncated region list missed full repair\n");

    Set.Count = 0;
    Window->BlurRectBase = 1;
    Window->BlurRectCount = 1;
    DwmRepairAdd(&Set, ((RECT){230, 5, 231, 6}));
    DwmRepairExpandBlur(&Set, 1920, 1080, Windows, 2, 0, 0, 24, Rects, 3, NULL);
    ok(SetArea(&Set) == 264 * 124, "Overlapping captures did not reach closure\n");
    Window->BlurFlags |= DWM_BLUR_REGION_ENTIRE_WINDOW;
    DwmRepairExpandBlur(&Set, 1920, 1080, Windows, 1, 0, 0, 24, Rects, 3, NULL);
    ok(SetArea(&Set) == 1920 * 1080, "Whole-window blur missed full repair\n");
}

START_TEST(repair_set)
{
    const RECT Window = {60, 60, 360, 780}, Screen = {0, 0, 1280, 800};
    DWM_REPAIR_SET Set = {0};
    DWM_WIN Bar = {0};
    LONGLONG Area;

    TestRandomSets();
    TestBlurRegions();

    /* A window that reaches into a glass bar as wide as the screen */
    Bar.y = 760;
    Bar.cx = 1280;
    Bar.cy = 40;
    Bar.BaseUpdateId = 1;
    Bar.BackdropType = DWM_BACKDROP_TRANSIENT;
    Bar.BackdropRegion = DWM_BACKDROP_REGION_WINDOW;
    Bar.BackdropGlass = DWM_BACKDROP_GLASS(40, 170);
    Bar.BlurFlags = DWM_BLUR_INSIDE_WINDOW;
    DwmRepairAdd(&Set, Window);
    DwmRepairExpandBlur(&Set, Screen.right, Screen.bottom, &Bar, 1, 0, 0, 24, NULL, 0, NULL);
    Area = SetArea(&Set);
    ok(DwmRepairHeld(&Set, &Window) == DwmRepairArea(&Window), "The window is not drawn whole\n");
    SetRect(&Set.Parts[15], 0, 760, 1280, 800);
    ok(DwmRepairHeld(&Set, &Set.Parts[15]) == 1280 * 40, "The bar is not drawn whole\n");
    ok(Area <= 300 * 720 + 1280 * 104 && Area < DwmRepairArea(&Screen) / 2,
       "%ld pixels are drawn for a window of %d and a bar of %d\n", (LONG)Area, 300 * 720, 1280 * 40);
}
