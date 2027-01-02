/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the pixels of rounded and elliptic regions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef struct _CORNER_CASE
{
    int Size;
    int Inset[21];
} CORNER_CASE;

static const CORNER_CASE CornerCases[] =
{
    { 2, { 1, 0 } },
    { 3, { 1, 0 } },
    { 4, { 2, 1, 0 } },
    { 5, { 2, 1, 0 } },
    { 6, { 3, 1, 1, 0 } },
    { 7, { 3, 1, 1, 0 } },
    { 8, { 4, 1, 1, 1, 0 } },
    { 9, { 4, 2, 1, 1, 0 } },
    { 10, { 5, 2, 1, 1, 1, 0 } },
    { 11, { 5, 3, 2, 1, 1, 0 } },
    { 13, { 5, 3, 2, 1, 1, 0, 0 } },
    { 14, { 6, 3, 2, 1, 1, 1, 0, 0 } },
    { 15, { 6, 4, 2, 2, 1, 1, 0, 0 } },
    { 16, { 7, 4, 3, 2, 1, 1, 1, 0, 0 } },
    { 17, { 7, 4, 3, 2, 1, 1, 1, 0, 0 } },
    { 18, { 8, 5, 3, 2, 2, 1, 1, 1, 0, 0 } },
    { 19, { 8, 5, 4, 3, 2, 1, 1, 1, 0, 0 } },
    { 20, { 9, 6, 4, 3, 2, 2, 1, 1, 1, 0, 0 } },
    { 21, { 9, 6, 4, 3, 2, 2, 1, 1, 1, 0, 0 } },
    { 22, { 10, 6, 5, 3, 3, 2, 1, 1, 1, 1, 0, 0 } },
    { 23, { 10, 7, 5, 4, 3, 2, 2, 1, 1, 1, 0, 0 } },
    { 25, { 11, 7, 6, 4, 3, 3, 2, 1, 1, 1, 1, 0, 0 } },
    { 26, { 12, 8, 6, 5, 4, 3, 2, 2, 1, 1, 1, 1, 0, 0 } },
    { 27, { 12, 8, 7, 5, 4, 3, 3, 2, 1, 1, 1, 1, 0, 0 } },
    { 28, { 13, 8, 7, 5, 4, 3, 3, 2, 1, 1, 1, 1, 1, 0, 0 } },
    { 29, { 13, 9, 7, 6, 4, 4, 3, 2, 2, 1, 1, 1, 1, 0, 0 } },
    { 30, { 14, 9, 8, 6, 5, 4, 3, 3, 2, 1, 1, 1, 1, 1, 0, 0 } },
    { 32, { 15, 10, 8, 7, 5, 4, 4, 3, 2, 2, 1, 1, 1, 1, 1, 0, 0 } },
    { 33, { 15, 10, 9, 7, 6, 5, 4, 3, 3, 2, 1, 1, 1, 1, 1, 0, 0 } },
    { 34, { 16, 11, 9, 8, 6, 5, 4, 4, 3, 2, 2, 1, 1, 1, 1, 1, 0, 0 } },
    { 36, { 17, 12, 10, 8, 7, 5, 5, 4, 3, 3, 2, 2, 1, 1, 1, 1, 1, 0, 0 } },
    { 37, { 17, 12, 10, 9, 7, 6, 5, 4, 4, 3, 2, 2, 1, 1, 1, 1, 1, 0, 0 } },
    { 39, { 18, 13, 11, 9, 8, 6, 5, 5, 4, 3, 3, 2, 2, 1, 1, 1, 1, 1, 0, 0 } },
    { 40, { 19, 14, 11, 10, 8, 7, 6, 5, 4, 4, 3, 2, 2, 2, 1, 1, 1, 1, 1, 0, 0 } },
};

static BOOL RowOfRegion(const RGNDATA *Data, LONG y, LONG *Left, LONG *Right)
{
    const RECT *Rects = (const RECT *)Data->Buffer;
    DWORD i;

    for (i = 0; i < Data->rdh.nCount; i++)
    {
        if (Rects[i].top <= y && y < Rects[i].bottom)
        {
            *Left = Rects[i].left;
            *Right = Rects[i].right;
            return TRUE;
        }
    }
    return FALSE;
}

/* The region of a box of Width by Height pixels at Left, Top has one column and one row less */
static void CheckRegion(const char *Name, HRGN Region, LONG Left, LONG Top, LONG Width, LONG Height, const CORNER_CASE *Case)
{
    static union { RGNDATA Data; BYTE Bytes[8192]; } Buffer;
    LONG Row, RowLeft, RowRight;
    LONG Rows = Height - 1;
    int Inset;

    ok(Region != NULL, "%s of %d: no region\n", Name, Case->Size);
    ok(GetRegionData(Region, sizeof(Buffer), &Buffer.Data) != 0, "%s of %d: GetRegionData failed\n", Name, Case->Size);
    for (Row = 0; Row < Rows; Row++)
    {
        Inset = Case->Inset[min(min(Row, Rows - 1 - Row), Case->Size / 2)];
        RowLeft = RowRight = 0;
        ok(RowOfRegion(&Buffer.Data, Top + Row, &RowLeft, &RowRight), "%s of %d: row %ld is missing\n", Name, Case->Size, Row);
        ok(RowLeft == Left + Inset && RowRight == Left + Width - 1 - Inset, "%s of %d: row %ld is %ld to %ld, expected %ld to %ld\n",
           Name, Case->Size, Row, RowLeft, RowRight, Left + Inset, Left + Width - 1 - Inset);
    }
    ok(!RowOfRegion(&Buffer.Data, Top - 1, &RowLeft, &RowRight), "%s of %d: a row above the box\n", Name, Case->Size);
    ok(!RowOfRegion(&Buffer.Data, Top + Rows, &RowLeft, &RowRight), "%s of %d: the last row of the box\n", Name, Case->Size);
    DeleteObject(Region);
}

static void Test_Corners(void)
{
    const CORNER_CASE *Case;
    ULONG i;

    for (i = 0; i < _countof(CornerCases); i++)
    {
        Case = &CornerCases[i];
        CheckRegion("round rectangle", CreateRoundRectRgn(0, 0, 100, 90, Case->Size, Case->Size), 0, 0, 100, 90, Case);
        CheckRegion("moved", CreateRoundRectRgn(-20, 7, 80, 97, Case->Size, Case->Size), -20, 7, 100, 90, Case);
        CheckRegion("flipped", CreateRoundRectRgn(100, 90, 0, 0, Case->Size, Case->Size), 0, 0, 100, 90, Case);
        CheckRegion("negative", CreateRoundRectRgn(0, 0, 100, 90, -Case->Size, -Case->Size), 0, 0, 100, 90, Case);
    }
}

static void CheckBox(const char *Name, HRGN Region, int Type, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    RECT Box = { 1, 2, 3, 4 }, Expected;
    int Result = GetRgnBox(Region, &Box);

    SetRect(&Expected, Left, Top, Right, Bottom);
    ok(Result == Type, "%s: type %d, expected %d\n", Name, Result, Type);
    ok(EqualRect(&Box, &Expected), "%s: box %ld,%ld,%ld,%ld\n", Name, Box.left, Box.top, Box.right, Box.bottom);
    DeleteObject(Region);
}

static void Test_Boxes(void)
{
    CheckBox("no corner width", CreateRoundRectRgn(0, 0, 100, 90, 0, 16), SIMPLEREGION, 0, 0, 99, 89);
    CheckBox("no corner height", CreateRoundRectRgn(0, 0, 100, 90, 10, 0), SIMPLEREGION, 0, 0, 99, 89);
    CheckBox("corners larger than the box", CreateRoundRectRgn(3, 4, 17, 25, 30, 8), COMPLEXREGION, 3, 4, 16, 24);
    CheckBox("ellipse", CreateEllipticRgn(0, 0, 16, 16), COMPLEXREGION, 0, 0, 15, 15);
    CheckBox("flipped ellipse", CreateEllipticRgn(20, 10, -11, -9), COMPLEXREGION, -11, -9, 19, 9);
    CheckBox("ellipse of 2 by 2", CreateEllipticRgn(0, 0, 2, 2), SIMPLEREGION, 0, 0, 1, 1);
    CheckBox("ellipse of 1 by 1", CreateEllipticRgn(0, 0, 1, 1), NULLREGION, 0, 0, 0, 0);
    CheckBox("ellipse of 16 by 1", CreateEllipticRgn(0, 0, 16, 1), NULLREGION, 0, 0, 0, 0);
    CheckBox("ellipse without a height", CreateEllipticRgn(0, 0, 16, 0), SIMPLEREGION, 0, -1, 15, 0);
    CheckBox("ellipse without a size", CreateEllipticRgn(0, 0, 0, 0), SIMPLEREGION, -1, -1, 0, 0);
    CheckBox("round rectangle without a width", CreateRoundRectRgn(5, 5, 5, 9, 3, 3), SIMPLEREGION, 4, 5, 5, 8);
}

START_TEST(RoundRegion)
{
    Test_Corners();
    Test_Boxes();
}
