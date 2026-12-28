/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Upsampling and finishing of the half-resolution software blur
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <libernt/dwmframe.h>
#include "material.h"

static __inline ULONG
DwmMaterialFinish(ULONG Pixel, LONG x, LONG y, const BYTE *NoiseTile)
{
    LONG Red = (LONG)((Pixel >> 16) & 0xffu);
    LONG Green = (LONG)((Pixel >> 8) & 0xffu);
    LONG Blue = (LONG)(Pixel & 0xffu);
    LONG Luma = (Red * 77 + Green * 151 + Blue * 28) >> 8;
    LONG Noise = (LONG)NoiseTile[((y & 63) << 6) | (x & 63)] -
                 DWM_MATERIAL_NOISE;


    Red = Luma + (Red - Luma) * (100 + DWM_MATERIAL_SATURATION) / 100 + Noise;
    Green = Luma + (Green - Luma) * (100 + DWM_MATERIAL_SATURATION) / 100 + Noise;
    Blue = Luma + (Blue - Luma) * (100 + DWM_MATERIAL_SATURATION) / 100 + Noise;
    if (Red < 0) Red = 0; else if (Red > 255) Red = 255;
    if (Green < 0) Green = 0; else if (Green > 255) Green = 255;
    if (Blue < 0) Blue = 0; else if (Blue > 255) Blue = 255;
    return 0xff000000u | ((ULONG)Red << 16) | ((ULONG)Green << 8) | (ULONG)Blue;
}

/* A channel-minus-luma difference is in [-255,255]. In that domain this
 * 16-bit reciprocal gives exactly the scalar /100, including truncation
 * toward zero, while keeping the multiply in 32-bit SIMD lanes. */
static __inline LONG
DwmSaturateDelta(LONG Delta)
{
    const ULONG Factor = (65536u * (100u + DWM_MATERIAL_SATURATION) + 99u) / 100u;
    ULONG Magnitude = Delta < 0 ? (ULONG)-Delta : (ULONG)Delta;
    LONG Value = (LONG)((Magnitude * Factor) >> 16);
    return Delta < 0 ? -Value : Value;
}

static __inline void
DwmMaterialFinishRow(ULONG * __restrict Row, LONG Left, LONG Right, LONG y, const BYTE *NoiseTile)
{
    while (Left < Right)
    {
        LONG Count = 64 - (Left & 63), i;
        const BYTE * __restrict Noise = NoiseTile + ((y & 63) << 6) + (Left & 63);
        ULONG * __restrict Out = Row + Left;
        if (Count > Right - Left) Count = Right - Left;
        /* Contiguous noise loads let the compiler process several pixels
         * together, without a wraparound lookup in each SIMD lane. */
        for (i = 0; i < Count; ++i)
        {
            ULONG Pixel = Out[i];
            LONG Red = (Pixel >> 16) & 255, Green = (Pixel >> 8) & 255;
            LONG Blue = Pixel & 255;
            LONG Luma = (Red * 77 + Green * 151 + Blue * 28) >> 8;
            LONG Grain = (LONG)Noise[i] - DWM_MATERIAL_NOISE;
            Red = Luma + DwmSaturateDelta(Red - Luma) + Grain;
            Green = Luma + DwmSaturateDelta(Green - Luma) + Grain;
            Blue = Luma + DwmSaturateDelta(Blue - Luma) + Grain;
            if (Red < 0) Red = 0; else if (Red > 255) Red = 255;
            if (Green < 0) Green = 0; else if (Green > 255) Green = 255;
            if (Blue < 0) Blue = 0; else if (Blue > 255) Blue = 255;
            Out[i] = 0xff000000u | ((ULONG)Red << 16) | ((ULONG)Green << 8) | (ULONG)Blue;
        }
        Left += Count;
    }
}

static __inline void
DwmGlassSaturateRow(ULONG *Row, LONG Left, LONG Right, ULONG Saturation)
{
    LONG x;

    for (x = Left; x < Right; ++x)
        Row[x] = DwmGlassSaturate(Row[x], Saturation);
}

/* Glass is the window's DWM_BACKDROP_GLASS: 0 finishes with the material saturation and noise */
static __inline void
DwmBlurUpsample(const ULONG *Half, LONG HalfWidth, LONG HalfHeight,
                ULONG *Composition, LONG Width,
                LONG Left, LONG Top, LONG Right, LONG Bottom, ULONG Alpha, const BYTE *NoiseTile,
                ULONG Glass)
{
    LONG x, y;

    for (y = Top; y < Bottom; ++y)
    {
        LONG qy = 2 * y - 1;
        LONG hy0 = qy >> 2, fy = qy & 3, hy1;
        const ULONG *Row0, *Row1;
        ULONG *Out = Composition + (SIZE_T)y * Width;

        if (hy0 < 0) hy0 = 0;
        if (hy0 > HalfHeight - 1) hy0 = HalfHeight - 1;
        hy1 = (hy0 + 1 < HalfHeight) ? hy0 + 1 : hy0;
        Row0 = Half + (SIZE_T)hy0 * HalfWidth;
        Row1 = Half + (SIZE_T)hy1 * HalfWidth;
        for (x = Left; x < Right; ++x)
        {
            /* Adjacent interior pixels share the same four samples. Keep
             * the unrounded vertical sums until the final /16, so both
             * outputs are identical to the original bilinear weights. */
            if (Alpha == 255 && x > 0 && (x & 1) && x + 1 < Right &&
                x / 2 + 1 < HalfWidth)
            {
                LONG hx = x / 2;
                ULONG p00 = Row0[hx], p10 = Row0[hx + 1];
                ULONG p01 = Row1[hx], p11 = Row1[hx + 1];
                ULONG rb0 = (p00 & 0xff00ffu) * (4 - fy) + (p01 & 0xff00ffu) * fy;
                ULONG rb1 = (p10 & 0xff00ffu) * (4 - fy) + (p11 & 0xff00ffu) * fy;
                ULONG g0 = (p00 & 0xff00u) * (4 - fy) + (p01 & 0xff00u) * fy;
                ULONG g1 = (p10 & 0xff00u) * (4 - fy) + (p11 & 0xff00u) * fy;
                ULONG First = (((rb0 * 3 + rb1) >> 4) & 0xff00ffu) |
                              (((g0 * 3 + g1) >> 4) & 0xff00u);
                ULONG Second = (((rb0 + rb1 * 3) >> 4) & 0xff00ffu) |
                               (((g0 + g1 * 3) >> 4) & 0xff00u);
                Out[x] = First;
                Out[x + 1] = Second;
                ++x;
                continue;
            }
            LONG qx = 2 * x - 1;
            LONG hx0 = qx >> 2, fx = qx & 3, hx1;
            ULONG w00, w10, w01, w11, p00, p10, p01, p11, rb, g, Blurred;

            if (hx0 < 0) hx0 = 0;
            if (hx0 > HalfWidth - 1) hx0 = HalfWidth - 1;
            hx1 = (hx0 + 1 < HalfWidth) ? hx0 + 1 : hx0;
            w11 = (ULONG)(fx * fy);
            w10 = (ULONG)(fx * (4 - fy));
            w01 = (ULONG)((4 - fx) * fy);
            w00 = 16u - w11 - w10 - w01;
            p00 = Row0[hx0]; p10 = Row0[hx1]; p01 = Row1[hx0]; p11 = Row1[hx1];
            rb = (p00 & 0xff00ffu) * w00 + (p10 & 0xff00ffu) * w10 +
                 (p01 & 0xff00ffu) * w01 + (p11 & 0xff00ffu) * w11;
            g = (p00 & 0xff00u) * w00 + (p10 & 0xff00u) * w10 +
                (p01 & 0xff00u) * w01 + (p11 & 0xff00u) * w11;
            Blurred = ((rb >> 4) & 0xff00ffu) | ((g >> 4) & 0xff00u);
            if (Alpha < 255)
            {
                ULONG Base = Out[x];
                ULONG Inverse = 255u - Alpha;

                Blurred = Glass != 0 ? DwmGlassSaturate(Blurred, DWM_BACKDROP_GLASS_SATURATION(Glass)) :
                                       DwmMaterialFinish(Blurred, x, y, NoiseTile);
                Blurred =
                    0xff000000u |
                    ((((Blurred >> 16) & 0xffu) * Alpha +
                      ((Base >> 16) & 0xffu) * Inverse) / 255u << 16) |
                    ((((Blurred >> 8) & 0xffu) * Alpha +
                      ((Base >> 8) & 0xffu) * Inverse) / 255u << 8) |
                    (((Blurred & 0xffu) * Alpha +
                      (Base & 0xffu) * Inverse) / 255u);
            }
            Out[x] = Blurred;
        }
        if (Alpha == 255 && Glass != 0)
            DwmGlassSaturateRow(Out, Left, Right, DWM_BACKDROP_GLASS_SATURATION(Glass));
        else if (Alpha == 255)
            DwmMaterialFinishRow(Out, Left, Right, y, NoiseTile);
    }
}
