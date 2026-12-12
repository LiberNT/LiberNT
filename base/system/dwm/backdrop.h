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
} DWM_BACKDROP_PLAN;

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

static inline COLORREF
DwmBackdropMaterialTint(const DWM_WIN *Window)
{
    return ((Window->LayerFlags & DWM_WINDOW_AERO_GLASS) &&
            Window->BackdropRegion == DWM_BACKDROP_REGION_NONCLIENT) ?
           Window->BackdropColorization : Window->BackdropColor;
}

static inline COLORREF
DwmBackdropSecondKey(const DWM_WIN *Window)
{
    return Window->BackdropRegion == DWM_BACKDROP_REGION_NONCLIENT ?
           Window->BackdropColor : Window->BackdropColorization;
}

static inline ULONG
DwmGpuMaterialBlurRadius(const DWM_WIN *Window)
{
    if (Window->BlurFlags & DWM_BLUR_DISABLE_FILTER)
        return 0;
    return (Window->LayerFlags & DWM_WINDOW_AERO_GLASS) ? 12u : DWM_GPU_MATERIAL_BLUR_RADIUS;
}

static inline BOOL
DwmBackdropWindowExposesBackdrop(const DWM_WIN *Window)
{
    if (Window == NULL || Window->cx <= 0 || Window->cy <= 0)
        return FALSE;
    if ((Window->LayerFlags & DWM_LWA_ALPHA) && Window->Alpha == 0)
        return FALSE;
    if (Window->BaseUpdateId == 0 || (Window->ChromeFlags & DWM_CHROME_NO_REDIRECTION))
        return TRUE;
    if (Window->LayerFlags & (DWM_WINDOW_FRAME_ALPHA | DWM_WINDOW_PREMULTIPLIED_ALPHA | DWM_LWA_COLORKEY | DWM_WINDOW_AERO_GLASS))
        return TRUE;
    if (Window->BlurFlags & DWM_BLUR_ENABLE)
        return TRUE;
    return FALSE;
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
    Plan->BlurRadius = DwmGpuMaterialBlurRadius(Window);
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
