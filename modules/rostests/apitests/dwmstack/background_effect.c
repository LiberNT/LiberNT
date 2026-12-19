/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the dual Kawase blur, saturation and noise of the Plasma background effect
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include "../../../../base/system/dwm/kawase.h"

#define BE_WIDTH  64
#define BE_HEIGHT 40

static ULONG g_Input[BE_WIDTH * BE_HEIGHT];
static ULONG g_Output[BE_WIDTH * BE_HEIGHT];
static ULONG g_Scratch[BE_WIDTH * BE_HEIGHT * 2];

static VOID
Fill(ULONG *Pixels, ULONG Color)
{
    ULONG Index;

    for (Index = 0; Index < BE_WIDTH * BE_HEIGHT; Index++)
        Pixels[Index] = Color;
}

static VOID
Run(const RECTL *Bounds, const RECTL *Rect, ULONG Alpha, ULONG Noise, ULONG Saturation)
{
    DwmKawaseBuild(g_Input, BE_WIDTH, Bounds, DWM_KAWASE_STRENGTH, g_Scratch);
    DwmKawaseCompose(g_Output, BE_WIDTH, Bounds, Rect, DWM_KAWASE_STRENGTH, g_Scratch, Alpha, Noise, Saturation, 1);
}

static ULONG
CountOther(const RECTL *Rect, ULONG Color)
{
    ULONG Count = 0;
    LONG X, Y;

    for (Y = Rect->top; Y < Rect->bottom; Y++)
    {
        for (X = Rect->left; X < Rect->right; X++)
            Count += g_Output[Y * BE_WIDTH + X] != Color;
    }
    return Count;
}

static VOID
TestSteps(VOID)
{
    static const DWM_KAWASE_STEP Expected[15] =
    {
        {1, 1, 10}, {1, 2, 10}, {2, 2, 20}, {2, 3, 20}, {3, 2, 50}, {3, 3, 50}, {3, 3, 50}, {3, 4, 50},
        {3, 5, 50}, {4, 3, 150}, {4, 4, 150}, {4, 5, 150}, {4, 6, 150}, {4, 7, 150}, {4, 8, 150}
    };
    ULONG Strength;

    for (Strength = 1; Strength <= 15; Strength++)
    {
        DWM_KAWASE_STEP Step = DwmKawaseStep(Strength);

        ok(Step.Iterations == Expected[Strength - 1].Iterations && Step.Offset == Expected[Strength - 1].Offset &&
           Step.Expand == Expected[Strength - 1].Expand,
           "Strength %lu blurs with %u passes at offset %u expanding %u, expected %u, %u, %u\n", Strength,
           Step.Iterations, Step.Offset, Step.Expand, Expected[Strength - 1].Iterations, Expected[Strength - 1].Offset,
           Expected[Strength - 1].Expand);
    }
    ok(DWM_KAWASE_STRENGTH == 15 && DWM_KAWASE_NOISE == 5 && DWM_KAWASE_SATURATION == 150,
       "The effect does not use the default blur strength, noise and saturation\n");
    ok(DwmKawaseLevelSize(325, 1) == 163 && DwmKawaseLevelSize(325, 2) == 81 && DwmKawaseLevelSize(326, 2) == 82 &&
       DwmKawaseLevelSize(325, 4) == 20 && DwmKawaseLevelSize(1, 4) == 1,
       "Level sizes are %ld, %ld, %ld, %ld, %ld\n", DwmKawaseLevelSize(325, 1), DwmKawaseLevelSize(325, 2),
       DwmKawaseLevelSize(326, 2), DwmKawaseLevelSize(325, 4), DwmKawaseLevelSize(1, 4));
}

static VOID
TestFlat(VOID)
{
    RECTL All = { 0, 0, BE_WIDTH, BE_HEIGHT }, Bounds = { 8, 6, 56, 34 };
    ULONG Count = 0, Index, Grain;
    BOOL Seen[5] = { FALSE };
    LONG X, Y;

    Fill(g_Input, 0xC86432);
    Fill(g_Output, 0);
    Run(&All, &All, 255, 0, 100);
    ok(CountOther(&All, 0xC86432) == 0, "%lu pixels of a flat backdrop changed under the blur\n",
       CountOther(&All, 0xC86432));

    Run(&All, &All, 255, 0, DWM_KAWASE_SATURATION);
    ok(CountOther(&All, 0xF15B10) == 0, "Saturated 200,100,50 gives %06lx, expected f15b10\n", g_Output[0]);

    Fill(g_Input, 0xFF0000);
    for (Y = Bounds.top; Y < Bounds.bottom; Y++)
    {
        for (X = Bounds.left; X < Bounds.right; X++)
            g_Input[Y * BE_WIDTH + X] = 0xC86432;
    }
    Fill(g_Output, 0);
    Run(&Bounds, &Bounds, 255, 0, 100);
    ok(CountOther(&Bounds, 0xC86432) == 0, "%lu pixels took colour from outside the blur region\n",
       CountOther(&Bounds, 0xC86432));
    Count = 0;
    for (Index = 0; Index < BE_WIDTH * BE_HEIGHT; Index++)
    {
        X = (LONG)(Index % BE_WIDTH);
        Y = (LONG)(Index / BE_WIDTH);
        if (X < Bounds.left || X >= Bounds.right || Y < Bounds.top || Y >= Bounds.bottom)
            Count += g_Output[Index] != 0;
    }
    ok(Count == 0, "%lu pixels outside the region were written\n", Count);

    Fill(g_Input, 0xC86432);
    Fill(g_Output, 0);
    Run(&All, &All, 128, 0, 100);
    ok(CountOther(&All, 0x32190D) == 0, "At half opacity the blur gives %06lx, expected 32190d\n", g_Output[0]);

    Fill(g_Output, 0);
    Run(&All, &All, 255, DWM_KAWASE_NOISE, 100);
    Count = 0;
    for (Index = 0; Index < BE_WIDTH * BE_HEIGHT; Index++)
    {
        ULONG Pixel = g_Output[Index];

        Grain = ((Pixel >> 16) & 0xFF) - 0xC8;
        if (Grain > 4 || ((Pixel >> 8) & 0xFF) != 0x64 + Grain || (Pixel & 0xFF) != 0x32 + Grain)
            Count++;
        else
            Seen[Grain] = TRUE;
    }
    ok(Count == 0, "%lu pixels carry noise that is not a grey step of 0 to 4\n", Count);
    ok(Seen[0] && Seen[4], "The noise does not reach both ends of its range\n");
}

static VOID
TestEdge(VOID)
{
    RECTL All = { 0, 0, BE_WIDTH, BE_HEIGHT };
    LONG X, Y = BE_HEIGHT / 2, Bad = -1;
    ULONG Previous = 0;

    for (X = 0; X < BE_WIDTH * BE_HEIGHT; X++)
        g_Input[X] = (X % BE_WIDTH) < BE_WIDTH / 2 ? 0 : 0xFFFFFF;
    Fill(g_Output, 0);
    Run(&All, &All, 255, 0, 100);
    for (X = 0; X < BE_WIDTH && Bad < 0; X++)
    {
        ULONG Left = g_Output[Y * BE_WIDTH + X] & 0xFF, Right = g_Output[Y * BE_WIDTH + BE_WIDTH - 1 - X] & 0xFF;

        if (Left < Previous || Left + Right < 254 || Left + Right > 256)
            Bad = X;
        Previous = Left;
    }
    ok(Bad < 0, "Column %ld breaks the symmetric spread across a black and white edge\n", Bad);
    ok((g_Output[Y * BE_WIDTH + BE_WIDTH / 2 - 1] & 0xFF) > 0x20 && (g_Output[Y * BE_WIDTH + BE_WIDTH / 2] & 0xFF) < 0xE0,
       "The edge is not blurred: %06lx %06lx\n", g_Output[Y * BE_WIDTH + BE_WIDTH / 2 - 1],
       g_Output[Y * BE_WIDTH + BE_WIDTH / 2]);
    ok((g_Output[Y * BE_WIDTH + 12] & 0xFF) > 0 && (g_Output[Y * BE_WIDTH + 12] & 0xFF) < 0x80,
       "The blur does not reach 20 pixels from the edge: %06lx\n", g_Output[Y * BE_WIDTH + 12]);
}

START_TEST(background_effect)
{
    TestSteps();
    TestFlat();
    TestEdge();
}
