/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A bitmap that is blended by rows gets the same pixels as one that is blended pixel by pixel
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/eng/engstretch.c"
#include <hostrt.h>
#include <string.h>

enum { Width = 23, Height = 9 };

static ULONG Random = 0x12345678;

static ULONG NextRandom(VOID)
{
    Random ^= Random << 13;
    Random ^= Random >> 17;
    Random ^= Random << 5;
    return Random;
}

static ULONG CompareRow(PULONG Target, const ULONG *Source, LONG Count, const BLENDFUNCTION *Function)
{
    ULONG Expected[256], Wrong = 0;
    LONG Index;

    HOST_CHECK(Count <= 256);
    for (Index = 0; Index < Count; Index++)
        Expected[Index] = W32kBlendPixel(Source[Index], Target[Index], Function);
    W32kBlendRow(Target, Source, Count, Function);
    for (Index = 0; Index < Count; Index++)
        Wrong += Target[Index] != Expected[Index];
    return Wrong;
}

static VOID TestEveryChannel(VOID)
{
    static const UCHAR Constants[] = { 255, 254, 129, 128, 127, 1, 0 };
    BLENDFUNCTION Function = { AC_SRC_OVER, 0, 0, 0 };
    ULONG Source[256], Target[256], Format, Index, Alpha, From, To, Wrong;

    for (Format = 0; Format <= AC_SRC_ALPHA; Format += AC_SRC_ALPHA)
        for (Index = 0; Index < RTL_NUMBER_OF(Constants); Index++)
        {
            Function.AlphaFormat = (BYTE)Format;
            Function.SourceConstantAlpha = Constants[Index];
            Wrong = 0;
            for (Alpha = 0; Alpha < 256; Alpha += Constants[Index] == 255 ? 1 : 5)
                for (From = 0; From < 256; From++)
                {
                    for (To = 0; To < 256; To++)
                    {
                        Source[To] = Alpha << 24 | From << 16 | (255 - From) << 8 | From;
                        Target[To] = To << 24 | (255 - To) << 16 | To << 8 | To;
                    }
                    Wrong += CompareRow(Target, Source, 256, &Function);
                }
            HOST_CHECK_MSG(Wrong == 0, "format %u, constant alpha %u: %u pixels differ", Format, Constants[Index], Wrong);
        }
}

static VOID TestRandomPixels(VOID)
{
    BLENDFUNCTION Function = { AC_SRC_OVER, 0, 0, 0 };
    ULONG Source[256], Target[256], Format, Constant, Index, Wrong = 0;

    for (Format = 0; Format <= AC_SRC_ALPHA; Format += AC_SRC_ALPHA)
        for (Constant = 0; Constant < 256; Constant++)
        {
            Function.AlphaFormat = (BYTE)Format;
            Function.SourceConstantAlpha = (BYTE)Constant;
            for (Index = 0; Index < 256; Index++)
            {
                Source[Index] = NextRandom();
                Target[Index] = NextRandom();
            }
            Wrong += CompareRow(Target, Source, 256, &Function);
        }
    HOST_CHECK_MSG(Wrong == 0, "%u random pixels differ", Wrong);
}

static VOID InitSurface(SURFOBJ *Surface, PULONG Bits)
{
    memset(Surface, 0, sizeof(*Surface));
    Surface->sizlBitmap.cx = Width;
    Surface->sizlBitmap.cy = Height;
    Surface->iBitmapFormat = BMF_32BPP;
    Surface->pvBits = Surface->pvScan0 = Bits;
    Surface->lDelta = Width * sizeof(ULONG);
    Surface->cjBits = Width * Height * sizeof(ULONG);
}

/* The places of both rectangles are different and partly outside, so a wrong row or column shows */
static VOID TestPlaces(VOID)
{
    static const struct { LONG X, Y, SourceX, SourceY, Cx, Cy; } Cases[] =
    {
        { 0, 0, 0, 0, Width, Height },
        { 3, 2, 7, 4, 11, 5 },
        { 9, 5, 1, 0, 14, 4 },
        { -4, -2, 2, 1, 12, 6 },
        { 15, 6, 3, 2, 16, 7 },
        { 22, 8, 22, 8, 1, 1 },
    };
    static ULONG SourceBits[Width * Height], TargetBits[Width * Height], Expected[Width * Height];
    SURFOBJ Source, Target;
    BLENDOBJ Blend = { { AC_SRC_OVER, 0, 200, AC_SRC_ALPHA } };
    ULONG Case, Index;

    InitSurface(&Source, SourceBits);
    InitSurface(&Target, TargetBits);
    for (Case = 0; Case < RTL_NUMBER_OF(Cases); Case++)
    {
        RECTL To = { Cases[Case].X, Cases[Case].Y, Cases[Case].X + Cases[Case].Cx, Cases[Case].Y + Cases[Case].Cy };
        RECTL From = { Cases[Case].SourceX, Cases[Case].SourceY, Cases[Case].SourceX + Cases[Case].Cx,
                       Cases[Case].SourceY + Cases[Case].Cy };
        LONG X, Y;

        for (Index = 0; Index < Width * Height; Index++)
        {
            SourceBits[Index] = NextRandom();
            Expected[Index] = TargetBits[Index] = NextRandom();
        }
        for (Y = max(To.top, 0); Y < min(To.bottom, Height); Y++)
            for (X = max(To.left, 0); X < min(To.right, Width); X++)
            {
                LONG FromX = X - To.left + From.left, FromY = Y - To.top + From.top;

                if (FromX < Width && FromY < Height)
                    Expected[Y * Width + X] = W32kBlendPixel(SourceBits[FromY * Width + FromX], Expected[Y * Width + X],
                                                             &Blend.BlendFunction);
            }
        HOST_CHECK_MSG(EngAlphaBlend(&Target, &Source, NULL, NULL, &To, &From, &Blend), "case %u: refused", Case);
        HOST_CHECK_MSG(memcmp(TargetBits, Expected, sizeof(Expected)) == 0, "case %u: another picture", Case);
    }
}

int main(void)
{
    TestEveryChannel();
    TestRandomPixels();
    TestPlaces();
    return HOST_CHECK_DONE();
}
