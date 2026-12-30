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
                                    Effect::Vibrance, Effect::HueSaturation, Effect::ColorBalance, Effect::ChannelMixer,
                                    Effect::SelectiveColor };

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

static Pixel
TunedSet(Effect Kind, int Set, const int *Values, Pixel Color)
{
    const Slider *Sliders;
    int Count = SlidersOf(Kind, &Sliders);
    Tuning Setup;
    Tuner Tool;

    DefaultTuning(Kind, 0xFF000000, 0xFFFFFFFF, &Setup);
    for (int i = 0; i < Count; i++)
        Setup.Values[ValueAt(Kind, Set, i)] = Values[i];
    ok(ValidTuning(&Setup), "Effect %d refuses the values of set %d\n", (int)Kind, Set);
    Tool.Prepare(Setup);
    return Tool.Tune(Color);
}

static void
TestSets()
{
    static const int Dim[] = { 0, 100, 255, 0, 128 }, Lift[] = { 100, 0, 0, 0, 0 };
    static const int Sink[] = { 0, 0, 0, 0, -100 };
    static const int Green[] = { 0, 100, 0, 0 }, Full[] = { 0, 0, 0, 100 };
    static const int NoMagenta[] = { 0, -100, 0, 0 }, NoBlack[] = { 0, 0, 0, -100 };

    ok_hex(TunedSet(Effect::Levels, 1, Dim, 0xFFFFFFFF), 0xFF80FFFF);
    ok_hex(TunedSet(Effect::Levels, 2, Dim, 0xFFFFFFFF), 0xFFFF80FF);
    ok_hex(TunedSet(Effect::Levels, 3, Dim, 0xFFFFFFFF), 0xFFFFFF80);
    ok_hex(TunedSet(Effect::Curves, 1, Lift, 0xFF000000), 0xFF400000);
    ok_hex(TunedSet(Effect::Curves, 3, Sink, 0xFFFFFFFF), 0xFFFFFFBF);
    ok_hex(TunedSet(Effect::ChannelMixer, 0, Green, 0xFF204060), 0xFF404060);
    ok_hex(TunedSet(Effect::ChannelMixer, 2, Full, 0xFF204060), 0xFF2040FF);
    ok_hex(TunedSet(Effect::SelectiveColor, 0, NoMagenta, 0xFFFF0000), 0xFFFFFF00);
    ok_hex(TunedSet(Effect::SelectiveColor, 0, NoMagenta, 0xFF0000FF), 0xFF0000FF);
    ok_hex(TunedSet(Effect::SelectiveColor, 8, NoBlack, 0xFF000000), 0xFFFFFFFF);
    ok_hex(TunedSet(Effect::SelectiveColor, 8, NoBlack, 0xFFC0C0C0), 0xFFC0C0C0);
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
        const int *Names;
        for (int i = 0; i < Count * SetsOf((Effect)k, &Names); i++)
        {
            const Slider &Range = Sliders[i % Count];
            int32_t &Value = Setup.Values[ValueAt((Effect)k, i / Count, i % Count)];
            int Start = Value;
            Value = Range.High + 1;
            ok(!ValidTuning(&Setup), "Effect %d takes too much for value %d\n", k, i);
            Value = Range.Low - 1;
            ok(!ValidTuning(&Setup), "Effect %d takes too little for value %d\n", k, i);
            Value = Start;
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
    for (int k = (int)Effect::GaussianBlur; k <= (int)Effect::Grain; k++)
    {
        Tuning Setup;
        int Broken = 0;
        if (k == (int)Effect::Clouds + 1)
            k = (int)Effect::ShadowsHighlights;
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

static Pixel
FilteredAt(const Image *Source, Effect Kind, int First, int Second, int Third, int X, int Y)
{
    Tuning Setup;
    Image *Made;
    Pixel Result = 0;

    DefaultTuning(Kind, 0xFF000000, 0xFFFFFFFF, &Setup);
    Setup.Values[0] = First;
    Setup.Values[1] = Second;
    Setup.Values[2] = Third;
    Made = Filtered(Source, Source->Bounds(), Setup);
    ok(Made != NULL, "Effect %d gives no picture\n", (int)Kind);
    if (Made)
        Result = Made->Row(Y)[X];
    Drop(Made);
    return Result;
}

static void
TestPhotoFilters()
{
    static const Effect Even[] = { Effect::Clarity, Effect::SurfaceBlur, Effect::LensBlur, Effect::OilPaint };
    Image *Dark = Filled(48, 48, 0xFF303030), *Light = Filled(48, 48, 0xFFD0D0D0), *Gray = Filled(48, 48, 0xFF808080);
    Image *Step = Filled(48, 48, 0xFF606060), *Dot = Filled(48, 48, 0xFF000000), *Made;
    Tuning Setup;
    int Sum = 0, Colored = 0;

    for (int k = 0; k < (int)_countof(Even); k++)
    {
        DefaultTuning(Even[k], 0, 0, &Setup);
        Made = Filtered(Gray, Gray->Bounds(), Setup);
        ok(Worst(Made, Gray) == 0, "Effect %d changes an even picture by %d\n", (int)Even[k], Worst(Made, Gray));
        Drop(Made);
    }
    ok(GreenOf(FilteredAt(Dark, Effect::ShadowsHighlights, 50, 0, 100, 20, 20)) > 0x40, "The shadows stay dark\n");
    ok_hex(FilteredAt(Light, Effect::ShadowsHighlights, 50, 0, 100, 20, 20), 0xFFD0D0D0);
    ok(GreenOf(FilteredAt(Light, Effect::ShadowsHighlights, 0, 50, 100, 20, 20)) < 0xC0, "The highlights stay\n");
    ok_hex(FilteredAt(Dark, Effect::ShadowsHighlights, 0, 50, 100, 20, 20), 0xFF303030);

    for (int y = 0; y < 48; y++)
    {
        for (int x = 0; x < 48; x++)
            Step->Row(y)[x] = x < 24 ? (x + y) & 1 ? 0xFF646464 : 0xFF5C5C5C : 0xFFC8C8C8;
    }
    ok(abs((int)GreenOf(FilteredAt(Step, Effect::SurfaceBlur, 4, 15, 0, 22, 20)) - 0x60) <= 1, "The grain stays\n");
    ok_hex(FilteredAt(Step, Effect::SurfaceBlur, 4, 15, 0, 24, 20), 0xFFC8C8C8);
    ok(GreenOf(FilteredAt(Step, Effect::Clarity, 100, 100, 0, 25, 20)) > 0xC8, "The edge gets no contrast\n");

    Dot->Row(20)[20] = 0xFFFFFFFF;
    ok_hex(FilteredAt(Dot, Effect::LensBlur, 3, 0, 0, 20, 20), 0xFF070707);
    ok_hex(FilteredAt(Dot, Effect::LensBlur, 3, 0, 0, 23, 21), 0xFF070707);
    ok_hex(FilteredAt(Dot, Effect::LensBlur, 3, 0, 0, 22, 23), 0xFF000000);
    ok(GreenOf(FilteredAt(Dot, Effect::LensBlur, 3, 100, 0, 20, 20)) > 0x40, "Bright spots do not grow\n");
    ok_hex(FilteredAt(Dot, Effect::OilPaint, 2, 20, 0, 20, 20), 0xFF000000);

    ok_hex(FilteredAt(Dark, Effect::Glow, 100, 50, 160, 20, 20), 0xFF303030);
    ok(GreenOf(FilteredAt(Light, Effect::Glow, 100, 50, 160, 20, 20)) > 0xE0, "Light parts do not glow\n");

    for (int k = 0; k < 2; k++)
    {
        Image *Plain = Filled(48, 48, k ? 0xFFFFFFFF : 0xFF000000);
        ok_hex(FilteredAt(Plain, Effect::Halftone, 8, 45, 0, 20, 20), k ? 0xFFFFFFFF : 0xFF000000);
        Drop(Plain);
    }
    DefaultTuning(Effect::Halftone, 0, 0, &Setup);
    Setup.Values[2] = 1;
    Made = Filtered(Gray, Gray->Bounds(), Setup);
    for (int i = 0; Made && i < 48 * 48; i++)
    {
        Sum += GreenOf(Made->Data[i]);
        Colored += RedOf(Made->Data[i]) != GreenOf(Made->Data[i]) || GreenOf(Made->Data[i]) != BlueOf(Made->Data[i]);
    }
    ok(abs(Sum / (48 * 48) - 0x80) <= 6, "The dots of a middle gray give %d\n", Sum / (48 * 48));
    ok(!Colored, "%d pixels are not gray\n", Colored);
    Drop(Made);

    DefaultTuning(Effect::Grain, 0, 0, &Setup);
    Image *All = Filtered(Gray, Gray->Bounds(), Setup), *Part = Filtered(Gray, MakeBox(10, 12, 40, 44), Setup);
    int Other = 0;
    Sum = 0;
    for (int i = 0; All && i < 48 * 48; i++)
        Sum += GreenOf(All->Data[i]);
    for (int y = 12; All && Part && y < 44; y++)
        Other += memcmp(All->Row(y) + 10, Part->Row(y - 12), 30 * sizeof(Pixel)) != 0;
    ok(abs(Sum / (48 * 48) - 0x80) <= 4, "The grain moves the tone to %d\n", Sum / (48 * 48));
    ok(All && Part && !Other, "%d rows of the grain depend on the area\n", Other);
    ok(Worst(All, Gray) > 8, "There is no grain\n");
    Drop(All);
    Drop(Part);
    Drop(Dark);
    Drop(Light);
    Drop(Gray);
    Drop(Step);
    Drop(Dot);
}

static void
TestHistogram()
{
    Image *Source = Filled(10, 10, 0xFF102030);
    uint32_t Counts[4][256];

    Source->Row(0)[0] = 0;
    Histogram(Source, NULL, Counts);
    ok_int(Counts[1][0x10], 99);
    ok_int(Counts[2][0x20], 99);
    ok_int(Counts[3][0x30], 99);
    ok_int(Counts[0][LumaOf(0xFF102030)], 99);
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
    TestSets();
    TestLimits();
    TestBlur();
    TestResize();
    TestWarp();
    TestMasks();
    TestFilters();
    TestPhotoFilters();
    TestHistogram();
    TestGradient();
}
