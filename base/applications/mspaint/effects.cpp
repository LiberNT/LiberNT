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

void DefaultTuning(Effect kind, Pixel first, Pixel second, Tuning *tuning)
{
    const Slider *sliders;
    int count = SlidersOf(kind, &sliders);

    memset(tuning, 0, sizeof(*tuning));
    tuning->Kind = kind;
    for (int i = 0; i < count; i++)
        tuning->Values[i] = sliders[i].Start;
    tuning->Values[FirstColor] = (int32_t)first;
    tuning->Values[SecondColor] = (int32_t)second;
}

bool ValidTuning(const Tuning *tuning)
{
    const Slider *sliders;
    int count;

    if ((int)tuning->Kind >= (int)Effect::Count)
        return false;
    count = SlidersOf(tuning->Kind, &sliders);
    for (int i = 0; i < count; i++)
    {
        if (tuning->Values[i] < sliders[i].Low || tuning->Values[i] > sliders[i].High)
            return false;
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

static void MakeSpline(const int32_t *moves, uint8_t *curve)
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
            case Effect::Levels:
                y = Clamp((i - v[0]) / (float)Max(1, v[2] - v[0]), 0.0f, 1.0f);
                y = v[1] == 100 ? y : powf(y, 100.0f / v[1]);
                y = (v[3] + y * (v[4] - v[3])) / 255;
                break;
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
    if (tuning.Kind == Effect::Curves)
    {
        MakeSpline(v, m_Curve[0]);
        memcpy(m_Curve[1], m_Curve[0], 256);
        memcpy(m_Curve[2], m_Curve[0], 256);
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

void Histogram(const Image *image, const Mask *mask, uint32_t counts[256])
{
    Box box = mask ? MaskBounds(mask) : image->Bounds();

    memset(counts, 0, 256 * sizeof(counts[0]));
    for (int y = box.Top; y < box.Bottom; y++)
    {
        for (int x = box.Left; x < box.Right; x++)
        {
            Pixel p = image->Row(y)[x];
            if (AlphaOf(p) && (!mask || mask->Row(y)[x] >= 128))
                counts[LumaOf(Unpremultiply(p))]++;
        }
    }
}

}
