/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The points of a curve left of or above the origin are those of the same curve moved there
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <wdm.h>
#include <hostcheck.h>
#include <hostrt.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef int32_t INT;
typedef struct { LONG x, y; } POINT, *PPOINT;

#define W32K_TAG_PATH 'pK3W'
#define W32K_PATH_MAX_POINTS 0x10000000UL

#include "bezier_code.h"

int main(void)
{
    static const POINT Shape[] = { { 0, 0 }, { 40, 90 }, { 120, -60 }, { 200, 30 }, { 260, 90 }, { 300, -20 }, { 340, 10 } };
    static const POINT Moves[] = { { 0, 0 }, { -170, -15 }, { -1000, 500 }, { 700, -900 }, { -100000, -100000 } };
    POINT Moved[RTL_NUMBER_OF(Shape)];
    PPOINT Expected, Points;
    ULONG ExpectedCount, Count, Index, Move;

    Expected = W32kBezierPoints(Shape, RTL_NUMBER_OF(Shape), &ExpectedCount);
    HOST_CHECK(Expected != NULL && ExpectedCount > 8);
    for (Move = 0; Move < RTL_NUMBER_OF(Moves); Move++)
    {
        for (Index = 0; Index < RTL_NUMBER_OF(Shape); Index++)
        {
            Moved[Index].x = Shape[Index].x + Moves[Move].x;
            Moved[Index].y = Shape[Index].y + Moves[Move].y;
        }
        Points = W32kBezierPoints(Moved, RTL_NUMBER_OF(Moved), &Count);
        HOST_CHECK(Points != NULL);
        HOST_CHECK(Points[0].x == Moved[0].x && Points[0].y == Moved[0].y);
        HOST_CHECK(Points[Count - 1].x == Moved[6].x && Points[Count - 1].y == Moved[6].y);
        for (Index = 0; Index < Count; Index++)
            HOST_CHECK(Points[Index].x >= Moves[Move].x && Points[Index].x <= Moves[Move].x + 340);
        ExFreePoolWithTag(Points, W32K_TAG_PATH);
    }
    ExFreePoolWithTag(Expected, W32K_TAG_PATH);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
