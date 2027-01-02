/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A filled path covers the pixels that a count of its edges gives
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/eng/engline.c"
#include <hostrt.h>
#include <string.h>

static ULONG Random = 0x12345678;

static ULONG NextRandom(VOID)
{
    Random ^= Random << 13;
    Random ^= Random >> 17;
    Random ^= Random << 5;
    return Random;
}

static LONG Below(LONG Limit)
{
    return (LONG)((NextRandom() >> 3) % (ULONG)Limit);
}

static VOID InitSurface(SURFOBJ *Surface, ULONG Format, PVOID Bits, LONG SurfaceWidth, LONG SurfaceHeight, LONG Delta)
{
    memset(Surface, 0, sizeof(*Surface));
    Surface->sizlBitmap.cx = SurfaceWidth;
    Surface->sizlBitmap.cy = SurfaceHeight;
    Surface->iBitmapFormat = Format;
    Surface->pvBits = Bits;
    Surface->pvScan0 = Bits;
    Surface->lDelta = Delta;
}

enum { Width = 120, Height = 100, EdgeCount = 60 };

static UCHAR Bits[Height][Width], Expected[Height][Width];

/* Each pixel looks at every edge: those that cross its row at or left of it */
static VOID FillExpected(const W32K_FLAT_PATH *Flat, BOOLEAN Winding)
{
    LONG X, Y, Turns, Crossed;
    ULONG Index;

    for (Y = 0; Y < Height; Y++)
        for (X = 0; X < Width; X++)
        {
            Turns = Crossed = 0;
            for (Index = 0; Index < Flat->Count; Index++)
            {
                const W32K_EDGE *Edge = &Flat->Edges[Index];
                LONG Center = Y * W32K_FIX_ONE;

                if (Center < min(Edge->Y1, Edge->Y2) || Center >= max(Edge->Y1, Edge->Y2) ||
                    W32kEdgeCrossing(Edge, Center) > X)
                    continue;
                Turns += Edge->Y2 > Edge->Y1 ? 1 : -1;
                Crossed++;
            }
            if (Winding ? Turns != 0 : (Crossed & 1) != 0)
                Expected[Y][X] ^= 0x5A;
        }
}

static VOID TestPolygon(ULONG Points, LONG Grid, BOOLEAN Winding)
{
    W32K_EDGE Edges[EdgeCount];
    W32K_FLAT_PATH Flat = { Edges, 0, EdgeCount, FALSE };
    W32K_BRUSH Brush;
    SURFOBJ Surface;
    ULONG Index;

    memset(&Brush, 0, sizeof(Brush));
    Brush.BrushObj.iSolidColor = 0x5A;
    InitSurface(&Surface, BMF_8BPP, Bits, Width, Height, Width);
    for (Index = 0; Index < sizeof(Bits); Index++)
        Bits[Index / Width][Index % Width] = Expected[Index / Width][Index % Width] = (UCHAR)NextRandom();
    for (Index = 0; Index < Points; Index++)
    {
        Edges[Index].X1 = (Below((Width + 60) * W32K_FIX_ONE) - 30 * W32K_FIX_ONE) / Grid * Grid;
        Edges[Index].Y1 = (Below((Height + 60) * W32K_FIX_ONE) - 30 * W32K_FIX_ONE) / Grid * Grid;
        Edges[Index].FigureStart = Index == 0;
        if (Index != 0 && Below(4) == 0)
            Edges[Index].X1 = Edges[Index - 1].X1;
        else if (Index != 0 && Below(4) == 0)
            Edges[Index].Y1 = Edges[Index - 1].Y1;
    }
    for (Index = 0; Index < Points; Index++)
    {
        Edges[Index].X2 = Edges[(Index + 1) % Points].X1;
        Edges[Index].Y2 = Edges[(Index + 1) % Points].Y1;
    }
    Flat.Count = Points;
    FillExpected(&Flat, Winding);
    HOST_CHECK(W32kFillFlatPath(&Surface, NULL, &Brush.BrushObj, NULL, R2_XORPEN, Winding ? FP_WINDINGMODE : FP_ALTERNATEMODE,
                                &Flat));
    HOST_CHECK_MSG(memcmp(Bits, Expected, sizeof(Bits)) == 0, "%u points on a grid of %d, winding %u", Points, Grid, Winding);
}

int main(void)
{
    static const LONG Grids[] = { 1, 8, W32K_FIX_ONE, 10 * W32K_FIX_ONE };
    ULONG Round;

    for (Round = 0; Round < 4000; Round++)
        TestPolygon(3 + Below(Round & 1 ? 5 : EdgeCount - 3), Grids[Round % RTL_NUMBER_OF(Grids)], (BOOLEAN)Below(2));
    return HOST_CHECK_DONE();
}
