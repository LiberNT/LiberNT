/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Colour and tone adjustments
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "effects.h"
#include "resource.h"

namespace Paint
{

struct EffectInfo
{
    EffectClass Class;
    int Count;
    Slider Sliders[9];
};

static const EffectInfo Infos[] = {
    { EffectClass::Adjust, 0, { { 0, 0, 0, 0, 0, false } } },
    { EffectClass::Adjust, 2, { { IDS_BRIGHTNESS, -150, 150, 0, 0, false }, { IDS_CONTRAST, -100, 100, 0, 0, false } } },
    { EffectClass::Adjust, 5, { { IDS_INPUT_BLACK, 0, 253, 0, 0, false }, { IDS_GAMMA, 10, 999, 100, 2, false },
                                { IDS_INPUT_WHITE, 2, 255, 255, 0, false }, { IDS_OUTPUT_BLACK, 0, 255, 0, 0, false },
                                { IDS_OUTPUT_WHITE, 0, 255, 255, 0, false } } },
    { EffectClass::Adjust, 5, { { IDS_BLACKS, -100, 100, 0, 0, false }, { IDS_SHADOWS, -100, 100, 0, 0, false },
                                { IDS_MIDTONES, -100, 100, 0, 0, false }, { IDS_HIGHLIGHTS, -100, 100, 0, 0, false },
                                { IDS_WHITES, -100, 100, 0, 0, false } } },
    { EffectClass::Adjust, 3, { { IDS_EXPOSURE, -500, 500, 0, 2, false }, { IDS_OFFSET, -50, 50, 0, 2, false },
                                { IDS_GAMMA, 10, 999, 100, 2, false } } },
    { EffectClass::Adjust, 2, { { IDS_VIBRANCE, -100, 100, 0, 0, false }, { IDS_SATURATION, -100, 100, 0, 0, false } } },
    { EffectClass::Adjust, 4, { { IDS_HUE, -180, 180, 0, 0, false }, { IDS_SATURATION, -100, 100, 0, 0, false },
                                { IDS_LIGHTNESS, -100, 100, 0, 0, false }, { IDS_COLORIZE, 0, 1, 0, 0, true } } },
    { EffectClass::Adjust, 9, { { IDS_SHADOWS_RED, -100, 100, 0, 0, false },
                                { IDS_SHADOWS_GREEN, -100, 100, 0, 0, false },
                                { IDS_SHADOWS_BLUE, -100, 100, 0, 0, false },
                                { IDS_MIDTONES_RED, -100, 100, 0, 0, false },
                                { IDS_MIDTONES_GREEN, -100, 100, 0, 0, false },
                                { IDS_MIDTONES_BLUE, -100, 100, 0, 0, false },
                                { IDS_HIGHLIGHTS_RED, -100, 100, 0, 0, false },
                                { IDS_HIGHLIGHTS_GREEN, -100, 100, 0, 0, false },
                                { IDS_HIGHLIGHTS_BLUE, -100, 100, 0, 0, false } } },
    { EffectClass::Adjust, 6, { { IDS_REDS, -200, 300, 40, 0, false }, { IDS_YELLOWS, -200, 300, 60, 0, false },
                                { IDS_GREENS, -200, 300, 40, 0, false }, { IDS_CYANS, -200, 300, 60, 0, false },
                                { IDS_BLUES, -200, 300, 20, 0, false }, { IDS_MAGENTAS, -200, 300, 80, 0, false } } },
    { EffectClass::Adjust, 1, { { IDS_DENSITY, 1, 100, 25, 0, false } } },
    { EffectClass::Adjust, 1, { { IDS_REVERSE, 0, 1, 0, 0, true } } },
    { EffectClass::Adjust, 1, { { IDS_STEPS, 2, 255, 4, 0, false } } },
    { EffectClass::Adjust, 1, { { IDS_LEVEL, 1, 255, 128, 0, false } } },
    { EffectClass::Adjust, 0, { { 0, 0, 0, 0, 0, false } } },
    { EffectClass::Filter, 1, { { IDS_RADIUS, 1, 2500, 20, 1, false } } },
    { EffectClass::Filter, 2, { { IDS_ANGLE, -180, 180, 0, 0, false }, { IDS_DISTANCE, 1, 999, 20, 0, false } } },
    { EffectClass::Filter, 1, { { IDS_AMOUNT, 1, 100, 20, 0, false } } },
    { EffectClass::Filter, 3, { { IDS_AMOUNT, 1, 500, 100, 0, false }, { IDS_RADIUS, 1, 1000, 10, 1, false },
                                { IDS_THRESHOLD, 0, 255, 0, 0, false } } },
    { EffectClass::Filter, 1, { { IDS_RADIUS, 1, 2500, 100, 1, false } } },
    { EffectClass::Filter, 2, { { IDS_AMOUNT, 1, 400, 12, 0, false }, { IDS_ONE_COLOR, 0, 1, 0, 0, true } } },
    { EffectClass::Filter, 1, { { IDS_RADIUS, 1, 50, 2, 0, false } } },
    { EffectClass::Filter, 1, { { IDS_CELL, 2, 300, 12, 0, false } } },
    { EffectClass::Filter, 3, { { IDS_ANGLE, -180, 180, 135, 0, false }, { IDS_HEIGHT, 1, 100, 3, 0, false },
                                { IDS_AMOUNT, 1, 500, 100, 0, false } } },
    { EffectClass::Filter, 1, { { IDS_AMOUNT, 1, 500, 100, 0, false } } },
    { EffectClass::Filter, 2, { { IDS_AMOUNT, -100, 100, -50, 0, false }, { IDS_MIDPOINT, 0, 100, 50, 0, false } } },
    { EffectClass::Filter, 1, { { IDS_SCALE, 4, 1000, 200, 0, false } } },
    { EffectClass::Select, 1, { { IDS_RADIUS, 1, 2500, 50, 1, false } } },
    { EffectClass::Select, 1, { { IDS_PIXEL_COUNT, 1, 500, 4, 0, false } } },
    { EffectClass::Select, 1, { { IDS_PIXEL_COUNT, 1, 500, 4, 0, false } } },
    { EffectClass::Select, 1, { { IDS_PIXEL_COUNT, 1, 500, 4, 0, false } } },
    { EffectClass::Select, 1, { { IDS_RADIUS, 1, 100, 4, 0, false } } },
    { EffectClass::Select, 1, { { IDS_FUZZINESS, 0, 255, 40, 0, false } } },
    { EffectClass::Outline, 3, { { IDS_WIDTH, 1, 250, 3, 0, false }, { IDS_PLACE, -1, 1, 0, 0, false },
                                 { IDS_OPACITY, 1, 100, 100, 0, false } } },
    { EffectClass::Layer, 4, { { IDS_OPACITY, 1, 100, 60, 0, false }, { IDS_ANGLE, -180, 180, 120, 0, false },
                               { IDS_DISTANCE, 0, 500, 10, 0, false }, { IDS_SIZE, 0, 250, 10, 0, false } } },
    { EffectClass::Picture, 1, { { IDS_ANGLE, -1800, 1800, 0, 1, false } } },
    { EffectClass::Adjust, 4, { { IDS_RED, -200, 200, 0, 0, false }, { IDS_GREEN, -200, 200, 0, 0, false },
                                { IDS_BLUE, -200, 200, 0, 0, false }, { IDS_CONSTANT, -200, 200, 0, 0, false } } },
    { EffectClass::Adjust, 4, { { IDS_CYAN, -100, 100, 0, 0, false }, { IDS_MAGENTA, -100, 100, 0, 0, false },
                                { IDS_YELLOW, -100, 100, 0, 0, false }, { IDS_BLACK, -100, 100, 0, 0, false } } },
    { EffectClass::Filter, 3, { { IDS_SHADOWS, 0, 100, 35, 0, false }, { IDS_HIGHLIGHTS, 0, 100, 0, 0, false },
                                { IDS_RADIUS, 1, 2500, 300, 1, false } } },
    { EffectClass::Filter, 2, { { IDS_AMOUNT, -100, 100, 30, 0, false }, { IDS_RADIUS, 1, 2500, 400, 1, false } } },
    { EffectClass::Filter, 2, { { IDS_RADIUS, 1, 50, 5, 0, false }, { IDS_THRESHOLD, 1, 255, 15, 0, false } } },
    { EffectClass::Filter, 2, { { IDS_RADIUS, 1, 60, 8, 0, false }, { IDS_HIGHLIGHTS, 0, 100, 0, 0, false } } },
    { EffectClass::Filter, 2, { { IDS_RADIUS, 1, 20, 4, 0, false }, { IDS_STEPS, 2, 64, 20, 0, false } } },
    { EffectClass::Filter, 3, { { IDS_CELL, 3, 100, 8, 0, false }, { IDS_ANGLE, -180, 180, 45, 0, false },
                                { IDS_ONE_COLOR, 0, 1, 0, 0, true } } },
    { EffectClass::Filter, 3, { { IDS_AMOUNT, 1, 200, 60, 0, false }, { IDS_RADIUS, 1, 2500, 150, 1, false },
                                { IDS_THRESHOLD, 0, 254, 160, 0, false } } },
    { EffectClass::Filter, 2, { { IDS_AMOUNT, 1, 100, 25, 0, false }, { IDS_SIZE, 10, 200, 15, 1, false } } },
    { EffectClass::Layer, 4, { { IDS_OPACITY, 1, 100, 60, 0, false }, { IDS_ANGLE, -180, 180, 120, 0, false },
                               { IDS_DISTANCE, 0, 500, 6, 0, false }, { IDS_SIZE, 0, 250, 10, 0, false } } },
    { EffectClass::Layer, 2, { { IDS_OPACITY, 1, 100, 75, 0, false }, { IDS_SIZE, 1, 250, 16, 0, false } } },
    { EffectClass::Layer, 1, { { IDS_OPACITY, 1, 100, 100, 0, false } } },
    { EffectClass::Layer, 3, { { IDS_OPACITY, 1, 100, 100, 0, false }, { IDS_WIDTH, 1, 250, 3, 0, false },
                               { IDS_PLACE, -1, 1, 1, 0, false } } },
};

static_assert(sizeof(Infos) / sizeof(Infos[0]) == (size_t)Effect::Count, "Every effect needs its sliders");

EffectClass ClassOf(Effect kind)
{
    return Infos[(int)kind].Class;
}

int SlidersOf(Effect kind, const Slider **sliders)
{
    *sliders = Infos[(int)kind].Sliders;
    return Infos[(int)kind].Count;
}

int SetsOf(Effect kind, const int **names)
{
    static const int Channels[] = { IDS_ALL_CHANNELS, IDS_RED, IDS_GREEN, IDS_BLUE };
    static const int Ranges[] = { IDS_REDS, IDS_YELLOWS, IDS_GREENS, IDS_CYANS, IDS_BLUES, IDS_MAGENTAS, IDS_WHITES,
                                  IDS_NEUTRALS, IDS_BLACKS };

    static_assert(NextSets + 3 * 5 <= MaxValues && NextSets + 8 * 4 <= MaxValues, "The sets do not fit");
    switch (kind)
    {
        case Effect::Levels:
        case Effect::Curves: *names = Channels; return 4;
        case Effect::ChannelMixer: *names = Channels + 1; return 3;
        case Effect::SelectiveColor: *names = Ranges; return 9;
        default: *names = NULL; return 1;
    }
}

int ValueAt(Effect kind, int set, int slider)
{
    return set ? NextSets + (set - 1) * Infos[(int)kind].Count + slider : slider;
}

int StartOf(Effect kind, int set, int slider)
{
    return kind == Effect::ChannelMixer ? (set == slider ? 100 : 0) : Infos[(int)kind].Sliders[slider].Start;
}

bool Seeded(Effect kind)
{
    return kind == Effect::Noise || kind == Effect::Clouds || kind == Effect::Grain;
}

void DefaultTuning(Effect kind, Pixel first, Pixel second, Tuning *tuning)
{
    const Slider *sliders;
    const int *names;
    int count = SlidersOf(kind, &sliders);

    memset(tuning, 0, sizeof(*tuning));
    tuning->Kind = kind;
    for (int set = SetsOf(kind, &names) - 1; set >= 0; set--)
    {
        for (int i = 0; i < count; i++)
            tuning->Values[ValueAt(kind, set, i)] = StartOf(kind, set, i);
    }
    tuning->Values[FirstColor] = (int32_t)first;
    tuning->Values[SecondColor] = (int32_t)second;
}

bool ValidTuning(const Tuning *tuning)
{
    const Slider *sliders;
    const int *names;
    int count;

    if ((int)tuning->Kind >= (int)Effect::Count)
        return false;
    count = SlidersOf(tuning->Kind, &sliders);
    for (int set = SetsOf(tuning->Kind, &names) - 1; set >= 0; set--)
    {
        for (int i = 0; i < count; i++)
        {
            int value = tuning->Values[ValueAt(tuning->Kind, set, i)];
            if (value < sliders[i].Low || value > sliders[i].High)
                return false;
        }
    }
    return true;
}

static float ToLinear(float v)
{
    return v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f);
}

static float FromLinear(float v)
{
    return v <= 0.0031308f ? v * 12.92f : 1.055f * powf(v, 1 / 2.4f) - 0.055f;
}

static uint8_t Byte(float v)
{
    return (uint8_t)Round(Clamp(v, 0.0f, 1.0f) * 255);
}

void MakeSpline(const int32_t *moves, uint8_t *curve)
{
    static const float X[5] = { 0, 64, 128, 192, 255 };
    float y[5], slope[4], tangent[5];

    for (int i = 0; i < 5; i++)
        y[i] = Clamp(X[i] + moves[i] * 0.64f, 0.0f, 255.0f);
    for (int i = 0; i < 4; i++)
        slope[i] = (y[i + 1] - y[i]) / (X[i + 1] - X[i]);
    tangent[0] = slope[0];
    tangent[4] = slope[3];
    for (int i = 1; i < 4; i++)
        tangent[i] = slope[i - 1] * slope[i] <= 0 ? 0 : 2 * slope[i - 1] * slope[i] / (slope[i - 1] + slope[i]);
    for (int v = 0, i = 0; v < 256; v++)
    {
        while (i < 3 && v > X[i + 1])
            i++;
        float h = X[i + 1] - X[i], t = (v - X[i]) / h, t2 = t * t, t3 = t2 * t;
        curve[v] = (uint8_t)Clamp(Round((2 * t3 - 3 * t2 + 1) * y[i] + (t3 - 2 * t2 + t) * h * tangent[i] +
                                        (3 * t2 - 2 * t3) * y[i + 1] + (t3 - t2) * h * tangent[i + 1]), 0, 255);
    }
}

static uint8_t LevelAt(const int32_t *v, int i)
{
    float y = Clamp((i - v[0]) / (float)Max(1, v[2] - v[0]), 0.0f, 1.0f);

    y = v[1] == 100 ? y : powf(y, 100.0f / v[1]);
    return Byte((v[3] + y * (v[4] - v[3])) / 255);
}

void Tuner::Prepare(const Tuning &tuning)
{
    const int32_t *v = tuning.Values;

    m_Tuning = tuning;
    m_Curved = true;
    for (int i = 0; i < 256; i++)
    {
        float x = i / 255.0f, y = x;
        switch (tuning.Kind)
        {
            case Effect::Brightness:
            {
                float slope = v[1] >= 0 ? tanf((v[1] * 0.0045f + 0.45f) * 1.5707963f) / tanf(0.45f * 1.5707963f) :
                                          1 + v[1] / 100.0f;
                y = powf(x, powf(2, -v[0] / 100.0f));
                y = (y - 0.5f) * slope + 0.5f;
                break;
            }
            case Effect::Exposure:
                y = Max(0.0f, ToLinear(x) * powf(2, v[0] / 100.0f) + v[1] / 100.0f);
                y = FromLinear(v[2] == 100 ? y : powf(y, 100.0f / v[2]));
                break;
            case Effect::Posterize:
                y = floorf(Min(x * v[0], v[0] - 1.0f)) / (v[0] - 1);
                break;
            case Effect::Invert:
                y = 1 - x;
                break;
            case Effect::Levels:
            case Effect::Curves:
            case Effect::ColorBalance:
                break;
            default:
                m_Curved = false;
                break;
        }
        for (int c = 0; c < 3; c++)
            m_Curve[c][i] = Byte(y);
        if (tuning.Kind == Effect::ColorBalance)
        {
            float dark = Clamp((x - 0.333f) / -0.25f + 0.5f, 0.0f, 1.0f) * 0.7f;
            float light = Clamp((x + 0.333f - 1) / 0.25f + 0.5f, 0.0f, 1.0f) * 0.7f;
            float middle = Clamp((x - 0.333f) / 0.25f + 0.5f, 0.0f, 1.0f) *
                           Clamp((x + 0.333f - 1) / -0.25f + 0.5f, 0.0f, 1.0f) * 0.7f;
            for (int c = 0; c < 3; c++)
                m_Curve[c][i] = Byte(x + (v[c] * dark + v[3 + c] * middle + v[6 + c] * light) / 100.0f);
        }
    }
    if (tuning.Kind == Effect::Levels || tuning.Kind == Effect::Curves)
    {
        uint8_t curves[4][256];
        for (int set = 0; set < 4; set++)
        {
            const int32_t *own = v + ValueAt(tuning.Kind, set, 0);
            if (tuning.Kind == Effect::Curves)
                MakeSpline(own, curves[set]);
            for (int i = 0; tuning.Kind == Effect::Levels && i < 256; i++)
                curves[set][i] = LevelAt(own, i);
        }
        for (int c = 0; c < 3; c++)
        {
            for (int i = 0; i < 256; i++)
                m_Curve[c][i] = curves[0][curves[c + 1][i]];
        }
    }
}

static void ToHsl(float r, float g, float b, float *h, float *s, float *l)
{
    float high = Max(r, Max(g, b)), low = Min(r, Min(g, b)), range = high - low;

    *l = (high + low) / 2;
    *s = range <= 0 ? 0 : range / (1 - fabsf(2 * *l - 1) + 1e-9f);
    *h = 0;
    if (range > 0)
        *h = high == r ? fmodf((g - b) / range + 6, 6.0f) : high == g ? (b - r) / range + 2 : (r - g) / range + 4;
}

static void HslToRgb(float h, float s, float l, float *r, float *g, float *b)
{
    float *const out[3] = { r, g, b };
    static const float Shift[3] = { 0, 8, 4 };
    float a = s * Min(l, 1 - l);

    for (int c = 0; c < 3; c++)
    {
        float k = fmodf(Shift[c] + h * 2, 12.0f);
        *out[c] = l - a * Clamp(Min(k - 3, 9 - k), -1.0f, 1.0f);
    }
}

void Tuner::Tone(float *r, float *g, float *b) const
{
    const int32_t *v = m_Tuning.Values;
    float luma = 0.2126f * *r + 0.7152f * *g + 0.0722f * *b, h, s, l;

    switch (m_Tuning.Kind)
    {
        case Effect::Vibrance:
        {
            float high = Max(*r, Max(*g, *b)), low = Min(*r, Min(*g, *b));
            float grow = (1 + v[1] / 100.0f) * (1 + v[0] / 100.0f * (1 - (high - low)));
            *r = luma + (*r - luma) * grow;
            *g = luma + (*g - luma) * grow;
            *b = luma + (*b - luma) * grow;
            break;
        }
        case Effect::HueSaturation:
        {
            float light = v[2] / 100.0f;
            ToHsl(*r, *g, *b, &h, &s, &l);
            if (v[3])
            {
                h = fmodf(v[0] / 60.0f + 6, 6.0f);
                s = (v[1] + 100) / 200.0f;
            }
            else
            {
                h = fmodf(h + v[0] / 60.0f + 6, 6.0f);
                s = Clamp(v[1] > 0 && v[1] < 100 ? s / (1 - v[1] / 100.0f) : v[1] == 100 ? (s > 0 ? 1.0f : 0.0f) :
                                                                            s * (1 + v[1] / 100.0f), 0.0f, 1.0f);
            }
            l = light < 0 ? l * (1 + light) : l + (1 - l) * light;
            HslToRgb(h, s, l, r, g, b);
            break;
        }
        case Effect::BlackWhite:
        {
            float high = Max(*r, Max(*g, *b)), low = Min(*r, Min(*g, *b)), part, gray;
            int at, next;
            ToHsl(*r, *g, *b, &h, &s, &l);
            at = Clamp((int)h, 0, 5);
            next = (at + 1) % 6;
            part = h - at;
            gray = low + (high - low) * (v[at] * (1 - part) + v[next] * part) / 100;
            *r = *g = *b = gray;
            break;
        }
        case Effect::PhotoFilter:
        {
            Pixel color = (Pixel)v[FirstColor];
            float density = v[0] / 100.0f, out[3], after;
            out[0] = *r * (1 - density + density * RedOf(color) / 255.0f);
            out[1] = *g * (1 - density + density * GreenOf(color) / 255.0f);
            out[2] = *b * (1 - density + density * BlueOf(color) / 255.0f);
            after = 0.2126f * out[0] + 0.7152f * out[1] + 0.0722f * out[2];
            *r = out[0] + luma - after;
            *g = out[1] + luma - after;
            *b = out[2] + luma - after;
            break;
        }
        case Effect::GradientMap:
        {
            Pixel a = (Pixel)v[v[0] ? SecondColor : FirstColor], z = (Pixel)v[v[0] ? FirstColor : SecondColor];
            *r = (RedOf(a) * (1 - luma) + RedOf(z) * luma) / 255;
            *g = (GreenOf(a) * (1 - luma) + GreenOf(z) * luma) / 255;
            *b = (BlueOf(a) * (1 - luma) + BlueOf(z) * luma) / 255;
            break;
        }
        case Effect::ChannelMixer:
        {
            float from[3] = { *r, *g, *b }, out[3];
            for (int c = 0; c < 3; c++)
            {
                const int32_t *part = v + ValueAt(Effect::ChannelMixer, c, 0);
                out[c] = (from[0] * part[0] + from[1] * part[1] + from[2] * part[2] + part[3]) / 100;
            }
            *r = out[0];
            *g = out[1];
            *b = out[2];
            break;
        }
        case Effect::SelectiveColor:
        {
            float color[3] = { *r, *g, *b }, move[3] = { 0, 0, 0 }, weight[9];
            float high = Max(*r, Max(*g, *b)), low = Min(*r, Min(*g, *b)), middle = *r + *g + *b - high - low;
            weight[0] = high == *r ? high - middle : 0;
            weight[1] = low == *b ? middle - low : 0;
            weight[2] = high == *g ? high - middle : 0;
            weight[3] = low == *r ? middle - low : 0;
            weight[4] = high == *b ? high - middle : 0;
            weight[5] = low == *g ? middle - low : 0;
            weight[6] = Max(0.0f, low * 2 - 1);
            weight[7] = 1 - fabsf(high - 0.5f) - fabsf(low - 0.5f);
            weight[8] = Max(0.0f, 1 - high * 2);
            for (int set = 0; set < 9; set++)
            {
                const int32_t *ink = v + ValueAt(Effect::SelectiveColor, set, 0);
                for (int c = 0; c < 3; c++)
                    move[c] += weight[set] * ((1 + ink[c] / 100.0f) * (1 + ink[3] / 100.0f) - 1) * (1 - color[c]);
            }
            *r -= move[0];
            *g -= move[1];
            *b -= move[2];
            break;
        }
        case Effect::Threshold:
            *r = *g = *b = Round(luma * 255) >= v[0] ? 1.0f : 0.0f;
            break;
        default:
            break;
    }
}

Pixel Tuner::Tune(Pixel solid) const
{
    float r, g, b;

    if (m_Curved)
        return MakePixel(AlphaOf(solid), m_Curve[0][RedOf(solid)], m_Curve[1][GreenOf(solid)],
                         m_Curve[2][BlueOf(solid)]);
    r = RedOf(solid) / 255.0f;
    g = GreenOf(solid) / 255.0f;
    b = BlueOf(solid) / 255.0f;
    Tone(&r, &g, &b);
    return MakePixel(AlphaOf(solid), Byte(r), Byte(g), Byte(b));
}

void Histogram(const Image *image, const Mask *mask, uint32_t counts[4][256])
{
    Box box = mask ? MaskBounds(mask) : image->Bounds();

    memset(counts, 0, 4 * sizeof(counts[0]));
    for (int y = box.Top; y < box.Bottom; y++)
    {
        for (int x = box.Left; x < box.Right; x++)
        {
            Pixel p = image->Row(y)[x];
            if (!AlphaOf(p) || (mask && mask->Row(y)[x] < 128))
                continue;
            p = Unpremultiply(p);
            counts[0][LumaOf(p)]++;
            counts[1][RedOf(p)]++;
            counts[2][GreenOf(p)]++;
            counts[3][BlueOf(p)]++;
        }
    }
}

}
