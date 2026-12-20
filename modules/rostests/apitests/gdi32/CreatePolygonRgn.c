/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the regions CreatePolygonRgn builds from points at the limits of the region range
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static void
CheckPolygon(const char *What, const POINT *Points, INT Count, INT Type, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    HRGN Region;
    RECT Box;
    INT Got;

    SetLastError(0xdeadbeef);
    Region = CreatePolygonRgn(Points, Count, ALTERNATE);
    ok(Region != NULL, "%s: no region, last error %lu\n", What, GetLastError());
    if (Region == NULL)
        return;
    ok(GetLastError() == 0xdeadbeef, "%s: last error %lu\n", What, GetLastError());
    SetRect(&Box, -1, -1, -1, -1);
    Got = GetRgnBox(Region, &Box);
    ok(Got == Type, "%s: region type %d\n", What, Got);
    ok(Box.left == Left && Box.top == Top && Box.right == Right && Box.bottom == Bottom,
       "%s: box %ld,%ld-%ld,%ld\n", What, Box.left, Box.top, Box.right, Box.bottom);
    DeleteObject(Region);
}

START_TEST(CreatePolygonRgn)
{
    static const POINT Inside[] = { { 0, 0 }, { 10, 0 }, { 0, 2 } };
    static const POINT NearX[] = { { 0, 0 }, { 0x7FFFFFF, 0 }, { 0, 1 } };
    static const POINT FarX[] = { { 0, 0 }, { 0x8000000, 0 }, { 0, 1 } };
    static const POINT FarNegativeX[] = { { -0x8000001, 0 }, { 0, 0 }, { 0, 1 } };
    static const POINT FarY[] = { { 0, 0x8000000 }, { 10, 0x8000000 }, { 0, 0x8000001 } };
    static const POINT NearTop[] = { { 0, -0x8000000 }, { 10, -0x8000000 }, { 10, -0x7FFFFFF }, { 0, -0x7FFFFFF } };
    static const POINT Overflow[] = { { 0, 0 }, { 1, 0 }, { 0, (LONG)0x80000000 } };
    static const POINT FarRect[] = { { 0, 0x8000000 }, { 10, 0x8000000 }, { 10, 0x8000001 }, { 0, 0x8000001 } };
    static const POINT FarRectClosed[] = { { 0, 0x8000000 }, { 10, 0x8000000 }, { 10, 0x8000001 }, { 0, 0x8000001 },
                                           { 0, 0x8000000 } };
    static const POINT FarRectOtherWay[] = { { 0, 0x8000000 }, { 0, 0x8000001 }, { 10, 0x8000001 }, { 10, 0x8000000 } };
    static const POINT FarTrapezoid[] = { { 0, 0x8000000 }, { 10, 0x8000000 }, { 11, 0x8000001 }, { 0, 0x8000001 } };
    static const POINT Width27Plus1[] = { { -0x4000000, 0 }, { 0x4000001, 0 }, { 0, 1 } };
    static const POINT Width28Minus1[] = { { -0x8000000, 0 }, { 0x7FFFFFF, 0 }, { 0, 1 } };
    static const POINT Tall[] = { { 0, -0x4000000 }, { 10, -0x4000000 }, { 10, -0x3BFFFFF }, { 0, -0x3BFFFFF } };

    CheckPolygon("inside", Inside, ARRAYSIZE(Inside), COMPLEXREGION, 0, 0, 10, 2);
    CheckPolygon("x at the range end", NearX, ARRAYSIZE(NearX), SIMPLEREGION, 0, 0, 0x7FFFFFF, 1);
    CheckPolygon("x past the range end", FarX, ARRAYSIZE(FarX), SIMPLEREGION, -0x8000000, 0, 0, 1);
    CheckPolygon("x past the range start", FarNegativeX, ARRAYSIZE(FarNegativeX), SIMPLEREGION, 0, 0, 0x7FFFFFF, 1);
    CheckPolygon("y past the range end", FarY, ARRAYSIZE(FarY), SIMPLEREGION, 0, -0x8000000, 10, -0x7FFFFFF);
    CheckPolygon("y at the range start", NearTop, ARRAYSIZE(NearTop), SIMPLEREGION, 0, -0x8000000, 10, -0x7FFFFFF);
    CheckPolygon("rectangle past the range", FarRect, ARRAYSIZE(FarRect), SIMPLEREGION, 0, -0x8000000, 10, -0x7FFFFFF);
    CheckPolygon("closed rectangle past the range", FarRectClosed, ARRAYSIZE(FarRectClosed), SIMPLEREGION, 0, -0x8000000,
                 10, -0x7FFFFFF);
    CheckPolygon("rectangle past the range, other way round", FarRectOtherWay, ARRAYSIZE(FarRectOtherWay), SIMPLEREGION,
                 0, -0x8000000, 10, -0x7FFFFFF);
    CheckPolygon("trapezoid past the range", FarTrapezoid, ARRAYSIZE(FarTrapezoid), SIMPLEREGION, 0, -0x8000000, 10,
                 -0x7FFFFFF);
    CheckPolygon("width 2^27 + 1", Width27Plus1, ARRAYSIZE(Width27Plus1), SIMPLEREGION, -0x4000000, 0, 0x4000001, 1);
    CheckPolygon("width 2^28 - 1", Width28Minus1, ARRAYSIZE(Width28Minus1), SIMPLEREGION, -0x8000000, 0, 0x7FFFFFF, 1);
    CheckPolygon("tall rectangle", Tall, ARRAYSIZE(Tall), SIMPLEREGION, 0, -0x4000000, 10, -0x3BFFFFF);
    CheckPolygon("y past 32 bits of scanlines", Overflow, ARRAYSIZE(Overflow), NULLREGION, 0, 0, 0, 0);
}
