/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Modular window backdrop pipeline (Source -> Effect -> Mask + Policy)
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#pragma once

#include <windows.h>
#include <libernt/dwmframe.h>
#include "material.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum _DWM_BACKDROP_POLICY
{
    DwmBackdropPolicyDisabled = 0,
    DwmBackdropPolicySolidFallback,
    DwmBackdropPolicyFullBlur
} DWM_BACKDROP_POLICY;

typedef enum _DWM_BACKDROP_SOURCE_KIND
{
    DwmBackdropSourceNone = 0,
    DwmBackdropSourceWallpaper,
    DwmBackdropSourceLowerScene,
    DwmBackdropSourceCustomCapture
} DWM_BACKDROP_SOURCE_KIND;

typedef enum _DWM_BACKDROP_EFFECT_KIND
{
    DwmBackdropEffectNone = 0,
    DwmBackdropEffectSolidFallback,
    DwmBackdropEffectMica,
    DwmBackdropEffectMicaAlt,
    DwmBackdropEffectGaussianAcrylic,
    DwmBackdropEffectBlurBehind,
    DwmBackdropEffectCustomShader
} DWM_BACKDROP_EFFECT_KIND;

typedef enum _DWM_BACKDROP_MASK_KIND
{
    DwmBackdropMaskWindow = 0,
    DwmBackdropMaskNonClient,
    DwmBackdropMaskBlurRects
} DWM_BACKDROP_MASK_KIND;

typedef struct _DWM_BACKDROP_PLAN
{
    DWM_BACKDROP_POLICY Policy;
    DWM_BACKDROP_SOURCE_KIND Source;
    DWM_BACKDROP_EFFECT_KIND Effect;
    DWM_BACKDROP_MASK_KIND Mask;
    ULONG BlurRadius;
    ULONG Filter;
} DWM_BACKDROP_PLAN;

/* A plan's Filter is its Gaussian radius, with one of these for another kernel or edge. */
#define DWM_BACKDROP_FILTER_RADIUS      0x000000FFu
#define DWM_BACKDROP_FILTER_MIRROR      0x00000100u
#define DWM_BACKDROP_FILTER_KAWASE      0x00000200u
#define DWM_BACKDROP_FILTER_PROGRESSIVE 0x00000400u

/* Reserved extension slot for future private LiberNT custom backdrop APIs
 * (acquiring per-window backdrop SRV or binding a custom pixel shader at
 * register(b1) / t4+ / s2+ without restructuring the compositor loop). */
typedef struct _DWM_BACKDROP_CUSTOM_SLOT
{
    ULONGLONG WindowHandle;
    PVOID CustomPixelShader;
    PVOID CustomConstantBuffer;
    PVOID ExportedBackdropSrv;
    ULONG Flags;
} DWM_BACKDROP_CUSTOM_SLOT;

extern ULONG_PTR DwmBackdropBlurScale;

/* Track C legacy shell panels (e.g. Explorer floating tray) use full-window
 * BackdropGlass until Shell moves to DirectComposition; never used for NC frames. */
static inline BOOL
DwmBackdropIsShellWindowGlass(const DWM_WIN *Window)
{
    return Window->BackdropGlass != 0 &&
           Window->BackdropRegion == DWM_BACKDROP_REGION_WINDOW &&
           Window->BackdropType >= DWM_BACKDROP_MAIN &&
           Window->BackdropType <= DWM_BACKDROP_TABBED;
}

static inline BOOL
DwmBackdropWindowBlends(const DWM_WIN *Window)
{
    return Window->BaseUpdateId == 0 ||
           (Window->ChromeFlags & (DWM_CHROME_NO_REDIRECTION | DWM_CHROME_DWM_CAPTION)) != 0 ||
           DwmBackdropIsShellWindowGlass(Window) ||
           (Window->LayerFlags & (DWM_WINDOW_FRAME_ALPHA | DWM_WINDOW_PREMULTIPLIED_ALPHA | DWM_LWA_COLORKEY)) != 0 ||
           (Window->BlurFlags & DWM_BLUR_ENABLE) != 0;
}

static inline BOOL
DwmBackdropIsKeyMaterial(const DWM_WIN *Window)
{
    return Window->BackdropType == DWM_BACKDROP_TRANSIENT &&
           Window->BackdropRegion == DWM_BACKDROP_REGION_WINDOW &&
           Window->BackdropGlass == 0 && Window->BackdropOpacity < 255 &&
           !(Window->BlurFlags & DWM_BLUR_DISABLE_FILTER) &&
           !DwmBackdropWindowBlends(Window);
}

static inline BOOL
DwmBackdropWindowExposesBackdrop(const DWM_WIN *Window)
{
    if (Window == NULL || Window->cx <= 0 || Window->cy <= 0)
        return FALSE;
    if ((Window->LayerFlags & DWM_LWA_ALPHA) && Window->Alpha == 0)
        return FALSE;
    return DwmBackdropWindowBlends(Window) || DwmBackdropIsKeyMaterial(Window);
}

static inline void
DwmBackdropPlanGlass(const DWM_WIN *Window, DWM_BACKDROP_PLAN *Plan)
{
    Plan->BlurRadius = min(max(DwmScaleBlur(DWM_BACKDROP_GLASS_BLUR(Window->BackdropGlass), DwmBackdropBlurScale), 1u),
                           64u);
    Plan->Filter = Plan->BlurRadius;
    if (Window->BlurFlags & DWM_BLUR_INSIDE_WINDOW)
        Plan->Filter |= DWM_BACKDROP_FILTER_MIRROR;
}

static inline void
DwmBackdropEvaluatePlan(const DWM_WIN *Window, ULONG ExplicitBlurRadius, DWM_BACKDROP_PLAN *Plan)
{
    BOOL HasBlurBehind;
    BOOL HasMaterial;
    BOOL FilterDisabled;
    BOOL Active;

    ZeroMemory(Plan, sizeof(*Plan));
    if (!DwmBackdropWindowExposesBackdrop(Window))
        return;

    HasBlurBehind = (Window->BlurFlags & DWM_BLUR_ENABLE) &&
                    ((Window->BlurFlags & DWM_BLUR_REGION_ENTIRE_WINDOW) ||
                     Window->BlurRectCount != 0);
    HasMaterial = Window->BackdropType >= DWM_BACKDROP_MAIN &&
                  Window->BackdropType <= DWM_BACKDROP_TABBED &&
                  Window->BackdropRegion != 0;

    if (!HasBlurBehind && !HasMaterial)
        return;

    FilterDisabled = (Window->BlurFlags & DWM_BLUR_DISABLE_FILTER) != 0;
    Active = (Window->LayerFlags & DWM_WINDOW_ACTIVE) != 0;

    if (HasBlurBehind && !HasMaterial)
    {
        if (FilterDisabled || ExplicitBlurRadius == 0)
            return;
        Plan->Policy = DwmBackdropPolicyFullBlur;
        Plan->Source = DwmBackdropSourceLowerScene;
        Plan->Effect = DwmBackdropEffectBlurBehind;
        Plan->Mask = DwmBackdropMaskBlurRects;
        Plan->BlurRadius = ExplicitBlurRadius < 64u ? ExplicitBlurRadius : 64u;
        Plan->Filter = Plan->BlurRadius;
        if (Window->BackdropGlass != 0)
            DwmBackdropPlanGlass(Window, Plan);
        else if (Window->BlurFlags & (DWM_BLUR_PROGRESSIVE | DWM_BLUR_BACKGROUND_EFFECT))
        {
            Plan->BlurRadius = 1;
            Plan->Filter = (Window->BlurFlags & DWM_BLUR_PROGRESSIVE) ? DWM_BACKDROP_FILTER_PROGRESSIVE :
                                                                       DWM_BACKDROP_FILTER_KAWASE;
        }
        return;
    }

    Plan->Mask = Window->BackdropRegion == DWM_BACKDROP_REGION_WINDOW ?
                 DwmBackdropMaskWindow : DwmBackdropMaskNonClient;

    if (FilterDisabled ||
        (Window->CaptionColor != DWM_COLOR_DEFAULT &&
         Window->BackdropRegion == DWM_BACKDROP_REGION_NONCLIENT))
    {
        Plan->Policy = DwmBackdropPolicySolidFallback;
        Plan->Source = DwmBackdropSourceNone;
        Plan->Effect = DwmBackdropEffectSolidFallback;
        return;
    }

    if (Window->BackdropGlass != 0)
    {
        if (DWM_BACKDROP_GLASS_BLUR(Window->BackdropGlass) == 0 &&
            DWM_BACKDROP_GLASS_SATURATION(Window->BackdropGlass) == 100)
        {
            ZeroMemory(Plan, sizeof(*Plan));
            return;
        }
        Plan->Policy = DwmBackdropPolicyFullBlur;
        Plan->Source = DwmBackdropSourceLowerScene;
        Plan->Effect = DwmBackdropEffectGaussianAcrylic;
        DwmBackdropPlanGlass(Window, Plan);
        return;
    }

    if (Window->BackdropType == DWM_BACKDROP_MAIN ||
        Window->BackdropType == DWM_BACKDROP_TABBED)
    {
        if (!Active)
        {
            Plan->Policy = DwmBackdropPolicySolidFallback;
            Plan->Source = DwmBackdropSourceNone;
            Plan->Effect = DwmBackdropEffectSolidFallback;
            return;
        }
        Plan->Policy = DwmBackdropPolicyFullBlur;
        Plan->Source = DwmBackdropSourceWallpaper;
        Plan->Effect = Window->BackdropType == DWM_BACKDROP_TABBED ?
                       DwmBackdropEffectMicaAlt : DwmBackdropEffectMica;
        return;
    }

    Plan->Policy = DwmBackdropPolicyFullBlur;
    Plan->Source = DwmBackdropSourceLowerScene;
    Plan->Effect = DwmBackdropEffectGaussianAcrylic;
    Plan->BlurRadius = max(DwmScaleBlur(DWM_GPU_MATERIAL_BLUR_RADIUS, DwmBackdropBlurScale), 1u);
    Plan->Filter = Plan->BlurRadius;
}

static inline BOOL
DwmBackdropPlanNeedsLowerSceneCapture(const DWM_WIN *Window, ULONG ExplicitBlurRadius, ULONG *OutRadius)
{
    DWM_BACKDROP_PLAN Plan;

    DwmBackdropEvaluatePlan(Window, ExplicitBlurRadius, &Plan);
    if (Plan.Policy == DwmBackdropPolicyFullBlur &&
        Plan.Source == DwmBackdropSourceLowerScene &&
        Plan.BlurRadius != 0)
    {
        if (OutRadius != NULL)
            *OutRadius = Plan.BlurRadius;
        return TRUE;
    }
    if (OutRadius != NULL)
        *OutRadius = 0;
    return FALSE;
}

void DwmBackdropResetResources(void);
void DwmBackdropNotifyWallpaperUpdated(ULONG DesktopColor);
BOOL DwmBackdropCaptureWindow(const DWM_WIN *Window, const RECTL *BlurRects,
                              LONG OriginX, LONG OriginY, ULONG ExplicitBlurRadius);
BOOL DwmBackdropRenderWindow(const DWM_WIN *Window, const RECTL *BlurRects,
                             LONG OriginX, LONG OriginY, ULONG ExplicitBlurRadius);

#ifdef __cplusplus
}
#endif
