/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Where the display arrangement picture draws displays and where a dragged display lands
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windows.h>
#include "systemsettings/arrange.h"

#define SNAP 60

typedef struct _PLACE_CASE
{
    PCSTR Name;
    ULONG Count;
    RECTL Before[3];
    ULONG Index;
    POINTL Drop;
    BOOL Placed;
    RECTL After[3];
} PLACE_CASE;

static void
SetRectl(RECTL *Rect, LONG Left, LONG Top, LONG Width, LONG Height)
{
    Rect->left = Left;
    Rect->top = Top;
    Rect->right = Left + Width;
    Rect->bottom = Top + Height;
}

static void
TestFit(void)
{
    RECTL Displays[3], Tiles[3];
    ARRANGE_FIT Fit;
    LONG Width[2], Height[2];
    ULONG i;

    SetRectl(&Displays[0], 0, 0, 3840, 2160);
    SetRectl(&Displays[1], 3840, 0, 1920, 1080);
    ArrangeFit(Displays, 2, 600, 300, 10, &Fit);
    for (i = 0; i < 2; i++)
    {
        ArrangeToPicture(&Fit, &Displays[i], &Tiles[i]);
        Width[i] = Tiles[i].right - Tiles[i].left;
        Height[i] = Tiles[i].bottom - Tiles[i].top;
    }
    ok(abs(Width[0] - 2 * Width[1]) <= 1 && abs(Height[0] - 2 * Height[1]) <= 1,
       "a 3840x2160 display is drawn %ldx%ld next to %ldx%ld for 1920x1080, expected twice the size\n", Width[0],
       Height[0], Width[1], Height[1]);
    ok(Tiles[0].left == 10 && Tiles[1].right == 590 && Tiles[0].right == Tiles[1].left,
       "the tiles span %ld-%ld and %ld-%ld, expected 10 to 590 and touching\n", Tiles[0].left, Tiles[0].right,
       Tiles[1].left, Tiles[1].right);
    ok(Tiles[0].top + Tiles[0].bottom == 300 || Tiles[0].top + Tiles[0].bottom == 299 || Tiles[0].top + Tiles[0].bottom == 301,
       "the tiles span %ld-%ld vertically, expected centred in 300\n", Tiles[0].top, Tiles[0].bottom);
    ok(ArrangeToDesktop(&Fit, 12) == 119, "12 picture pixels are %ld desktop pixels, expected 119\n",
       ArrangeToDesktop(&Fit, 12));
    ok(ArrangeHitTest(&Fit, Displays, 2, -1, (Tiles[0].left + Tiles[0].right) / 2, (Tiles[0].top + Tiles[0].bottom) / 2) == 0,
       "the middle of tile 1 is not display 1\n");
    ok(ArrangeHitTest(&Fit, Displays, 2, -1, (Tiles[1].left + Tiles[1].right) / 2, (Tiles[1].top + Tiles[1].bottom) / 2) == 1,
       "the middle of tile 2 is not display 2\n");
    ok(ArrangeHitTest(&Fit, Displays, 2, 0, 5, 5) == -1, "the margin hits a display\n");
    ok(ArrangeHitTest(&Fit, Displays, 2, 0, Tiles[1].left, Tiles[1].top + 1) == 1,
       "the shared edge belongs to display %ld, expected the display right of it\n",
       ArrangeHitTest(&Fit, Displays, 2, 0, Tiles[1].left, Tiles[1].top + 1));
    ok(ArrangeHitTest(&Fit, Displays, 2, 1, Tiles[1].left, Tiles[1].bottom + 1) == -1,
       "the empty corner below display 2 hits a display\n");

    SetRectl(&Displays[0], 0, 0, 1080, 1920);
    SetRectl(&Displays[1], 1080, 0, 1920, 1080);
    ArrangeFit(Displays, 2, 300, 300, 0, &Fit);
    ArrangeToPicture(&Fit, &Displays[0], &Tiles[0]);
    ArrangeToPicture(&Fit, &Displays[1], &Tiles[1]);
    ok(Tiles[0].right - Tiles[0].left == Tiles[1].bottom - Tiles[1].top &&
       Tiles[0].bottom - Tiles[0].top == Tiles[1].right - Tiles[1].left,
       "a portrait display is drawn %ldx%ld next to %ldx%ld for the same display in landscape\n",
       Tiles[0].right - Tiles[0].left, Tiles[0].bottom - Tiles[0].top, Tiles[1].right - Tiles[1].left,
       Tiles[1].bottom - Tiles[1].top);

    SetRectl(&Displays[0], 0, 0, 1920, 1080);
    SetRectl(&Displays[1], -1280, 280, 1280, 800);
    SetRectl(&Displays[2], 0, -2160, 3840, 2160);
    ArrangeFit(Displays, 3, 400, 250, 12, &Fit);
    for (i = 0; i < 3; i++)
    {
        ArrangeToPicture(&Fit, &Displays[i], &Tiles[i]);
        ok(Tiles[i].left >= 12 && Tiles[i].top >= 12 && Tiles[i].right <= 388 && Tiles[i].bottom <= 238,
           "display %lu is drawn at (%ld,%ld)-(%ld,%ld), outside the 400x250 picture's margin\n", i + 1, Tiles[i].left,
           Tiles[i].top, Tiles[i].right, Tiles[i].bottom);
    }
}

static void
TestPlace(void)
{
    static const PLACE_CASE Cases[] =
    {
        { "right, offset", 2, { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } }, 1, { 2000, 300 }, TRUE,
          { { 0, 0, 1920, 1080 }, { 1920, 300, 3840, 1380 } } },
        { "right, top lined up", 2, { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } }, 1, { 2000, 40 }, TRUE,
          { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } } },
        { "above, offset", 2, { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } }, 1, { 500, -1200 }, TRUE,
          { { 0, 0, 1920, 1080 }, { 500, -1080, 2420, 0 } } },
        { "below, right edge lined up", 2, { { 0, 0, 1920, 1080 }, { 1920, 0, 3200, 800 } }, 1, { 700, 1150 }, TRUE,
          { { 0, 0, 1920, 1080 }, { 640, 1080, 1920, 1880 } } },
        { "left, bottom lined up", 2, { { 0, 0, 1920, 1080 }, { 1920, 0, 3200, 800 } }, 1, { -1400, 300 }, TRUE,
          { { 0, 0, 1920, 1080 }, { -1280, 280, 0, 1080 } } },
        { "corner only", 2, { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } }, 1, { 1950, 1100 }, TRUE,
          { { 0, 0, 1920, 1080 }, { 1920, 1020, 3840, 2100 } } },
        { "dropped on the main display", 2, { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } }, 1, { 500, 300 }, TRUE,
          { { 0, 0, 1920, 1080 }, { 500, 1080, 2420, 2160 } } },
        { "main display dragged right", 2, { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } }, 0, { 3900, 0 }, TRUE,
          { { 0, 0, 1920, 1080 }, { -1920, 0, 0, 1080 } } },
        { "middle of three moved above the first", 3,
          { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 }, { 3840, 0, 5760, 1080 } }, 1, { 0, -1100 }, TRUE,
          { { 0, 0, 1920, 1080 }, { 0, -1080, 1920, 0 }, { 1920, 0, 3840, 1080 } } },
        { "duplicated display", 2, { { 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 } }, 1, { 2000, 0 }, FALSE,
          { { 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 } } },
    };
    RECTL Displays[3];
    ULONG Index, i;
    BOOL Placed;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        const PLACE_CASE *Case = &Cases[Index];

        memcpy(Displays, Case->Before, sizeof(Displays));
        Placed = ArrangePlace(Displays, Case->Count, Case->Index, 0, Case->Drop.x, Case->Drop.y, SNAP);
        ok(Placed == Case->Placed, "%s: ArrangePlace returned %d\n", Case->Name, Placed);
        for (i = 0; i < Case->Count; i++)
        {
            ok(Displays[i].left == Case->After[i].left && Displays[i].top == Case->After[i].top &&
               Displays[i].right == Case->After[i].right && Displays[i].bottom == Case->After[i].bottom,
               "%s: display %lu is at (%ld,%ld)-(%ld,%ld), expected (%ld,%ld)-(%ld,%ld)\n", Case->Name, i + 1,
               Displays[i].left, Displays[i].top, Displays[i].right, Displays[i].bottom, Case->After[i].left,
               Case->After[i].top, Case->After[i].right, Case->After[i].bottom);
        }
        ok(MultiLayoutValid(Displays, Case->Count), "%s: the layout is not valid\n", Case->Name);
    }
}

static void
TestNudge(void)
{
    static const struct
    {
        PCSTR Name;
        RECTL Before[2];
        ULONG Index;
        LONG StepX, StepY;
        BOOL Moved;
        RECTL After[2];
    } Cases[] =
    {
        { "down along the edge", { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } }, 1, 0, 1, TRUE,
          { { 0, 0, 1920, 1080 }, { 1920, 120, 3840, 1200 } } },
        { "up along the edge", { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } }, 1, 0, -1, TRUE,
          { { 0, 0, 1920, 1080 }, { 1920, -120, 3840, 960 } } },
        { "down round the corner", { { 0, 0, 1920, 1080 }, { 1920, 1020, 3840, 2100 } }, 1, 0, 1, TRUE,
          { { 0, 0, 1920, 1080 }, { 1860, 1080, 3780, 2160 } } },
        { "away from the main display", { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } }, 1, 1, 0, FALSE,
          { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } } },
        { "main display down", { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } }, 0, 0, 1, TRUE,
          { { 0, 0, 1920, 1080 }, { 1920, -120, 3840, 960 } } },
        { "both arrows", { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } }, 1, 1, 1, FALSE,
          { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } } },
    };
    RECTL Displays[2];
    ULONG Index, i;
    BOOL Moved;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        memcpy(Displays, Cases[Index].Before, sizeof(Displays));
        Moved = ArrangeNudge(Displays, 2, Cases[Index].Index, 0, Cases[Index].StepX, Cases[Index].StepY, SNAP);
        ok(Moved == Cases[Index].Moved, "%s: ArrangeNudge returned %d\n", Cases[Index].Name, Moved);
        for (i = 0; i < 2; i++)
        {
            ok(Displays[i].left == Cases[Index].After[i].left && Displays[i].top == Cases[Index].After[i].top &&
               Displays[i].right == Cases[Index].After[i].right && Displays[i].bottom == Cases[Index].After[i].bottom,
               "%s: display %lu is at (%ld,%ld)-(%ld,%ld), expected (%ld,%ld)-(%ld,%ld)\n", Cases[Index].Name, i + 1,
               Displays[i].left, Displays[i].top, Displays[i].right, Displays[i].bottom, Cases[Index].After[i].left,
               Cases[Index].After[i].top, Cases[Index].After[i].right, Cases[Index].After[i].bottom);
        }
    }
}

static void
TestRemove(void)
{
    static const struct
    {
        PCSTR Name;
        ULONG Count;
        RECTL Before[3];
        ULONG Index, Main;
        BOOL Removed;
        ULONG NewMain;
        RECTL After[3];
    } Cases[] =
    {
        { "the display at the end", 3, { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 }, { 3840, 0, 4864, 768 } }, 2, 0, TRUE, 0,
          { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } } },
        { "the display in the middle", 3, { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 }, { 3840, 0, 4864, 768 } }, 1, 0, TRUE, 0,
          { { 0, 0, 1920, 1080 }, { 1920, 0, 2944, 768 } } },
        { "a display before the main one", 3, { { -1024, 0, 0, 768 }, { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } }, 0, 1, TRUE, 0,
          { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } } },
        { "the main display", 3, { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 }, { 3840, 0, 4864, 768 } }, 0, 0, TRUE, 0,
          { { 0, 0, 1920, 1080 }, { 1920, 0, 2944, 768 } } },
        { "the main display, a later one shows its picture", 3,
          { { 1920, 0, 2944, 768 }, { 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 } }, 1, 1, TRUE, 1,
          { { 1920, 0, 2944, 768 }, { 0, 0, 1920, 1080 } } },
        { "one of two that show one picture", 3,
          { { 0, 0, 1920, 1080 }, { 1920, 0, 2944, 768 }, { 1920, 0, 2944, 768 } }, 2, 0, TRUE, 0,
          { { 0, 0, 1920, 1080 }, { 1920, 0, 2944, 768 } } },
        { "one of two", 2, { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } }, 0, 0, TRUE, 0, { { 0, 0, 1920, 1080 } } },
        { "the only display", 1, { { 0, 0, 1920, 1080 } }, 0, 0, FALSE, 0, { { 0, 0, 1920, 1080 } } },
        { "a display that is not there", 2, { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } }, 2, 0, FALSE, 0,
          { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } } },
    };
    RECTL Displays[3];
    ULONG Index, i, Count, Main;
    BOOL Removed;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        memcpy(Displays, Cases[Index].Before, sizeof(Displays));
        Count = Cases[Index].Count;
        Main = Cases[Index].Main;
        Removed = ArrangeRemove(Displays, &Count, Cases[Index].Index, &Main, SNAP);
        ok(Removed == Cases[Index].Removed, "%s: ArrangeRemove returned %d\n", Cases[Index].Name, Removed);
        ok(Count == Cases[Index].Count - (Cases[Index].Removed ? 1 : 0), "%s: %lu displays are left\n", Cases[Index].Name, Count);
        ok(Main == Cases[Index].NewMain, "%s: display %lu is the main one, expected %lu\n", Cases[Index].Name, Main + 1,
           Cases[Index].NewMain + 1);
        for (i = 0; i < Count; i++)
        {
            ok(MultiLayoutSame(&Displays[i], &Cases[Index].After[i]),
               "%s: display %lu is at (%ld,%ld)-(%ld,%ld), expected (%ld,%ld)-(%ld,%ld)\n", Cases[Index].Name, i + 1,
               Displays[i].left, Displays[i].top, Displays[i].right, Displays[i].bottom, Cases[Index].After[i].left,
               Cases[Index].After[i].top, Cases[Index].After[i].right, Cases[Index].After[i].bottom);
        }
    }
}

static void
TestMoveHolds(void)
{
    static const RECTL Moved[2] = { { 0, 0, 1920, 1080 }, { -1920, 120, 0, 1200 } };
    static const RECTL Current[2] = { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } };
    static const RECTL Narrower[2] = { { 0, 0, 1920, 1080 }, { 1920, 0, 2944, 1080 } };
    static const RECTL Lower[2] = { { 0, 0, 1920, 1200 }, { 1920, 0, 3840, 1080 } };

    ok(ArrangeMoveHolds(Moved, Current, 2), "a move is lost although no display changed its size\n");
    ok(!ArrangeMoveHolds(Moved, Narrower, 2), "a move keeps the old width of a display\n");
    ok(!ArrangeMoveHolds(Moved, Lower, 2), "a move keeps the old height of a display\n");
}

static void
TestTargetTaken(void)
{
    static const struct
    {
        PCSTR Name;
        UINT32 Adapter, Target;
        BOOL Active, Taken, TakenOnceChosen;
    } Cases[] =
    {
        { "the monitor a display is on", 10, 0, TRUE, FALSE, FALSE },
        { "that monitor for another display", 10, 0, FALSE, TRUE, TRUE },
        { "a free monitor", 10, 1, FALSE, FALSE, TRUE },
        { "another free monitor", 10, 2, FALSE, FALSE, FALSE },
        { "a monitor of another card with the same number", 20, 1, FALSE, FALSE, FALSE },
    };
    DISPLAYCONFIG_PATH_INFO All[ARRAYSIZE(Cases)], Chosen;
    BOOL Taken;
    ULONG i;

    ZeroMemory(All, sizeof(All));
    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        All[i].targetInfo.adapterId.LowPart = Cases[i].Adapter;
        All[i].targetInfo.id = Cases[i].Target;
        All[i].flags = Cases[i].Active ? DISPLAYCONFIG_PATH_ACTIVE : 0;
    }
    Chosen = All[2];
    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Taken = ArrangeTargetTaken(&All[i], All, ARRAYSIZE(All), NULL, 0);
        ok(Taken == Cases[i].Taken, "%s: taken is %d\n", Cases[i].Name, Taken);
        Taken = ArrangeTargetTaken(&All[i], All, ARRAYSIZE(All), &Chosen, 1);
        ok(Taken == Cases[i].TakenOnceChosen, "%s: taken is %d once the free monitor is chosen\n", Cases[i].Name, Taken);
    }
}

START_TEST(ArrangeLayout)
{
    TestTargetTaken();
    TestFit();
    TestPlace();
    TestNudge();
    TestRemove();
    TestMoveHolds();
}
