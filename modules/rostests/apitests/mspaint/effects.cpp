/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Paint adjustments, filters, resampling and masks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "effects.h"
#include <apitest.h>

using namespace Paint;

static Image *
Filled(int Width, int Height, Pixel Color)
{
    Image *Result = Image::Create(Width, Height);

    for (size_t i = 0; Result && i < Result->Bytes() / sizeof(Pixel); i++)
        Result->Data[i] = Color;
    return Result;
}

static int
Worst(const Image *A, const Image *B)
{
    int Most = 0;

    if (!A || !B || A->Width != B->Width || A->Height != B->Height)
        return 256;
    for (size_t i = 0; i < A->Bytes() / sizeof(Pixel); i++)
    {
        for (int c = 0; c < 32; c += 8)
            Most = Max(Most, abs((int)((A->Data[i] >> c) & 255) - (int)((B->Data[i] >> c) & 255)));
    }
    return Most;
}

static Image *
Pattern(int Width, int Height)
{
    Image *Result = Image::Create(Width, Height);

    for (int y = 0; Result && y < Height; y++)
    {
        for (int x = 0; x < Width; x++)
            Result->Row(y)[x] = Premultiply(MakePixel(255 - (x * 7 + y * 3) % 120, x * 37 & 255, y * 53 & 255,
                                                      (x * y) & 255));
    }
    return Result;
}

static Pixel
Tuned(Effect Kind, const int *Values, int Count, Pixel Color)
{
    Tuning Setup;
    Tuner Tool;

    DefaultTuning(Kind, 0xFF000000, 0xFFFFFFFF, &Setup);
    for (int i = 0; i < Count; i++)
        Setup.Values[i] = Values[i];
    ok(ValidTuning(&Setup), "Effect %d refuses its values\n", (int)Kind);
    Tool.Prepare(Setup);
    return Tool.Tune(Color);
}

static void
TestNeutral()
{
    static const Effect Kinds[] = { Effect::Brightness, Effect::Levels, Effect::Curves, Effect::Exposure,
                                    Effect::Vibrance, Effect::HueSaturation, Effect::ColorBalance };

    for (int k = 0; k < (int)_countof(Kinds); k++)
    {
        int Wrong = 0;
        Tuning Setup;
        Tuner Tool;
        DefaultTuning(Kinds[k], 0xFF000000, 0xFFFFFFFF, &Setup);
        Tool.Prepare(Setup);
        for (int i = 0; i < 17 * 17 * 17; i++)
        {
            Pixel Color = MakePixel(255, Min(i % 17 * 16, 255), Min(i / 17 % 17 * 16, 255), Min(i / 289 * 16, 255));
            Wrong += Tool.Tune(Color) != Color;
        }
        ok(!Wrong, "Effect %d changes %d colors with nothing set\n", (int)Kinds[k], Wrong);
    }
}

static void
TestAdjustments()
{
    static const int Levels[] = { 50, 100, 200, 0, 255 }, Gamma[] = { 0, 200, 255, 0, 255 }, Two[] = { 2 };
    static const int Turn[] = { 120, 0, 0, 0 }, Gray[] = { 0, -100, 0, 0 }, Stop[] = { 100, 0, 100 };
    static const int Half[] = { 128 }, Swap[] = { 1 }, Warm[] = { 100 };

    ok_hex(Tuned(Effect::Levels, Levels, 5, 0xFF327DC8), 0xFF0080FF);
    ok_hex(Tuned(Effect::Levels, Gamma, 5, 0xFF400000), 0xFF800000);
    ok_hex(Tuned(Effect::Posterize, Two, 1, 0xFF7F80FF), 0xFF00FFFF);
    ok_hex(Tuned(Effect::Invert, NULL, 0, 0xFF0080FF), 0xFFFF7F00);
    ok_hex(Tuned(Effect::HueSaturation, Turn, 4, 0xFFFF0000), 0xFF00FF00);
    ok_hex(Tuned(Effect::HueSaturation, Turn, 4, 0xFF0000FF), 0xFFFF0000);
    ok_hex(Tuned(Effect::HueSaturation, Gray, 4, 0xFFFF0000), 0xFF808080);
    ok_hex(Tuned(Effect::Exposure, Stop, 3, 0xFF808080), 0xFFB0B0B0);
    ok_hex(Tuned(Effect::Threshold, Half, 1, 0xFF7F7F7F), 0xFF000000);
    ok_hex(Tuned(Effect::Threshold, Half, 1, 0xFF808080), 0xFFFFFFFF);
    ok_hex(Tuned(Effect::GradientMap, NULL, 0, 0xFF808080), 0xFF808080);
    ok_hex(Tuned(Effect::GradientMap, Swap, 1, 0xFF000000), 0xFFFFFFFF);
    ok_hex(Tuned(Effect::BlackWhite, NULL, 0, 0xFFFF0000), 0xFF666666);
    ok_hex(Tuned(Effect::BlackWhite, NULL, 0, 0xFF505050), 0xFF505050);
    ok_hex(Tuned(Effect::PhotoFilter, Warm, 1, 0xFF000000), 0xFF000000);
}

static void
TestLimits()
{
    for (int k = 1; k < (int)Effect::Count; k++)
    {
        const Slider *Sliders;
        int Count = SlidersOf((Effect)k, &Sliders);
        Tuning Setup;
        DefaultTuning((Effect)k, 0, 0, &Setup);
        ok(ValidTuning(&Setup), "Effect %d starts outside its range\n", k);
        for (int i = 0; i < Count; i++)
        {
            Setup.Values[i] = Sliders[i].High + 1;
            ok(!ValidTuning(&Setup), "Effect %d takes too much for value %d\n", k, i);
            Setup.Values[i] = Sliders[i].Low - 1;
            ok(!ValidTuning(&Setup), "Effect %d takes too little for value %d\n", k, i);
            Setup.Values[i] = Sliders[i].Start;
        }
    }
}

static void
TestBlur()
{
    static const float Sizes[] = { 0.5f, 2, 7.9f, 8.1f, 20 };

    for (int k = 0; k < (int)_countof(Sizes); k++)
    {
        Image *Even = Filled(90, 70, 0x80402010), *Dot = Filled(161, 161, 0xFF000000);
        double Sum = 0, Spread = 0, Uneven = 0;
        ok(BlurImage(Even, Sizes[k]), "No blur\n");
        Image *Same = Filled(90, 70, 0x80402010);
        ok(Worst(Even, Same) == 0, "Blur %d changes an even picture\n", k);
        for (int y = 76; y < 85; y++)
        {
            for (int x = 76; x < 85; x++)
                Dot->Row(y)[x] = 0xFFFFFFFF;
        }
        ok(BlurImage(Dot, Sizes[k]), "No blur\n");
        for (int y = 0; y < 161; y++)
        {
            for (int x = 0; x < 161; x++)
            {
                double Level = GreenOf(Dot->Row(y)[x]);
                Sum += Level;
                Spread += Level * (x - 80) * (x - 80);
                Uneven = Max(Uneven, (double)abs((int)Level - (int)GreenOf(Dot->Row(160 - y)[160 - x])));
            }
        }
        ok(Uneven == 0, "Blur %d is not symmetric\n", k);
        if (Sizes[k] < 8)
        {
            double Expected = sqrt(80.0 / 12 + Sizes[k] * Sizes[k]);
            ok(fabs(Sum / (81 * 255) - 1) < 0.02, "Blur %d keeps %d%% of the light\n", k, (int)(Sum / (81 * 2.55)));
            ok(fabs(sqrt(Spread / Sum) / Expected - 1) < 0.03, "Blur %d is %d/1000 wide, expected %d\n", k,
               (int)(sqrt(Spread / Sum) * 1000), (int)(Expected * 1000));
        }
        Drop(Even);
        Drop(Same);
        Drop(Dot);
    }
}

static void
TestResize()
{
    Image *Source = Pattern(37, 23), *Even = Filled(301, 7, 0x80402010), *Long = Filled(16384, 2, 0xFF336699);

    for (int k = 0; k < 3; k++)
    {
        Image *Same = Resized(Source, 37, 23, (Sampling)k), *Flat = Resized(Even, 64, 99, (Sampling)k);
        Image *Known = Filled(64, 99, 0x80402010);
        ok(Worst(Same, Source) == 0, "Method %d changes a picture of the same size\n", k);
        ok(Worst(Flat, Known) == 0, "Method %d changes an even picture\n", k);
        Drop(Same);
        Drop(Flat);
        Drop(Known);
    }
    Image *Twice = Resized(Source, 74, 46, Sampling::Hard), *Wide = Resized(Long, 3, 16384, Sampling::Sharp);
    int Wrong = 0;
    for (int y = 0; Twice && y < 46; y++)
    {
        for (int x = 0; x < 74; x++)
            Wrong += Twice->Row(y)[x] != Source->Row(y / 2)[x / 2];
    }
    ok(Twice && !Wrong, "%d wrong pixels at double size\n", Wrong);
    ok(Wide && Wide->Row(0)[0] == 0xFF336699 && Wide->Row(16383)[2] == 0xFF336699, "A long picture is damaged\n");
    Image *Lines = Image::Create(400, 10);
    for (int i = 0; Lines && i < 4000; i++)
        Lines->Data[i] = i % 400 & 1 ? 0xFFFFFFFF : 0xFF000000;
    Image *Half = Resized(Lines, 100, 10, Sampling::Sharp);
    ok(Half && abs((int)GreenOf(Half->Row(5)[50]) - 128) <= 2, "Fine lines give %08x\n", Half ? Half->Row(5)[50] : 0);
    Drop(Half);
    Drop(Lines);
    Drop(Twice);
    Drop(Wide);
    Drop(Source);
    Drop(Even);
    Drop(Long);
}

static void
TestWarp()
{
    Image *Source = Pattern(40, 30), *Made, *Known;
    Point Still[4] = { { 0, 0 }, { 40, 0 }, { 40, 30 }, { 0, 30 } }, Moved[4], Turn[4] = { { 30, 0 }, { 30, 40 },
                                                                                          { 0, 40 }, { 0, 0 } };
    Point Crossed[4] = { { 0, 0 }, { 10, 10 }, { 10, 0 }, { 0, 10 } };

    Made = Warped(Source, Still, Source->Bounds(), false);
    ok(Worst(Made, Source) == 0, "Warping in place changes the picture by %d\n", Worst(Made, Source));
    Drop(Made);
    for (int i = 0; i < 4; i++)
    {
        Moved[i].X = Still[i].X + 7;
        Moved[i].Y = Still[i].Y - 3;
    }
    Made = Warped(Source, Moved, MakeBox(7, -3, 47, 27), false);
    ok(Worst(Made, Source) == 0, "A whole-pixel move changes the picture by %d\n", Worst(Made, Source));
    Drop(Made);
    Made = Warped(Source, Turn, MakeBox(0, 0, 30, 40), false);
    Known = Turned(Source, 1);
    ok(Worst(Made, Known) <= 1, "A quarter turn is off by %d\n", Worst(Made, Known));
    Drop(Made);
    Drop(Known);
    ok(!SolidQuad(Crossed), "A crossed shape is taken\n");
    ok(SolidQuad(Turn), "A turned shape is refused\n");
    Drop(Source);
}

static void
TestMasks()
{
    Mask *Dot = Mask::Create(41, 41), *Big, *Small, *Soft, *Half = Mask::Create(60, 20);
    int Wrong = 0;

    Dot->Row(20)[20] = 255;
    Big = GrownMask(Dot, 9);
    for (int y = 0; Big && y < 41; y++)
    {
        for (int x = 0; x < 41; x++)
        {
            float Distance = hypotf((float)x - 20, (float)y - 20);
            Wrong += (Distance <= 8.4f && Big->Row(y)[x] != 255) || (Distance >= 10.1f && Big->Row(y)[x]);
        }
    }
    ok(Big && !Wrong, "%d wrong pixels in a grown dot\n", Wrong);
    Small = GrownMask(Big, -8);
    ok(Small && Small->Row(20)[20] == 255 && !Small->Row(20)[23], "Shrinking gives %d %d\n", Small->Row(20)[20],
       Small->Row(20)[23]);
    for (int y = 0; y < 20; y++)
        memset(Half->Row(y), 255, 30);
    Soft = FeatheredMask(Half, 4);
    ok(Soft && abs(Soft->Row(10)[29] + Soft->Row(10)[30] - 255) <= 1, "A soft edge is off center: %d %d\n",
       Soft->Row(10)[29], Soft->Row(10)[30]);
    ok(Soft && Soft->Row(10)[2] == 255 && Soft->Row(10)[57] == 0, "A soft edge reaches too far\n");
    Drop(Dot);
    Drop(Big);
    Drop(Small);
    Drop(Soft);
    Drop(Half);
}

static void
TestFilters()
{
    Image *Source = Filled(60, 40, 0xFF406080), *Made;
    Box Area = MakeBox(5, 5, 55, 35);

    Source->Row(20)[30] = 0xFFFFFFFF;
    for (int k = (int)Effect::GaussianBlur; k <= (int)Effect::Clouds; k++)
    {
        Tuning Setup;
        int Broken = 0;
        DefaultTuning((Effect)k, 0xFF102030, 0xFFE0D0C0, &Setup);
        Made = Filtered(Source, Area, Setup);
        ok(Made && Made->Width == 50 && Made->Height == 30, "Filter %d gives no picture\n", k);
        for (int i = 0; Made && i < 1500; i++)
        {
            unsigned a = AlphaOf(Made->Data[i]);
            Broken += a != 255 || RedOf(Made->Data[i]) > a;
        }
        ok(!Broken, "Filter %d breaks %d pixels\n", k, Broken);
        if (k == (int)Effect::Median && Made)
            ok_hex(Made->Row(15)[25], 0xFF406080);
        Drop(Made);
    }
    Drop(Source);
}

static void
TestGradient()
{
    Image *Before = Filled(100, 20, 0xFF00FF00), *Out = Before->Clone();
    Point From = { 10, 10 }, To = { 90, 10 };

    PaintGradient(Before, Out, NULL, From, To, Gradient::Linear, 0xFF000000, 0xFFFFFFFF, false);
    ok_hex(Out->Row(3)[5], 0xFF000000);
    ok_hex(Out->Row(3)[95], 0xFFFFFFFF);
    ok(abs((int)GreenOf(Out->Row(3)[50]) - 129) <= 2, "The middle is %08x\n", Out->Row(3)[50]);
    PaintGradient(Before, Out, NULL, From, To, Gradient::Linear, 0xFF000000, 0, false);
    ok_hex(Out->Row(3)[95], 0xFF00FF00);
    PaintGradient(Before, Out, NULL, From, To, Gradient::Radial, 0xFFFF0000, 0xFF0000FF, false);
    ok_hex(Out->Row(10)[99], 0xFF0000FF);
    Drop(Before);
    Drop(Out);
}

START_TEST(effects)
{
    TestNeutral();
    TestAdjustments();
    TestLimits();
    TestBlur();
    TestResize();
    TestWarp();
    TestMasks();
    TestFilters();
    TestGradient();
}
