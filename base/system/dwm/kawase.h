/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Dual Kawase blur with the saturation and noise of the Plasma background effect
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <math.h>

#define DWM_KAWASE_STRENGTH   15u
#define DWM_KAWASE_NOISE      5u
#define DWM_KAWASE_SATURATION 150u
#define DWM_KAWASE_MAX_LEVELS 4u

typedef struct _DWM_KAWASE_STEP
{
    UCHAR Iterations;
    UCHAR Offset;
    USHORT Expand;
} DWM_KAWASE_STEP;

static const DWM_KAWASE_STEP DwmKawaseSteps[15] =
{
    {1, 1, 10}, {1, 2, 10}, {2, 2, 20}, {2, 3, 20}, {3, 2, 50}, {3, 3, 50}, {3, 3, 50}, {3, 4, 50},
    {3, 5, 50}, {4, 3, 150}, {4, 4, 150}, {4, 5, 150}, {4, 6, 150}, {4, 7, 150}, {4, 8, 150}
};

static __inline DWM_KAWASE_STEP
DwmKawaseStep(ULONG Strength)
{
    if (Strength < 1)
        Strength = 1;
    if (Strength > 15)
        Strength = 15;
    return DwmKawaseSteps[Strength - 1];
}

/* Taps of one pass: x and y in half texels times the offset, and the weight */
static __inline ULONG
DwmKawaseTaps(BOOL Down, float (*Taps)[4])
{
    static const float DownTaps[][3] =
    {
        {0, 0, 4}, {-1, -1, 1}, {1, 1, 1}, {1, -1, 1}, {-1, 1, 1}
    };
    static const float UpTaps[][3] =
    {
        {-2, 0, 1}, {-1, 1, 2}, {0, 2, 1}, {1, 1, 2}, {2, 0, 1}, {1, -1, 2}, {0, -2, 1}, {-1, -1, 2}
    };
    const float (*Source)[3] = Down ? DownTaps : UpTaps;
    ULONG Count = Down ? ARRAYSIZE(DownTaps) : ARRAYSIZE(UpTaps), Index;

    for (Index = 0; Index < Count; ++Index)
    {
        Taps[Index][0] = Source[Index][0];
        Taps[Index][1] = Source[Index][1];
        Taps[Index][2] = Source[Index][2] / (Down ? 8.0f : 12.0f);
        Taps[Index][3] = 0.0f;
    }
    return Count;
}

static __inline LONG
DwmKawaseLevelSize(LONG Size, ULONG Level)
{
    LONG Divisor = 1L << Level, Value = (Size + Divisor / 2) / Divisor;

    return Value > 0 ? Value : 1;
}

static __inline SIZE_T
DwmKawaseScratchCount(LONG Width, LONG Height, ULONG Iterations)
{
    SIZE_T Count = 0;
    ULONG Level;

    for (Level = 0; Level <= Iterations; ++Level)
        Count += (SIZE_T)DwmKawaseLevelSize(Width, Level) * (SIZE_T)DwmKawaseLevelSize(Height, Level);
    return Count;
}

static __inline VOID
DwmKawaseSample(const ULONG *Pixels, LONG Width, LONG Height, float U, float V, float *Rgb)
{
    float X = U * (float)Width - 0.5f, Y = V * (float)Height - 0.5f;
    float Fx, Fy, Fx1, Fy1;
    LONG X0 = (LONG)floorf(X), Y0 = (LONG)floorf(Y), X1, Y1;
    ULONG A, B, C, D;
    int Shift, Channel;

    Fx = X - (float)X0;
    Fy = Y - (float)Y0;
    Fx1 = 1.0f - Fx;
    Fy1 = 1.0f - Fy;
    X1 = X0 + 1;
    Y1 = Y0 + 1;
    X0 = X0 < 0 ? 0 : X0 >= Width ? Width - 1 : X0;
    X1 = X1 < 0 ? 0 : X1 >= Width ? Width - 1 : X1;
    Y0 = Y0 < 0 ? 0 : Y0 >= Height ? Height - 1 : Y0;
    Y1 = Y1 < 0 ? 0 : Y1 >= Height ? Height - 1 : Y1;
    A = Pixels[Y0 * Width + X0];
    B = Pixels[Y0 * Width + X1];
    C = Pixels[Y1 * Width + X0];
    D = Pixels[Y1 * Width + X1];
    for (Channel = 0, Shift = 16; Channel < 3; ++Channel, Shift -= 8)
    {
        Rgb[Channel] = ((float)((A >> Shift) & 0xFFu) * Fx1 + (float)((B >> Shift) & 0xFFu) * Fx) * Fy1 +
                       ((float)((C >> Shift) & 0xFFu) * Fx1 + (float)((D >> Shift) & 0xFFu) * Fx) * Fy;
    }
}

static __inline ULONG
DwmKawaseChannel(float Value)
{
    if (Value <= 0.0f)
        return 0;
    if (Value >= 255.0f)
        return 255;
    return (ULONG)(Value + 0.5f);
}

static __inline ULONG
DwmKawasePack(const float *Rgb)
{
    return (DwmKawaseChannel(Rgb[0]) << 16) | (DwmKawaseChannel(Rgb[1]) << 8) | DwmKawaseChannel(Rgb[2]);
}

static __inline VOID
DwmKawaseAddTap(const ULONG *Pixels, LONG Width, LONG Height, float U, float V, float Weight, float *Sum)
{
    float Rgb[3];

    DwmKawaseSample(Pixels, Width, Height, U, V, Rgb);
    Sum[0] += Rgb[0] * Weight;
    Sum[1] += Rgb[1] * Weight;
    Sum[2] += Rgb[2] * Weight;
}

static __inline VOID
DwmKawaseDownFilter(const ULONG *Pixels, LONG Width, LONG Height, float U, float V, LONG Offset, float *Rgb)
{
    float Hx = 0.5f / (float)Width * (float)Offset, Hy = 0.5f / (float)Height * (float)Offset;

    Rgb[0] = Rgb[1] = Rgb[2] = 0.0f;
    DwmKawaseAddTap(Pixels, Width, Height, U, V, 4.0f, Rgb);
    DwmKawaseAddTap(Pixels, Width, Height, U - Hx, V - Hy, 1.0f, Rgb);
    DwmKawaseAddTap(Pixels, Width, Height, U + Hx, V + Hy, 1.0f, Rgb);
    DwmKawaseAddTap(Pixels, Width, Height, U + Hx, V - Hy, 1.0f, Rgb);
    DwmKawaseAddTap(Pixels, Width, Height, U - Hx, V + Hy, 1.0f, Rgb);
    Rgb[0] /= 8.0f;
    Rgb[1] /= 8.0f;
    Rgb[2] /= 8.0f;
}

static __inline VOID
DwmKawaseUpFilter(const ULONG *Pixels, LONG Width, LONG Height, float U, float V, LONG Offset, float *Rgb)
{
    float Hx = 0.5f / (float)Width * (float)Offset, Hy = 0.5f / (float)Height * (float)Offset;

    Rgb[0] = Rgb[1] = Rgb[2] = 0.0f;
    DwmKawaseAddTap(Pixels, Width, Height, U - 2.0f * Hx, V, 1.0f, Rgb);
    DwmKawaseAddTap(Pixels, Width, Height, U - Hx, V + Hy, 2.0f, Rgb);
    DwmKawaseAddTap(Pixels, Width, Height, U, V + 2.0f * Hy, 1.0f, Rgb);
    DwmKawaseAddTap(Pixels, Width, Height, U + Hx, V + Hy, 2.0f, Rgb);
    DwmKawaseAddTap(Pixels, Width, Height, U + 2.0f * Hx, V, 1.0f, Rgb);
    DwmKawaseAddTap(Pixels, Width, Height, U + Hx, V - Hy, 2.0f, Rgb);
    DwmKawaseAddTap(Pixels, Width, Height, U, V - 2.0f * Hy, 1.0f, Rgb);
    DwmKawaseAddTap(Pixels, Width, Height, U - Hx, V - Hy, 2.0f, Rgb);
    Rgb[0] /= 12.0f;
    Rgb[1] /= 12.0f;
    Rgb[2] /= 12.0f;
}

static __inline VOID
DwmKawasePass(const ULONG *Source, LONG SourceWidth, LONG SourceHeight, ULONG *Target, LONG TargetWidth,
              LONG TargetHeight, LONG Offset, BOOL Down)
{
    float Rgb[3];
    LONG X, Y;

    for (Y = 0; Y < TargetHeight; ++Y)
    {
        for (X = 0; X < TargetWidth; ++X)
        {
            float U = ((float)X + 0.5f) / (float)TargetWidth, V = ((float)Y + 0.5f) / (float)TargetHeight;

            if (Down)
                DwmKawaseDownFilter(Source, SourceWidth, SourceHeight, U, V, Offset, Rgb);
            else
                DwmKawaseUpFilter(Source, SourceWidth, SourceHeight, U, V, Offset, Rgb);
            Target[Y * TargetWidth + X] = DwmKawasePack(Rgb);
        }
    }
}

static __inline ULONG *
DwmKawaseLevel(ULONG *Scratch, LONG Width, LONG Height, ULONG Level)
{
    ULONG Index;

    for (Index = 0; Index < Level; ++Index)
        Scratch += (SIZE_T)DwmKawaseLevelSize(Width, Index) * (SIZE_T)DwmKawaseLevelSize(Height, Index);
    return Scratch;
}

static __inline VOID
DwmKawaseBuild(const ULONG *Input, LONG Stride, const RECTL *Bounds, ULONG Strength, ULONG *Scratch)
{
    DWM_KAWASE_STEP Step = DwmKawaseStep(Strength);
    LONG Width = Bounds->right - Bounds->left, Height = Bounds->bottom - Bounds->top, Y, X;
    ULONG Level;

    for (Y = 0; Y < Height; ++Y)
    {
        for (X = 0; X < Width; ++X)
            Scratch[Y * Width + X] = Input[(Bounds->top + Y) * Stride + Bounds->left + X] & 0x00FFFFFFu;
    }
    for (Level = 1; Level <= Step.Iterations; ++Level)
    {
        DwmKawasePass(DwmKawaseLevel(Scratch, Width, Height, Level - 1), DwmKawaseLevelSize(Width, Level - 1),
                      DwmKawaseLevelSize(Height, Level - 1), DwmKawaseLevel(Scratch, Width, Height, Level),
                      DwmKawaseLevelSize(Width, Level), DwmKawaseLevelSize(Height, Level), Step.Offset, TRUE);
    }
    for (Level = Step.Iterations; Level >= 2; --Level)
    {
        DwmKawasePass(DwmKawaseLevel(Scratch, Width, Height, Level), DwmKawaseLevelSize(Width, Level),
                      DwmKawaseLevelSize(Height, Level), DwmKawaseLevel(Scratch, Width, Height, Level - 1),
                      DwmKawaseLevelSize(Width, Level - 1), DwmKawaseLevelSize(Height, Level - 1), Step.Offset,
                      FALSE);
    }
}

static __inline VOID
DwmKawaseSaturate(float *Rgb, float Saturation)
{
    float Luma = 0.2126f * Rgb[0] + 0.7152f * Rgb[1] + 0.0722f * Rgb[2];

    Rgb[0] = Saturation * Rgb[0] + (1.0f - Saturation) * Luma;
    Rgb[1] = Saturation * Rgb[1] + (1.0f - Saturation) * Luma;
    Rgb[2] = Saturation * Rgb[2] + (1.0f - Saturation) * Luma;
}

static __inline ULONG
DwmKawaseNoise(LONG X, LONG Y, ULONG Strength, LONG Scale)
{
    ULONG Hash;

    if (Strength == 0)
        return 0;
    if (Scale < 1)
        Scale = 1;
    Hash = ((ULONG)(X / Scale) & 255u) | (((ULONG)(Y / Scale) & 255u) << 8);
    Hash ^= Hash >> 7;
    Hash *= 0x9E3779B1u;
    Hash ^= Hash >> 15;
    Hash *= 0x85EBCA77u;
    Hash ^= Hash >> 13;
    return Hash % Strength;
}

static __inline ULONG
DwmKawaseBlend(ULONG Blurred, ULONG Below, ULONG Modulation)
{
    ULONG Inverse = 255u - Modulation, Result = 0;
    int Shift;

    for (Shift = 16; Shift >= 0; Shift -= 8)
    {
        ULONG Value = (((Blurred >> Shift) & 0xFFu) * Modulation + ((Below >> Shift) & 0xFFu) * Inverse + 127u) / 255u;

        Result |= Value << Shift;
    }
    return Result;
}

static __inline ULONG
DwmKawaseAddNoise(ULONG Pixel, ULONG Noise)
{
    ULONG Result = 0;
    int Shift;

    for (Shift = 16; Shift >= 0; Shift -= 8)
    {
        ULONG Value = ((Pixel >> Shift) & 0xFFu) + Noise;

        Result |= (Value > 255u ? 255u : Value) << Shift;
    }
    return Result;
}

static __inline VOID
DwmKawaseCompose(ULONG *Output, LONG Stride, const RECTL *Bounds, const RECTL *Rect, ULONG Strength,
                 const ULONG *Scratch, ULONG Alpha, ULONG Noise, ULONG Saturation, LONG NoiseScale)
{
    DWM_KAWASE_STEP Step = DwmKawaseStep(Strength);
    LONG Width = Bounds->right - Bounds->left, Height = Bounds->bottom - Bounds->top, X, Y;
    LONG Width1 = DwmKawaseLevelSize(Width, 1), Height1 = DwmKawaseLevelSize(Height, 1);
    const ULONG *Level1 = Scratch + (SIZE_T)Width * (SIZE_T)Height;
    ULONG Modulation = (Alpha * Alpha + 127u) / 255u;
    float Rgb[3];

    for (Y = Rect->top; Y < Rect->bottom; ++Y)
    {
        for (X = Rect->left; X < Rect->right; ++X)
        {
            float U = ((float)(X - Bounds->left) + 0.5f) / (float)Width;
            float V = ((float)(Y - Bounds->top) + 0.5f) / (float)Height;
            ULONG *Pixel = &Output[Y * Stride + X], Grain;

            DwmKawaseUpFilter(Level1, Width1, Height1, U, V, Step.Offset, Rgb);
            DwmKawaseSaturate(Rgb, (float)Saturation / 100.0f);
            *Pixel = Modulation >= 255u ? DwmKawasePack(Rgb) : DwmKawaseBlend(DwmKawasePack(Rgb), *Pixel, Modulation);
            Grain = DwmKawaseNoise(X, Y, Noise, NoiseScale);
            if (Modulation < 255u)
                Grain = (Grain * Modulation + 127u) / 255u;
            *Pixel = DwmKawaseAddNoise(*Pixel, Grain);
        }
    }
}
