/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Adjustments and filters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "image.h"

namespace Paint
{

const int MaxValues = 44;
const int OldValues = 12;
const int SeedValue = 9;
const int FirstColor = 10;
const int SecondColor = 11;
const int NextSets = 12;

enum class Effect : uint8_t
{
    None,
    Brightness,
    Levels,
    Curves,
    Exposure,
    Vibrance,
    HueSaturation,
    ColorBalance,
    BlackWhite,
    PhotoFilter,
    GradientMap,
    Posterize,
    Threshold,
    Invert,
    GaussianBlur,
    MotionBlur,
    ZoomBlur,
    Sharpen,
    HighPass,
    Noise,
    Median,
    Pixelate,
    Emboss,
    Edges,
    Vignette,
    Clouds,
    Feather,
    Expand,
    Contract,
    Border,
    Smooth,
    ColorRange,
    Outline,
    Shadow,
    Rotate,
    ChannelMixer,
    SelectiveColor,
    ShadowsHighlights,
    Clarity,
    SurfaceBlur,
    LensBlur,
    OilPaint,
    Halftone,
    Glow,
    Grain,
    InnerShadow,
    OuterGlow,
    ColorOverlay,
    Rim,
    Count
};

enum class EffectClass
{
    Adjust,
    Filter,
    Select,
    Outline,
    Layer,
    Picture
};

struct Slider
{
    int Name;
    int Low, High, Start;
    int Digits;
    bool Switch;
};

struct Tuning
{
    Effect Kind;
    int32_t Values[MaxValues];
};

enum class Gradient
{
    Linear,
    Radial,
    Angle,
    Reflected,
    Diamond,
    Count
};

EffectClass ClassOf(Effect kind);
int SlidersOf(Effect kind, const Slider **sliders);
int SetsOf(Effect kind, const int **names);
int ValueAt(Effect kind, int set, int slider);
void MakeSpline(const int32_t *moves, uint8_t *curve);
int StartOf(Effect kind, int set, int slider);
bool Seeded(Effect kind);
void DefaultTuning(Effect kind, Pixel first, Pixel second, Tuning *tuning);
bool ValidTuning(const Tuning *tuning);

class Tuner
{
public:
    void Prepare(const Tuning &tuning);
    Pixel Tune(Pixel solid) const;
    bool HasCurve() const { return m_Curved; }
    unsigned CurveAt(int channel, unsigned value) const { return m_Curve[channel][value]; }

private:
    void Tone(float *r, float *g, float *b) const;

    Tuning m_Tuning;
    bool m_Curved;
    uint8_t m_Curve[3][256];
};

bool BlurImage(Image *image, float radius);
Image *Filtered(const Image *source, const Box &area, const Tuning &tuning);
void PaintGradient(const Image *before, Image *out, const Mask *mask, Point from, Point to, Gradient kind, Pixel first,
                   Pixel last, bool locked);
void Histogram(const Image *image, const Mask *mask, uint32_t counts[4][256]);
uint32_t Hash(uint32_t v);

}
