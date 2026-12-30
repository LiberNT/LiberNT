/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the upsampling and finishing of the compositor's software blur
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include "../../../../base/system/dwm/blurfinish.h"

#define FINISH_HALF 8
#define FINISH_FULL (2 * FINISH_HALF)

static ULONG g_Half[FINISH_HALF * FINISH_HALF];
static ULONG g_Full[FINISH_FULL * FINISH_FULL];
static BYTE g_Noise[64 * 64];

static VOID
FinishFill(ULONG Color)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(g_Half); ++Index)
        g_Half[Index] = Color;
    ZeroMemory(g_Full, sizeof(g_Full));
    FillMemory(g_Noise, sizeof(g_Noise), DWM_MATERIAL_NOISE);
}

static VOID
TestFinishOnce(VOID)
{
    const ULONG Color = 0xFFC83C3Cu;
    ULONG Expected, Mismatches = 0, First = 0, Index;

    FinishFill(Color);
    Expected = DwmMaterialFinish(Color, 0, 0, g_Noise);
    DwmBlurUpsample(g_Half, FINISH_HALF, FINISH_HALF, g_Full, FINISH_FULL, 0, 0, FINISH_FULL, FINISH_FULL, 255, g_Noise, 0);
    for (Index = 0; Index < ARRAYSIZE(g_Full); ++Index)
    {
        if ((g_Full[Index] & 0xFFFFFFu) != (Expected & 0xFFFFFFu) && Mismatches++ == 0)
            First = Index;
    }
    ok(Mismatches == 0, "%lu of %u opaque blur pixels are not finished exactly once; pixel %lu is 0x%06lx, not 0x%06lx\n",
       Mismatches, FINISH_FULL * FINISH_FULL, First, g_Full[First] & 0xFFFFFFu, Expected & 0xFFFFFFu);
}

static ULONG
CssSaturate(ULONG Pixel, double Saturation)
{
    double Red = (Pixel >> 16) & 0xFF, Green = (Pixel >> 8) & 0xFF, Blue = Pixel & 0xFF;
    double Matrix[3][3] = {{0.213 + 0.787 * Saturation, 0.715 - 0.715 * Saturation, 0.072 - 0.072 * Saturation},
                           {0.213 - 0.213 * Saturation, 0.715 + 0.285 * Saturation, 0.072 - 0.072 * Saturation},
                           {0.213 - 0.213 * Saturation, 0.715 - 0.715 * Saturation, 0.072 + 0.928 * Saturation}};
    ULONG Result = 0, Row;

    for (Row = 0; Row < 3; ++Row)
    {
        double Value = Matrix[Row][0] * Red + Matrix[Row][1] * Green + Matrix[Row][2] * Blue;
        ULONG Channel = Value <= 0.0 ? 0 : Value >= 255.0 ? 255 : (ULONG)(Value + 0.5);

        Result = (Result << 8) | Channel;
    }
    return Result;
}

static VOID
TestGlassSaturate(VOID)
{
    static const ULONG Colors[] = {0x2E6EAA, 0xEEF5FE, 0x10223A, 0xC83C3C, 0x808080, 0x00FF00};
    static const ULONG Saturations[] = {100, 150, 170};
    ULONG Color, Saturation;

    for (Color = 0; Color < ARRAYSIZE(Colors); ++Color)
    {
        for (Saturation = 0; Saturation < ARRAYSIZE(Saturations); ++Saturation)
        {
            ULONG Got = DwmGlassSaturate(0xFF000000u | Colors[Color], Saturations[Saturation]);
            ULONG Want = CssSaturate(Colors[Color], Saturations[Saturation] / 100.0);

            ok((Got & 0xFFFFFFu) == Want && (Got >> 24) == 0xFF, "saturate(%lu%%) of 0x%06lx is 0x%08lx, CSS gives 0x%06lx\n",
               Saturations[Saturation], Colors[Color], Got, Want);
        }
    }
}

static VOID
TestGlassFinish(VOID)
{
    const ULONG Color = 0xFF2E6EAAu;
    ULONG Expected = CssSaturate(Color & 0xFFFFFFu, 1.7), Mismatches = 0, First = 0, Index;

    FinishFill(Color);
    for (Index = 0; Index < ARRAYSIZE(g_Noise); ++Index)
        g_Noise[Index] = (BYTE)(Index % (2 * DWM_MATERIAL_NOISE + 1));
    DwmBlurUpsample(g_Half, FINISH_HALF, FINISH_HALF, g_Full, FINISH_FULL, 0, 0, FINISH_FULL, FINISH_FULL, 255, g_Noise,
                    DWM_BACKDROP_GLASS(40, 170));
    for (Index = 0; Index < ARRAYSIZE(g_Full); ++Index)
    {
        if ((g_Full[Index] & 0xFFFFFFu) != Expected && Mismatches++ == 0)
            First = Index;
    }
    ok(Mismatches == 0, "%lu theme glass pixels carry noise or another saturation; pixel %lu is 0x%06lx, not 0x%06lx\n",
       Mismatches, First, g_Full[First] & 0xFFFFFFu, Expected);

    FinishFill(Color);
    for (Index = 0; Index < ARRAYSIZE(g_Full); ++Index)
        g_Full[Index] = 0xFF000000u;
    DwmBlurUpsample(g_Half, FINISH_HALF, FINISH_HALF, g_Full, FINISH_FULL, 0, 0, FINISH_FULL, FINISH_FULL, 128, g_Noise,
                    DWM_BACKDROP_GLASS(40, 170));
    Expected = (((Expected >> 16) & 0xFF) * 128 / 255) << 16 | (((Expected >> 8) & 0xFF) * 128 / 255) << 8 |
               ((Expected & 0xFF) * 128 / 255);
    ok((g_Full[0] & 0xFFFFFFu) == Expected && (g_Full[5] & 0xFFFFFFu) == Expected,
       "Half transparent theme glass over black is 0x%06lx and 0x%06lx, not 0x%06lx\n", g_Full[0] & 0xFFFFFFu,
       g_Full[5] & 0xFFFFFFu, Expected);
}

START_TEST(blur_finish)
{
    TestFinishOnce();
    TestGlassSaturate();
    TestGlassFinish();
}
