/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Filling a part of a monochrome bitmap sets the bits of that part and no other
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "subsystems/win/win32k/win32kbase/eng/engblt.c"
#include <hostrt.h>
#include <string.h>

enum { Width = 61, Height = 5, Stride = 8 };

static UCHAR Bits[Height][Stride];
static BOOLEAN BottomUp;

static BOOLEAN IsSet(LONG X, LONG Y)
{
    return (Bits[BottomUp ? Height - 1 - Y : Y][X >> 3] >> (7 - (X & 7))) & 1;
}

static VOID TestFill(SURFOBJ *Target, LONG Left, LONG Right, LONG Top, LONG Bottom, BOOLEAN Set)
{
    RECTL Rect = { Left, Top, Right, Bottom };
    ULONG Wrong = 0;
    LONG X, Y;

    memset(Bits, Set ? 0 : 0xFF, sizeof(Bits));
    HOST_CHECK(EngBitBlt(Target, NULL, NULL, NULL, NULL, &Rect, NULL, NULL, NULL, NULL, Set ? 0xFFFF : 0x0000));
    for (Y = 0; Y < Height; Y++)
        for (X = 0; X < Stride * 8; X++)
            Wrong += IsSet(X, Y) != ((X >= Left && X < Right && Y >= Top && Y < Bottom) ? Set : !Set);
    HOST_CHECK_MSG(Wrong == 0, "columns %d to %d, rows %d to %d, set %u: %u wrong pixels", Left, Right, Top, Bottom, Set, Wrong);
}

int main(void)
{
    SURFOBJ Target;
    LONG Left, Right;
    ULONG Set, Order;

    for (Order = 0; Order < 2; Order++)
    {
        BottomUp = (BOOLEAN)Order;
        memset(&Target, 0, sizeof(Target));
        Target.sizlBitmap.cx = Width;
        Target.sizlBitmap.cy = Height;
        Target.iBitmapFormat = BMF_1BPP;
        Target.pvBits = Bits;
        Target.pvScan0 = BottomUp ? Bits[Height - 1] : Bits[0];
        Target.lDelta = BottomUp ? -Stride : Stride;
        Target.cjBits = sizeof(Bits);
        for (Left = 0; Left < Width; Left++)
            for (Right = Left + 1; Right <= Width; Right++)
                for (Set = 0; Set < 2; Set++)
                    TestFill(&Target, Left, Right, 1, Height - 1, (BOOLEAN)Set);
    }
    return HOST_CHECK_DONE();
}
