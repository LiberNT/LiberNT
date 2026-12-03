/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Modular window backdrop pipeline (Source -> Effect -> Mask + Policy)
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#include <windows.h>
#include <d3d11.h>
#include <math.h>
#include <string.h>

#ifndef min
#define min(a, b) (((a) < (b)) ? (a) : (b))
#endif
#ifndef max
#define max(a, b) (((a) > (b)) ? (a) : (b))
#endif

#include "backdrop.h"
#include "gpud3d_internal.h"
#include "gpugeometry.h"
#include "gpublurdamage.h"
#include "material.h"
#include "settings.h"

extern "C" {
#include "framebuttons.h"
}

namespace
{
struct BackdropCacheState
{
    DwmGpuTexture WallpaperHoriz;
    DwmGpuTexture WallpaperBlurred;
    DwmGpuTexture SolidWallpaper;
    ULONG WallpaperGen;
    ULONG BuiltGen;
    ULONG DesktopColor;
    DwmGpuBlurResult PendingCapture;
    ULONG PendingSurfaceId;
    BOOL PendingValid;
};

BackdropCacheState g_Backdrop;

static void
SetRectConstants(DwmGpuConstants &Data, LONGLONG Left, LONGLONG Top,
                 LONGLONG Right, LONGLONG Bottom)
{
    Data.Rectangle[0] = (FLOAT)Left;
    Data.Rectangle[1] = (FLOAT)Top;
    Data.Rectangle[2] = (FLOAT)Right;
    Data.Rectangle[3] = (FLOAT)Bottom;
}

static void
SetBrushColor(FLOAT *Dst, COLORREF Color, FLOAT Alpha)
{
    Dst[0] = GetRValue(Color) / 255.0f;
    Dst[1] = GetGValue(Color) / 255.0f;
    Dst[2] = GetBValue(Color) / 255.0f;
    Dst[3] = Alpha;
}

static BOOL
IsBackdropDark(const DWM_WIN *Window)
{
    if (Window->LayerFlags & DWM_WINDOW_DARK)
        return TRUE;
    if (Window->BackdropColor != 0)
    {
        ULONG Luma = (ULONG)GetRValue(Window->BackdropColor) * 299u +
                     (ULONG)GetGValue(Window->BackdropColor) * 587u +
                     (ULONG)GetBValue(Window->BackdropColor) * 114u;
        return Luma < 128000u;
    }
    return FALSE;
}

static void
InitBackdropConstants(DwmGpuConstants &Data, LONGLONG Left, LONGLONG Top,
                      LONG Width, LONG Height, FLOAT WinAlpha, FLOAT CornerRadius)
{
    FLOAT HalfW = (FLOAT)Width * 0.5f;
    FLOAT HalfH = (FLOAT)Height * 0.5f;

    SetRectConstants(Data, Left, Top, Left + Width, Top + Height);
    Data.ClientRect[0] = (FLOAT)Left + HalfW;
    Data.ClientRect[1] = (FLOAT)Top + HalfH;
    Data.ClientRect[2] = max(HalfW - CornerRadius, 0.0f);
    Data.ClientRect[3] = max(HalfH - CornerRadius, 0.0f);
    Data.SourceSize[0] = (FLOAT)Width;
    Data.SourceSize[1] = (FLOAT)Height;
    Data.SourceSize[2] = WinAlpha;
    Data.SourceSize[3] = CornerRadius;
    Data.Extra[1] = 1.0f;
    Data.Extra[2] = 0.0f;
    Data.Extra[3] = 1.0f;
}

static COLORREF
ResolveSolidFallbackColor(const DWM_WIN *Window)
{
    BOOL Active = (Window->LayerFlags & DWM_WINDOW_ACTIVE) != 0;
    BOOL Dark = IsBackdropDark(Window);

    if (Window->CaptionColor != DWM_COLOR_DEFAULT &&
        Window->BackdropRegion == DWM_BACKDROP_REGION_NONCLIENT)
    {
        return (COLORREF)Window->CaptionColor;
    }

    if (Window->BackdropType == DWM_BACKDROP_TABBED)
    {
        if (Dark)
            return Active ? RGB(28, 28, 28) : RGB(38, 38, 38);
        return Active ? RGB(224, 229, 236) : RGB(238, 240, 244);
    }
    if (Window->BackdropType == DWM_BACKDROP_MAIN)
    {
        if (Dark)
            return Active ? RGB(32, 32, 32) : RGB(42, 42, 42);
        return Active ? RGB(243, 243, 243) : RGB(249, 249, 249);
    }
    if (!Active && Window->BackdropColorization != 0)
        return (COLORREF)Window->BackdropColorization;
    if (Window->BackdropColor != 0)
        return (COLORREF)Window->BackdropColor;
    return Dark ? RGB(40, 40, 40) : RGB(243, 243, 243);
}

static BOOL
EnsureWallpaperBlurReady(void)
{
    LONG CanvasW = DwmGpuInternalCanvasWidth();
    LONG CanvasH = DwmGpuInternalCanvasHeight();
    const DwmGpuTexture *Wallpaper = DwmGpuInternalWallpaper();

    if (CanvasW <= 0 || CanvasH <= 0)
        return FALSE;

    if (g_Backdrop.WallpaperBlurred.View != NULL &&
        g_Backdrop.BuiltGen == g_Backdrop.WallpaperGen &&
        g_Backdrop.BuiltGen != 0)
    {
        return TRUE;
    }

    if (Wallpaper == NULL || Wallpaper->View == NULL)
    {
        BYTE Pixel[4] = {
            GetBValue(g_Backdrop.DesktopColor),
            GetGValue(g_Backdrop.DesktopColor),
            GetRValue(g_Backdrop.DesktopColor),
            255
        };
        if (!DwmGpuInternalCreateTexture(g_Backdrop.SolidWallpaper, 1, 1, FALSE, Pixel, 4))
            return FALSE;
        Wallpaper = &g_Backdrop.SolidWallpaper;
    }

    LONG BlurW = max(1L, (CanvasW + 3) / 4);
    LONG BlurH = max(1L, (CanvasH + 3) / 4);
    if (!DwmGpuInternalEnsureTexture(g_Backdrop.WallpaperHoriz, BlurW, BlurH, TRUE) ||
        !DwmGpuInternalEnsureTexture(g_Backdrop.WallpaperBlurred, BlurW, BlurH, TRUE))
    {
        return FALSE;
    }

    RECT Clip = {0, 0, BlurW, BlurH};
    DwmGpuConstants Data = {};
    SetRectConstants(Data, 0, 0, BlurW, BlurH);
    DwmGpuInternalBuildWeights(24, Data);
    DwmGpuInternalSetSampleExtent(Data, *Wallpaper, Wallpaper->Width, Wallpaper->Height);
    Data.Filter[0] = Data.SampleExtent[0] / (FLOAT)BlurW;
    if (!DwmGpuInternalDraw(g_Backdrop.WallpaperHoriz, DwmShaderFilter, Clip, Data, Wallpaper->View))
        return FALSE;

    DwmGpuInternalSetSampleExtent(Data, g_Backdrop.WallpaperHoriz, BlurW, BlurH);
    Data.Filter[0] = 0.0f;
    Data.Filter[1] = Data.SampleExtent[1] / (FLOAT)BlurH;
    if (!DwmGpuInternalDraw(g_Backdrop.WallpaperBlurred, DwmShaderFilter, Clip, Data,
                            g_Backdrop.WallpaperHoriz.View))
    {
        return FALSE;
    }

    /* Second wide pass at quarter-resolution yields an ultra-smooth ~128px Mica diffusion. */
    DwmGpuInternalSetSampleExtent(Data, g_Backdrop.WallpaperBlurred, BlurW, BlurH);
    Data.Filter[0] = Data.SampleExtent[0] / (FLOAT)BlurW;
    Data.Filter[1] = 0.0f;
    if (DwmGpuInternalDraw(g_Backdrop.WallpaperHoriz, DwmShaderFilter, Clip, Data,
                           g_Backdrop.WallpaperBlurred.View))
    {
        DwmGpuInternalSetSampleExtent(Data, g_Backdrop.WallpaperHoriz, BlurW, BlurH);
        Data.Filter[0] = 0.0f;
        Data.Filter[1] = Data.SampleExtent[1] / (FLOAT)BlurH;
        DwmGpuInternalDraw(g_Backdrop.WallpaperBlurred, DwmShaderFilter, Clip, Data,
                           g_Backdrop.WallpaperHoriz.View);
    }

    if (g_Backdrop.WallpaperGen == 0)
        g_Backdrop.WallpaperGen = 1;
    g_Backdrop.BuiltGen = g_Backdrop.WallpaperGen;
    return TRUE;
}

static BOOL
WindowBlurRectToScreen(const DWM_WIN *Window, const RECTL *Region,
                       LONG OriginX, LONG OriginY, RECT *OutRect)
{
    DWM_GPU_WINDOW_GEOMETRY Geometry;
    LONG CanvasW = DwmGpuInternalCanvasWidth();
    LONG CanvasH = DwmGpuInternalCanvasHeight();

    if (!DwmGpuWindowGeometry(Window, OriginX, OriginY, &Geometry))
        return FALSE;
    return DwmGpuDamageBounds(OutRect, CanvasW, CanvasH,
        Geometry.Left + DwmGpuScaleWindowEdge(max(Region->left, 0), Window->cx, Geometry.Width),
        Geometry.Top + DwmGpuScaleWindowEdge(max(Region->top, 0), Window->cy, Geometry.Height),
        Geometry.Left + DwmGpuScaleWindowEdge(min(Region->right, Window->cx), Window->cx, Geometry.Width),
        Geometry.Top + DwmGpuScaleWindowEdge(min(Region->bottom, Window->cy), Window->cy, Geometry.Height));
}

static void
MaterialBounds(const DWM_WIN *Window, const DWM_GPU_WINDOW_GEOMETRY *Geometry,
               LONG *Left, LONG *Top, LONG *Right, LONG *Bottom)
{
    LONG BorderL = max(Window->ResizeBorderLeft, 0L);
    LONG BorderR = max(Window->ResizeBorderRight, 0L);
    LONG BorderB = max(Window->ResizeBorderBottom, 0L);

    if (Window->LayerFlags & DWM_WINDOW_AERO_GLASS)
        BorderL = BorderR = BorderB = 0;
    if (DwmGpuAnimationScales(Window))
    {
        BorderL = (LONG)DwmGpuScaleWindowEdge(BorderL, Window->cx, Geometry->Width);
        BorderR = (LONG)(Geometry->Width -
                         DwmGpuScaleWindowEdge(Window->cx - BorderR, Window->cx, Geometry->Width));
        BorderB = (LONG)(Geometry->Height -
                         DwmGpuScaleWindowEdge(Window->cy - BorderB, Window->cy, Geometry->Height));
    }
    *Left = (LONG)Geometry->Left + BorderL;
    *Top = (LONG)Geometry->Top;
    *Right = (LONG)(Geometry->Left + Geometry->Width) - BorderR;
    *Bottom = (LONG)(Geometry->Top + Geometry->Height) - BorderB;
}

static ULONG
BuildMaskBands(const DWM_WIN *Window, const DWM_GPU_WINDOW_GEOMETRY *Geometry,
               DWM_BACKDROP_MASK_KIND Mask, RECT Bands[4])
{
    LONG WinL, WinT, WinR, WinB;
    LONG CanvasW = DwmGpuInternalCanvasWidth();
    LONG CanvasH = DwmGpuInternalCanvasHeight();

    MaterialBounds(Window, Geometry, &WinL, &WinT, &WinR, &WinB);
    if (WinR <= WinL || WinB <= WinT)
        return 0;
    if (Mask == DwmBackdropMaskWindow)
    {
        return DwmGpuDamageBounds(&Bands[0], CanvasW, CanvasH, WinL, WinT, WinR, WinB) ? 1u : 0u;
    }

    RECTL LocalInterior;
    DwmFrameInterior(Window, &LocalInterior);
    LONGLONG IntL = LocalInterior.left;
    LONGLONG IntT = LocalInterior.top;
    LONGLONG IntR = LocalInterior.right;
    LONGLONG IntB = LocalInterior.bottom;
    if (DwmGpuAnimationScales(Window))
    {
        IntL = DwmGpuScaleWindowEdge(IntL, Window->cx, Geometry->Width);
        IntT = DwmGpuScaleWindowEdge(IntT, Window->cy, Geometry->Height);
        IntR = DwmGpuScaleWindowEdge(IntR, Window->cx, Geometry->Width);
        IntB = DwmGpuScaleWindowEdge(IntB, Window->cy, Geometry->Height);
    }
    IntL += Geometry->Left;
    IntT += Geometry->Top;
    IntR += Geometry->Left;
    IntB += Geometry->Top;

    ULONG Count = 0;
    if (IntT > WinT && DwmGpuDamageBounds(&Bands[Count], CanvasW, CanvasH, WinL, WinT, WinR, IntT))
        ++Count;
    if (IntB < WinB && DwmGpuDamageBounds(&Bands[Count], CanvasW, CanvasH, WinL, IntB, WinR, WinB))
        ++Count;
    LONGLONG MidT = max((LONGLONG)WinT, IntT);
    LONGLONG MidB = min((LONGLONG)WinB, IntB);
    if (MidB > MidT)
    {
        if (IntL > WinL && DwmGpuDamageBounds(&Bands[Count], CanvasW, CanvasH, WinL, MidT, IntL, MidB))
            ++Count;
        if (IntR < WinR && DwmGpuDamageBounds(&Bands[Count], CanvasW, CanvasH, IntR, MidT, WinR, MidB))
            ++Count;
    }
    return Count;
}

static BOOL
ComputeLowerSceneCaptureBounds(const DWM_WIN *Window, const DWM_BACKDROP_PLAN *Plan,
                               const RECTL *BlurRects, LONG OriginX, LONG OriginY,
                               RECT *OutCapture)
{
    LONG CanvasW = DwmGpuInternalCanvasWidth();
    LONG CanvasH = DwmGpuInternalCanvasHeight();

    if (Plan->Effect == DwmBackdropEffectBlurBehind)
    {
        RECTL Whole = {0, 0, Window->cx, Window->cy};
        ULONG Count = Window->BlurRectCount;
        if (Window->BlurFlags & DWM_BLUR_REGION_ENTIRE_WINDOW)
        {
            BlurRects = &Whole;
            Count = 1;
        }
        if (Count == 0 || BlurRects == NULL)
            return FALSE;
        RECT Union = {};
        for (ULONG i = 0; i < Count; ++i)
        {
            RECT Part;
            if (WindowBlurRectToScreen(Window, &BlurRects[i], OriginX, OriginY, &Part))
                DwmGpuDamageUnion(&Union, &Part);
        }
        if (Union.right <= Union.left || Union.bottom <= Union.top)
            return FALSE;
        return DwmGpuDamageBounds(OutCapture, CanvasW, CanvasH,
                                  (LONGLONG)Union.left - (LONG)Plan->BlurRadius,
                                  (LONGLONG)Union.top - (LONG)Plan->BlurRadius,
                                  (LONGLONG)Union.right + (LONG)Plan->BlurRadius,
                                  (LONGLONG)Union.bottom + (LONG)Plan->BlurRadius);
    }

    DWM_GPU_WINDOW_GEOMETRY Geometry;
    if (!DwmGpuWindowGeometry(Window, OriginX, OriginY, &Geometry))
        return FALSE;
    return DwmGpuDamageBounds(OutCapture, CanvasW, CanvasH,
                              Geometry.Left - (LONG)Plan->BlurRadius,
                              Geometry.Top - (LONG)Plan->BlurRadius,
                              Geometry.Left + Geometry.Width + (LONG)Plan->BlurRadius,
                              Geometry.Top + Geometry.Height + (LONG)Plan->BlurRadius);
}
} // namespace

extern "C" void
DwmBackdropResetResources(void)
{
    g_Backdrop.WallpaperHoriz.Reset();
    g_Backdrop.WallpaperBlurred.Reset();
    g_Backdrop.SolidWallpaper.Reset();
    g_Backdrop.BuiltGen = 0;
    g_Backdrop.PendingValid = FALSE;
}

extern "C" void
DwmBackdropNotifyWallpaperUpdated(ULONG DesktopColor)
{
    g_Backdrop.DesktopColor = DesktopColor;
    if (++g_Backdrop.WallpaperGen == 0)
        g_Backdrop.WallpaperGen = 1;
}

extern "C" BOOL
DwmBackdropCaptureWindow(const DWM_WIN *Window, const RECTL *BlurRects,
                         LONG OriginX, LONG OriginY, ULONG ExplicitBlurRadius)
{
    g_Backdrop.PendingValid = FALSE;
    if (!DwmGpuInternalIsActive() || Window == NULL)
        return TRUE;

    DWM_BACKDROP_PLAN Plan;
    DwmBackdropEvaluatePlan(Window, ExplicitBlurRadius, &Plan);
    if (Plan.Policy != DwmBackdropPolicyFullBlur ||
        Plan.Source != DwmBackdropSourceLowerScene ||
        Plan.BlurRadius == 0)
    {
        return TRUE;
    }

    RECT Capture;
    if (!ComputeLowerSceneCaptureBounds(Window, &Plan, BlurRects, OriginX, OriginY, &Capture) ||
        !DwmGpuInternalDrawIntersects(Capture))
    {
        return TRUE;
    }

    if (!DwmGpuInternalFilterCapture(Capture, Plan.BlurRadius, &g_Backdrop.PendingCapture))
        return FALSE;

    g_Backdrop.PendingSurfaceId = Window->SurfaceId;
    g_Backdrop.PendingValid = TRUE;
    return TRUE;
}

extern "C" BOOL
DwmBackdropRenderWindow(const DWM_WIN *Window, const RECTL *BlurRects,
                        LONG OriginX, LONG OriginY, ULONG ExplicitBlurRadius)
{
    if (!DwmGpuInternalIsActive() || Window == NULL)
        return FALSE;

    DWM_BACKDROP_PLAN Plan;
    DwmBackdropEvaluatePlan(Window, ExplicitBlurRadius, &Plan);
    if (Plan.Policy == DwmBackdropPolicyDisabled)
        return TRUE;

    DWM_GPU_WINDOW_GEOMETRY Geometry;
    if (!DwmGpuWindowGeometry(Window, OriginX, OriginY, &Geometry))
        return TRUE;

    FLOAT WinAlpha = (Window->LayerFlags & DWM_LWA_ALPHA) ? min(Window->Alpha, 255u) / 255.0f : 1.0f;
    if (WinAlpha <= 0.0f)
        return TRUE;

    DwmGpuTexture *Canvas = DwmGpuInternalCanvas();
    if (Canvas == NULL)
        return FALSE;

    DwmGpuConstants Data = {};
    FLOAT CornerRadius = (FLOAT)min(Window->CornerRadius,
                                    (ULONG)min(Geometry.Width / 2, Geometry.Height / 2));

    LONG MaterialL, MaterialT, MaterialR, MaterialB;
    MaterialBounds(Window, &Geometry, &MaterialL, &MaterialT, &MaterialR, &MaterialB);
    if (MaterialR <= MaterialL || MaterialB <= MaterialT)
        return TRUE;
    InitBackdropConstants(Data, MaterialL, MaterialT,
                          MaterialR - MaterialL, MaterialB - MaterialT, WinAlpha, CornerRadius);

    ID3D11ShaderResourceView *BackdropSrv = NULL;

    if (Plan.Effect == DwmBackdropEffectSolidFallback)
    {
        SetBrushColor(Data.Brush, ResolveSolidFallbackColor(Window), 1.0f);
    }
    else if (Plan.Effect == DwmBackdropEffectMica || Plan.Effect == DwmBackdropEffectMicaAlt)
    {
        if (!EnsureWallpaperBlurReady())
        {
            SetBrushColor(Data.Brush, ResolveSolidFallbackColor(Window), 1.0f);
        }
        else
        {
            LONG CanvasW = max(1L, DwmGpuInternalCanvasWidth());
            LONG CanvasH = max(1L, DwmGpuInternalCanvasHeight());
            BOOL Dark = IsBackdropDark(Window);
            COLORREF Tint = ResolveSolidFallbackColor(Window);
            /* FIXME: Mica Alt reuses the Mica tint opacities; its own defaults are not pinned. */
            FLOAT TintAlpha = Dark ? 0.8f : 0.5f;
            Data.CaptureRect[0] = 0.0f;
            Data.CaptureRect[1] = 0.0f;
            Data.CaptureRect[2] = 1.0f / (FLOAT)CanvasW;
            Data.CaptureRect[3] = 1.0f / (FLOAT)CanvasH;
            Data.Extra[0] = 1.0f;
            SetBrushColor(Data.Brush, Tint, TintAlpha);
            DwmGpuInternalSetSampleExtent(Data, g_Backdrop.WallpaperBlurred,
                                          g_Backdrop.WallpaperBlurred.Width,
                                          g_Backdrop.WallpaperBlurred.Height);
            BackdropSrv = g_Backdrop.WallpaperBlurred.View;
        }
    }
    else if (Plan.Effect == DwmBackdropEffectGaussianAcrylic)
    {
        if (!g_Backdrop.PendingValid || g_Backdrop.PendingSurfaceId != Window->SurfaceId ||
            g_Backdrop.PendingCapture.Texture == NULL)
        {
            RECT Capture;
            if (!ComputeLowerSceneCaptureBounds(Window, &Plan, BlurRects, OriginX, OriginY, &Capture) ||
                !DwmGpuInternalDrawIntersects(Capture))
            {
                return TRUE;
            }
            if (!DwmGpuInternalFilterCapture(Capture, Plan.BlurRadius, &g_Backdrop.PendingCapture))
                return FALSE;
        }
        const DwmGpuBlurResult &Blur = g_Backdrop.PendingCapture;
        FLOAT CapW = max(1.0f, (FLOAT)(Blur.Bounds.right - Blur.Bounds.left));
        FLOAT CapH = max(1.0f, (FLOAT)(Blur.Bounds.bottom - Blur.Bounds.top));
        FLOAT TintAlpha = min(Window->BackdropOpacity, 255u) / 255.0f;
        if (!(Window->LayerFlags & DWM_WINDOW_AERO_GLASS))
            Data.Extra[1] = (100.0f + DWM_MATERIAL_SATURATION) / 100.0f;
        Data.CaptureRect[0] = (FLOAT)Blur.Bounds.left;
        Data.CaptureRect[1] = (FLOAT)Blur.Bounds.top;
        Data.CaptureRect[2] = 1.0f / CapW;
        Data.CaptureRect[3] = 1.0f / CapH;
        SetBrushColor(Data.Brush, (COLORREF)Window->BackdropColor, TintAlpha);
        DwmGpuInternalSetSampleExtent(Data, *Blur.Texture, Blur.Width, Blur.Height);
        BackdropSrv = Blur.Texture->View;
    }
    else if (Plan.Effect == DwmBackdropEffectBlurBehind)
    {
        RECTL Whole = {0, 0, Window->cx, Window->cy};
        ULONG Count = Window->BlurRectCount;
        if (Window->BlurFlags & DWM_BLUR_REGION_ENTIRE_WINDOW)
        {
            BlurRects = &Whole;
            Count = 1;
        }
        if (Count == 0 || BlurRects == NULL)
            return TRUE;
        if (!g_Backdrop.PendingValid || g_Backdrop.PendingSurfaceId != Window->SurfaceId ||
            g_Backdrop.PendingCapture.Texture == NULL)
        {
            return TRUE;
        }
        const DwmGpuBlurResult &Blur = g_Backdrop.PendingCapture;
        FLOAT CapW = max(1.0f, (FLOAT)(Blur.Bounds.right - Blur.Bounds.left));
        FLOAT CapH = max(1.0f, (FLOAT)(Blur.Bounds.bottom - Blur.Bounds.top));
        Data.CaptureRect[0] = (FLOAT)Blur.Bounds.left;
        Data.CaptureRect[1] = (FLOAT)Blur.Bounds.top;
        Data.CaptureRect[2] = 1.0f / CapW;
        Data.CaptureRect[3] = 1.0f / CapH;
        SetBrushColor(Data.Brush, 0, 0.0f);
        DwmGpuInternalSetSampleExtent(Data, *Blur.Texture, Blur.Width, Blur.Height);
        for (ULONG i = 0; i < Count; ++i)
        {
            RECT Part;
            if (WindowBlurRectToScreen(Window, &BlurRects[i], OriginX, OriginY, &Part) &&
                !DwmGpuInternalDraw(*Canvas, DwmShaderBackdrop, DwmGpuInternalClipDraw(Part),
                                    Data, Blur.Texture->View, Blur.Texture->View, TRUE, TRUE))
            {
                return FALSE;
            }
        }
        return TRUE;
    }

    RECT Bands[4];
    ULONG BandCount = BuildMaskBands(Window, &Geometry, Plan.Mask, Bands);
    for (ULONG i = 0; i < BandCount; ++i)
    {
        if (!DwmGpuInternalDrawIntersects(Bands[i]))
            continue;
        if (!DwmGpuInternalDraw(*Canvas, DwmShaderBackdrop, DwmGpuInternalClipDraw(Bands[i]),
                                Data, BackdropSrv, BackdropSrv, TRUE, TRUE))
        {
            return FALSE;
        }
    }

    LONG CanvasW = DwmGpuInternalCanvasWidth();
    LONG CanvasH = DwmGpuInternalCanvasHeight();
    LONGLONG WinL = Geometry.Left, WinT = Geometry.Top;
    LONGLONG WinR = Geometry.Left + Geometry.Width, WinB = Geometry.Top + Geometry.Height;
    ULONG BorderCount = 0;
    if (MaterialL > WinL &&
        DwmGpuDamageBounds(&Bands[BorderCount], CanvasW, CanvasH, WinL, WinT, MaterialL, MaterialB))
        ++BorderCount;
    if (MaterialR < WinR &&
        DwmGpuDamageBounds(&Bands[BorderCount], CanvasW, CanvasH, MaterialR, WinT, WinR, MaterialB))
        ++BorderCount;
    if (MaterialB < WinB &&
        DwmGpuDamageBounds(&Bands[BorderCount], CanvasW, CanvasH, WinL, MaterialB, WinR, WinB))
        ++BorderCount;
    return DwmBackdropRenderSolidBands(*Canvas, Geometry.Left, Geometry.Top, Geometry.Width, Geometry.Height,
                                       Bands, BorderCount, ResolveSolidFallbackColor(Window), WinAlpha,
                                       CornerRadius);
}

BOOL
DwmBackdropRenderSolidBands(DwmGpuTexture &Canvas,
                            LONGLONG Left, LONGLONG Top,
                            LONG Width, LONG Height,
                            const RECT *Bands, ULONG BandCount,
                            COLORREF Color, FLOAT WinAlpha,
                            FLOAT CornerRadius)
{
    if (BandCount == 0 || Bands == NULL || Width <= 0 || Height <= 0 || WinAlpha <= 0.0f)
        return TRUE;

    DwmGpuConstants Data = {};
    InitBackdropConstants(Data, Left, Top, Width, Height, WinAlpha, CornerRadius);
    SetBrushColor(Data.Brush, Color, 1.0f);

    for (ULONG i = 0; i < BandCount; ++i)
    {
        if (DwmGpuInternalDrawIntersects(Bands[i]) &&
            !DwmGpuInternalDraw(Canvas, DwmShaderBackdrop, DwmGpuInternalClipDraw(Bands[i]),
                                Data, NULL, NULL, TRUE, TRUE))
        {
            return FALSE;
        }
    }
    return TRUE;
}
