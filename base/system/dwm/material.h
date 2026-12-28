/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared glass material tuning
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#pragma once

#include <math.h>

/* The software material uses three box passes at half resolution, whereas
 * the GPU material uses a full-resolution Gaussian. These radii are chosen
 * as a perceptual pair rather than as numerically identical kernels. */
#define DWM_MATERIAL_BLUR_RADIUS_96       6
#define DWM_GPU_MATERIAL_BLUR_RADIUS      20
#define DWM_BLUR_RADIUS_96                10

/* The divisor of the resolution a Gaussian of Radius is filtered at */
static __inline ULONG
DwmGaussianScale(ULONG Radius)
{
    return Radius >= 24 ? 4 : Radius >= 12 ? 2 : 1;
}

#define DWM_PROGRESSIVE_HALVINGS 3

/* How many times, up to Most, the source of a Gaussian of Sigma pixels is halved before it is filtered */
static __inline ULONG
DwmGaussianHalvings(double Sigma, ULONG Most)
{
    ULONG Count;

    for (Count = 0; Count < Most && Sigma > 2.0; ++Count)
        Sigma /= 2.0;
    return Count;
}

/* Halving a source and stretching the result back blur it too, by this much of the variance in source pixels */
static __inline double
DwmGaussianHalvedVariance(ULONG Halvings)
{
    double Step = (double)(1u << Halvings);

    return Halvings ? (Step * Step - 1.0) / 12.0 + Step * Step / 6.0 : 0.0;
}

/* The fifths of a progressive blur a layer shows in, counted from the side without blur */
static __inline void
DwmProgressiveLayerRows(ULONG Layer, LONG Extent, BOOL Bottom, LONG *First, LONG *End)
{
    LONG Start = (LONG)(Extent * Layer / 5), Stop = (LONG)((Extent * min(Layer + 3, 5) + 4) / 5);

    *First = Bottom ? Start : Extent - Stop;
    *End = Bottom ? Stop : Extent - Start;
}

/* Keep the dither below the point where display scaling turns it into grit. */
#define DWM_MATERIAL_SATURATION           25
#define DWM_MATERIAL_NOISE                1

/* TODO: take the glass colour and its balances from the user's colorization settings */
#define DWM_MATERIAL_GLASS_RED            20
#define DWM_MATERIAL_GLASS_GREEN          20
#define DWM_MATERIAL_GLASS_BLUE           22
#define DWM_MATERIAL_COLOR_BALANCE        62
#define DWM_MATERIAL_AFTERGLOW_BALANCE    0
#define DWM_MATERIAL_BLUR_BALANCE         38

static __inline ULONG
DwmMaterialGlassColor(ULONG BackdropKey, ULONG ColorizationKey)
{
    if (((((BackdropKey >> 16) & 0xFFu) * 77 + ((BackdropKey >> 8) & 0xFFu) * 151 + (BackdropKey & 0xFFu) * 28) >> 8) >= 128)
        return ColorizationKey & 0xFFFFFFu;
    return (DWM_MATERIAL_GLASS_RED << 16) | (DWM_MATERIAL_GLASS_GREEN << 8) | DWM_MATERIAL_GLASS_BLUE;
}

/* A material with opacity 0 leaves its tint to the compositor. Returns the colour to lay over the blurred backdrop
 * and its weight out of 255 */
static __inline ULONG
DwmMaterialTint(ULONG BackdropKey, ULONG ColorizationKey, ULONG Opacity, ULONG *Weight)
{
    if (Opacity != 0)
    {
        *Weight = Opacity > 255u ? 255u : Opacity;
        return BackdropKey & 0xFFFFFFu;
    }
    *Weight = (DWM_MATERIAL_COLOR_BALANCE * 255u + 50u) / 100u;
    return DwmMaterialGlassColor(BackdropKey, ColorizationKey);
}

/* BackdropKey and ColorizationKey are the window's material colours as 0xRRGGBB */
static __inline ULONG
DwmMaterialGlassPixel(ULONG Under, ULONG BackdropKey, ULONG ColorizationKey)
{
    ULONG Red = (Under >> 16) & 0xFFu, Green = (Under >> 8) & 0xFFu, Blue = Under & 0xFFu;
    ULONG Tint = DWM_MATERIAL_COLOR_BALANCE * 256 / 100 +
                 ((DWM_MATERIAL_AFTERGLOW_BALANCE * 256 / 100 * ((Red * 77 + Green * 151 + Blue * 28) >> 8)) >> 8);
    ULONG Glass = DwmMaterialGlassColor(BackdropKey, ColorizationKey);
    ULONG GlassRed = (Glass >> 16) & 0xFFu, GlassGreen = (Glass >> 8) & 0xFFu, GlassBlue = Glass & 0xFFu;

    Red = (Red * (DWM_MATERIAL_BLUR_BALANCE * 256 / 100) + GlassRed * Tint) >> 8;
    Green = (Green * (DWM_MATERIAL_BLUR_BALANCE * 256 / 100) + GlassGreen * Tint) >> 8;
    Blue = (Blue * (DWM_MATERIAL_BLUR_BALANCE * 256 / 100) + GlassBlue * Tint) >> 8;
    return ((Red > 255u ? 255u : Red) << 16) | ((Green > 255u ? 255u : Green) << 8) | (Blue > 255u ? 255u : Blue);
}

/* Glass is the window's DWM_BACKDROP_GLASS: a theme glass is its blurred backdrop unchanged */
static __inline ULONG
DwmWindowGlassPixel(ULONG Glass, ULONG Under, ULONG BackdropKey, ULONG ColorizationKey)
{
    return Glass != 0 ? Under : DwmMaterialGlassPixel(Under, BackdropKey, ColorizationKey);
}

/* A theme glass tints with its colorization while the window keeps painting the backdrop key */
static __inline LONG
DwmThemeGlassTint(ULONG Glass, ULONG Colorization, ULONG Key, ULONG Bit, ULONG Opacity, ULONG Weight)
{
    LONG Delta = (LONG)((Colorization >> Bit) & 0xFFu) - (LONG)((Key >> Bit) & 0xFFu);

    return Glass != 0 ? Delta * (LONG)(Opacity * Weight / 255u) / 255 : 0;
}

/* Paint alpha-blended onto a theme glass covers the glass by its alpha past the tint layer's own Opacity;
 * alpha 0 is GDI paint, weighed by its distance to the tint instead */
static __inline ULONG
DwmThemeGlassWeight(ULONG Pixel, ULONG Opacity, ULONG KeyWeight)
{
    ULONG Alpha = Pixel >> 24;

    if (Alpha == 0 || Opacity >= 255u)
        return KeyWeight;
    if (Alpha <= Opacity)
        return 255u;
    return (255u - Alpha) * 255u / (255u - Opacity);
}

/* CSS saturate() with Saturation in percent: the backdrop of a theme glass, without noise */
static __inline ULONG
DwmGlassSaturate(ULONG Pixel, ULONG Saturation)
{
    float Factor = (float)Saturation / 100.0f;
    float Red = (float)((Pixel >> 16) & 0xFFu), Green = (float)((Pixel >> 8) & 0xFFu), Blue = (float)(Pixel & 0xFFu);
    float Luma = 0.213f * Red + 0.715f * Green + 0.072f * Blue;
    float Result[3];
    ULONG Channel[3], Index;

    Result[0] = Luma + (Red - Luma) * Factor;
    Result[1] = Luma + (Green - Luma) * Factor;
    Result[2] = Luma + (Blue - Luma) * Factor;
    for (Index = 0; Index < 3; ++Index)
        Channel[Index] = Result[Index] <= 0.0f ? 0u : Result[Index] >= 255.0f ? 255u : (ULONG)(Result[Index] + 0.5f);
    return (Pixel & 0xFF000000u) | (Channel[0] << 16) | (Channel[1] << 8) | Channel[2];
}

#define DWM_MATERIAL_RIM_LIGHT             70
#define DWM_MATERIAL_RIM_REACH             4
#define DWM_MATERIAL_LENS_WIDTH            14
#define DWM_MATERIAL_LENS_BEND             12

/* Edges holds 1 for the left, top, right and bottom sides that are not on the screen border;
 * DWM_MATERIAL_RIM_SOURCE below is the same light for the shaders */
static __inline float
DwmMaterialRimLight(float X, float Y, float Width, float Height, float Radius, const float *Edges)
{
    float Left = (1.0f - Edges[0]) * 64.0f, Top = (1.0f - Edges[1]) * 64.0f;
    float SizeX = Width + Left + (1.0f - Edges[2]) * 64.0f, SizeY = Height + Top + (1.0f - Edges[3]) * 64.0f;
    float Px = X + Left - SizeX * 0.5f, Py = Y + Top - SizeY * 0.5f;
    float Qx = fabsf(Px) - (SizeX * 0.5f - Radius), Qy = fabsf(Py) - (SizeY * 0.5f - Radius);
    float Ox = Qx > 0.0f ? Qx : 0.0f, Oy = Qy > 0.0f ? Qy : 0.0f, Deepest = Qx > Qy ? Qx : Qy;
    float Distance = sqrtf(Ox * Ox + Oy * Oy) + (Deepest < 0.0f ? Deepest : 0.0f) - Radius;
    float Facing = (1.0f - X / Width - Y / Height), Strength = fabsf(Facing);
    float Inside, Line, Feather;

    if (Distance >= 0.5f || Distance <= -(float)DWM_MATERIAL_RIM_REACH)
        return 0.0f;
    Strength = (0.12f + 0.88f * Strength * sqrtf(Strength)) * (Facing < 0.0f ? 0.7f : 1.0f);
    Inside = 0.5f - Distance < 1.0f ? 0.5f - Distance : 1.0f;
    Line = Inside - (-0.5f - Distance < 0.0f ? 0.0f : -0.5f - Distance < 1.0f ? -0.5f - Distance : 1.0f);
    Feather = 1.0f + Distance / DWM_MATERIAL_RIM_REACH;
    return DWM_MATERIAL_RIM_LIGHT * Strength * (0.8f * Line + 0.25f * Inside * Feather * Feather);
}

#define DWM_MATERIAL_TEXT2(Value)         #Value
#define DWM_MATERIAL_TEXT(Value)          DWM_MATERIAL_TEXT2(Value)
#define DWM_MATERIAL_GLASS_EXPRESSION(Vector, Key, Colorization) \
    "base*(" DWM_MATERIAL_TEXT(DWM_MATERIAL_BLUR_BALANCE) ".0/100.0)+(dot(" Key "," Vector "(77.0,151.0,28.0)/256.0)>=128.0/255.0 ? " \
    Colorization " : " Vector "(" \
    DWM_MATERIAL_TEXT(DWM_MATERIAL_GLASS_RED) ".0," \
    DWM_MATERIAL_TEXT(DWM_MATERIAL_GLASS_GREEN) ".0," \
    DWM_MATERIAL_TEXT(DWM_MATERIAL_GLASS_BLUE) ".0)/255.0)*((" \
    DWM_MATERIAL_TEXT(DWM_MATERIAL_COLOR_BALANCE) ".0+" \
    DWM_MATERIAL_TEXT(DWM_MATERIAL_AFTERGLOW_BALANCE) ".0*luma)/100.0)"
#define DWM_MATERIAL_RIM_SOURCE(Vector, Vector4, Size, Radius, Enabled, Edges) \
    "  if (" Enabled ") {\n" \
    "    " Vector4 " rimE=" Edges ";\n" \
    "    " Vector " rimLo=(1.0-rimE.xy)*64.0;\n" \
    "    " Vector " rimSize=" Size "+rimLo+(1.0-rimE.zw)*64.0;\n" \
    "    " Vector " rimP=p+rimLo-rimSize*0.5;\n" \
    "    " Vector " rimQ=abs(rimP)-(rimSize*0.5-" Radius ");\n" \
    "    " Vector " rimO=max(rimQ,0.0);\n" \
    "    float rimD=length(rimO)+min(max(rimQ.x,rimQ.y),0.0)-" Radius ";\n" \
    "    " Vector " rimN=rimQ.x>rimQ.y ? " Vector "(1.0,0.0) : " Vector "(0.0,1.0);\n" \
    "    if (rimQ.x>0.0 && rimQ.y>0.0) rimN=rimO/length(rimO);\n" \
    "    rimN*=sign(rimP);\n" \
    "    float rimF=1.0-p.x/" Size ".x-p.y/" Size ".y;\n" \
    "    float rimS=(0.12+0.88*abs(rimF)*sqrt(abs(rimF)))*(rimF<0.0 ? 0.7 : 1.0);\n" \
    "    float rimIn=clamp(0.5-rimD,0.0,1.0);\n" \
    "    float rimH=clamp(1.0+rimD/" DWM_MATERIAL_TEXT(DWM_MATERIAL_RIM_REACH) ".0,0.0,1.0);\n" \
    "    rim=" DWM_MATERIAL_TEXT(DWM_MATERIAL_RIM_LIGHT) ".0/255.0*rimS*(0.8*(rimIn-clamp(-0.5-rimD,0.0,1.0))+0.25*rimIn*rimH*rimH);\n" \
    "    float rimL=1.0-clamp(-rimD/" DWM_MATERIAL_TEXT(DWM_MATERIAL_LENS_WIDTH) ".0,0.0,1.0);\n" \
    "    rimBend=-rimN*" DWM_MATERIAL_TEXT(DWM_MATERIAL_LENS_BEND) ".0*(1.0-sqrt(1.0-rimL*rimL))*rimIn;\n" \
    "  }\n"
