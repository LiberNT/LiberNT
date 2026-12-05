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
#define DWM_MATERIAL_GLASS_EXPRESSION(Vector) \
    "base*(" DWM_MATERIAL_TEXT(DWM_MATERIAL_BLUR_BALANCE) ".0/100.0)+" Vector "(" \
    DWM_MATERIAL_TEXT(DWM_MATERIAL_GLASS_RED) ".0," \
    DWM_MATERIAL_TEXT(DWM_MATERIAL_GLASS_GREEN) ".0," \
    DWM_MATERIAL_TEXT(DWM_MATERIAL_GLASS_BLUE) ".0)/255.0*((" \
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
