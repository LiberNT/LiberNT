/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A shadow keeps its table while its window moves, and no frame writes a table it still reads
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <windows.h>
#include "base/system/dwm/shadowtables.h"
#include <hostcheck.h>
#include "rects.h"

static DWM_SHADOW_USE Tables[DWM_SHADOW_TABLES];

static DWM_SHADOW_KEY Shadow(LONG Width)
{
    DWM_SHADOW_KEY Key = { -24, -16, 0, 200, 0, 160, { 12.0f, 3.0f }, { 8, 2 }, { 180, 90 }, 255, 0 };

    Key.Width = Width;
    Key.Columns = Width + 48;
    return Key;
}

/* One shadow of a frame, drawn the way the compositor does it; says whether the table had to be written */
static BOOL DrawShadow(DWM_SHADOW_KEY Key, ULONG Frame, ULONG *Slot)
{
    BOOL Current = 2;

    *Slot = DwmChooseShadowTable(Tables, ARRAYSIZE(Tables), &Key, Frame, &Current);
    HOST_CHECK(*Slot < ARRAYSIZE(Tables) && (Current == TRUE || Current == FALSE));
    Tables[*Slot].LastFrame = Frame;
    Tables[*Slot].Key = Key;
    Tables[*Slot].Valid = TRUE;
    return !Current;
}

int main(void)
{
    static const ULONG Starts[] = { 1, 0xFFFFFFF0 };
    ULONG Start, Step, Index, Slot, First[DWM_SHADOW_TABLES + 1], Written;
    DWM_SHADOW_KEY Key;

    for (Start = 0; Start < ARRAYSIZE(Starts); Start++)
    {
        ZeroMemory(Tables, sizeof(Tables));

        /* As many windows as there are tables: each is written once and never again */
        for (Step = 0; Step < 40; Step++)
        {
            ULONG Seen = 0;

            for (Index = 0; Index < DWM_SHADOW_TABLES; Index++)
            {
                HOST_CHECK(DrawShadow(Shadow(300 + Index), Starts[Start] + Step, &Slot) == (Step == 0));
                HOST_CHECK(!(Seen & (1u << Slot)));
                Seen |= 1u << Slot;
                if (Step == 0)
                    First[Index] = Slot;
                HOST_CHECK(Slot == First[Index]);
            }
        }

        /* A new shadow takes the table unused for the longest time, never one this frame already draws from */
        Step = Starts[Start] + 40;
        for (Index = 1; Index < DWM_SHADOW_TABLES; Index++)
            HOST_CHECK(!DrawShadow(Shadow(300 + Index), Step, &Slot));
        HOST_CHECK(DrawShadow(Shadow(900), Step, &Slot) && Slot == First[0]);
        HOST_CHECK(DrawShadow(Shadow(300), Step + 1, &Slot));

        /* Two windows that change their size in every frame write two tables, one each */
        for (Index = 0; Index < 30; Index++)
        {
            ULONG Other;

            HOST_CHECK(DrawShadow(Shadow(1000 + 2 * Index), Step + 2 + Index, &Slot));
            HOST_CHECK(DrawShadow(Shadow(1001 + 2 * Index), Step + 2 + Index, &Other));
            HOST_CHECK(Slot != Other);
        }
    }

    /* The screen edges cut a shadow off without changing its table, until it is longer than a texture */
    for (Index = 0; Index < 400; Index++)
    {
        const RECT Extent = { -24, -12, 324, 232 }, Huge = { -24, -12, 20024, 232 };
        const LONG X = (LONG)Index * 3 - 300;
        const RECT Bounds = { max(0L, X - 24), 88, min(800L, X + 324), 332 };
        RECT Range;

        DwmShadowTableRange(&Bounds, &Extent, X, 100, &Range);
        HOST_CHECK(EqualRect(&Range, &Extent));
        DwmShadowTableRange(&Bounds, &Huge, X, 100, &Range);
        HOST_CHECK(Range.left == Bounds.left - X && Range.right == Bounds.right - X);
        HOST_CHECK(Range.top == -12 && Range.bottom == 232);
    }

    /* Everything a table is made of tells two shadows apart */
    for (Index = 0; Index < sizeof(Key) / sizeof(ULONG); Index++)
    {
        ZeroMemory(Tables, sizeof(Tables));
        Key = Shadow(300);
        Written = DrawShadow(Key, 1, &Slot);
        ((ULONG *)&Key)[Index] ^= 1;
        Written += DrawShadow(Key, 2, &Slot);
        HOST_CHECK_MSG(Written == 2, "field %u: %u tables written", Index, Written);
    }

    return HOST_CHECK_DONE();
}
