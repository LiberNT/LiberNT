/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A halftone row gets the same pixels as one whose pixels are averaged one by one
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/eng/engstretch.c"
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

enum { Width = 300, Height = 40, Stride = Width * 4 };

static UCHAR TargetBits[Height * Stride], SourceBits[Height * Stride], Expected[Height * Stride];

static VOID TestStretch(ULONG TargetFormat, ULONG SourceFormat)
{
    SURFOBJ Target, Source, Wanted;
    W32K_STRETCH_CELL *Columns = malloc(2 * 4000 * sizeof(*Columns)), *Rows = Columns + 4000;
    RECTL To, From, Bounds;
    W32K_STRETCH Stretch;
    LONG X, Y, CountX, CountY;
    ULONG Index, Color;

    for (Index = 0; Index < sizeof(TargetBits); Index++)
    {
        TargetBits[Index] = Expected[Index] = (UCHAR)(NextRandom() >> 9);
        SourceBits[Index] = Below(4) == 0 ? 0xFF : (UCHAR)(NextRandom() >> 9);
    }
    InitSurface(&Target, TargetFormat, TargetBits, Width, Height, Stride);
    InitSurface(&Wanted, TargetFormat, Expected, Width, Height, Stride);
    InitSurface(&Source, SourceFormat, SourceBits, Width, Height, Stride);
    To.left = Below(Width) - 30;
    To.top = Below(Height) - 8;
    To.right = To.left + 1 + Below(Width);
    To.bottom = To.top + 1 + Below(Height);
    From.left = Below(Width) - 30;
    From.top = Below(Height) - 8;
    From.right = From.left + 1 + Below(Below(2) ? Width : 9);
    From.bottom = From.top + 1 + Below(Height);
    if (Below(4) == 0)
    {
        X = To.left;
        To.left = To.right;
        To.right = X;
    }
    if (Below(4) == 0)
    {
        Y = From.top;
        From.top = From.bottom;
        From.bottom = Y;
    }

    if (W32kPrepareStretch(&To, &From, &Stretch) && W32kTargetBounds(&Target, &Stretch.Target, &Bounds))
    {
        CountX = Bounds.right - Bounds.left;
        CountY = Bounds.bottom - Bounds.top;
        W32kStretchAxis(Columns, CountX, Bounds.left - Stretch.Target.left, Stretch.SourceLeft, Stretch.SourceWidth,
                        Stretch.Target.right - Stretch.Target.left, Stretch.MirrorX, FALSE, W32kStretchHalftone);
        W32kStretchAxis(Rows, CountY, Bounds.top - Stretch.Target.top, Stretch.SourceTop, Stretch.SourceHeight,
                        Stretch.Target.bottom - Stretch.Target.top, Stretch.MirrorY, FALSE, W32kStretchHalftone);
        for (Y = 0; Y < CountY; Y++)
            for (X = 0; X < CountX; X++)
                if (W32kAveragePixels(&Source, NULL, &Columns[X], &Rows[Y], &Color))
                    W32kEngPutPixel(&Wanted, Bounds.left + X, Bounds.top + Y, Color);
    }
    HOST_CHECK(EngStretchBltROP(&Target, &Source, NULL, NULL, NULL, NULL, NULL, &To, &From, NULL, HALFTONE, NULL, 0xCCCC));
    HOST_CHECK_MSG(memcmp(TargetBits, Expected, sizeof(Expected)) == 0, "format %u from %u: %d,%d-%d,%d from %d,%d-%d,%d",
                   TargetFormat, SourceFormat, To.left, To.top, To.right, To.bottom, From.left, From.top, From.right,
                   From.bottom);
    free(Columns);
}

int main(void)
{
    static const ULONG Sources[] = { BMF_32BPP, BMF_24BPP, BMF_16BPP, BMF_8BPP, BMF_4BPP, BMF_1BPP };
    ULONG Round;

    for (Round = 0; Round < 3000; Round++)
        TestStretch(Below(3) == 0 ? BMF_24BPP : BMF_32BPP, Sources[Below(RTL_NUMBER_OF(Sources))]);
    return HOST_CHECK_DONE();
}
