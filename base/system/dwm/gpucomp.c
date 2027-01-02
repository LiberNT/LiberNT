/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Direct3D compositor backend dispatch
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#include <windows.h>
#include <libernt/dwmframe.h>

#include "gpucomp.h"
#include "gpud3d.h"
#include "presenttrace.h"

BOOL
DwmGpuComposePrepare(void)
{
    return DwmD3dIsActive() || DwmD3dPrepare();
}

BOOL
DwmGpuComposePreparing(void)
{
    return DwmD3dPreparing();
}

BOOL
DwmGpuComposeWaitPrepared(HANDLE Stop)
{
    return DwmD3dWaitPrepared(Stop);
}

DWM_GPU_INITIALIZE_RESULT
DwmGpuComposeInitialize(LONG Width, LONG Height)
{
    return DwmD3dInitialize(Width, Height);
}

BOOL
DwmGpuComposeResize(LONG Width, LONG Height)
{
    return DwmD3dResize(Width, Height);
}

BOOL
DwmGpuComposeOutputMoved(void)
{
    return DwmD3dIsActive() && DwmD3dOutputMoved();
}

void
DwmGpuComposeFinishPipelines(void)
{
    DwmD3dFinishPipelines();
}

BOOL
DwmGpuComposeIsActive(void)
{
    return DwmD3dIsActive();
}

void
DwmGpuComposeScene(const DWM_WIN *Windows, ULONG Count,
                   const RECTL *BlurRects, ULONG BlurRectCount,
                   LONG OriginX, LONG OriginY, BOOL RefreshBackdrop,
                   ULONG BlurRadius, const RECT *ShadowMargins)
{
    if (DwmD3dIsActive())
    {
        DwmD3dScene(Windows, Count, BlurRects, BlurRectCount,
                    OriginX, OriginY, RefreshBackdrop, BlurRadius, ShadowMargins);
    }
}

void
DwmGpuComposePrepareWindow(const DWM_WIN *Window, ULONG Index)
{
    if (DwmD3dIsActive())
        DwmD3dPrepareWindow(Window, Index);
}

void
DwmGpuComposeBlurStats(ULONGLONG *Filtered, ULONGLONG *Reused)
{
    if (DwmD3dIsActive())
    {
        DwmD3dBlurStats(Filtered, Reused);
        return;
    }
    if (Filtered != NULL)
        *Filtered = 0;
    if (Reused != NULL)
        *Reused = 0;
}

BOOL
DwmGpuComposeNeedsSurfacePixels(const DWM_WIN *Window)
{
    return DwmD3dIsActive() && DwmD3dNeedsSurfacePixels(Window);
}

BOOL
DwmGpuComposeKeepClosedWindow(DWM_WIN *Window, ULONG KeptId)
{
    return DwmD3dIsActive() && DwmD3dKeepClosedWindow(Window, KeptId);
}

BOOL
DwmGpuComposeHasClosedWindow(const DWM_WIN *Window)
{
    return DwmD3dIsActive() && DwmD3dHasClosedWindow(Window);
}

BOOL
DwmGpuComposeBegin(ULONG BackdropColor, const BYTE *BackdropPixels,
                   BOOL RefreshBackdrop, const RECT *Damage, ULONG DamageCount, BOOL Capture)
{
    DPT_SCOPE Trace;
    BOOL Result;

    if (!DwmD3dIsActive())
        return FALSE;
    Trace = DptBegin(&g_DwmPresentTrace, DPT_BEGIN);
    Result = DwmD3dBegin(BackdropColor, BackdropPixels, RefreshBackdrop, Damage, DamageCount, Capture);
    DptEnd(&g_DwmPresentTrace, Trace, Result, Result ? DwmD3dRedrawnPixels() * sizeof(ULONG) : 0);
    return Result;
}

BOOL
DwmGpuComposeWindow(const DWM_WIN *Window, const BYTE *Pixels,
                    LONG OriginX, LONG OriginY)
{
    DPT_SCOPE Trace;
    BOOL Result;

    if (!DwmD3dIsActive())
        return FALSE;
    Trace = DptBegin(&g_DwmPresentTrace, DPT_WINDOW);
    Result = DwmD3dWindow(Window, Pixels, OriginX, OriginY);
    DptEnd(&g_DwmPresentTrace, Trace, Result, 0);
    return Result;
}

BOOL
DwmGpuComposeAnimatedWindow(const DWM_WIN *Window, const BYTE *Pixels,
                            LONG OriginX, LONG OriginY)
{
    DPT_SCOPE Trace;
    BOOL Result;

    if (!DwmD3dIsActive())
        return FALSE;
    Trace = DptBegin(&g_DwmPresentTrace, DPT_WINDOW);
    Result = DwmD3dAnimatedWindow(Window, Pixels, OriginX, OriginY);
    DptEnd(&g_DwmPresentTrace, Trace, Result, 0);
    return Result;
}

void
DwmGpuComposeCommitStableWindow(const DWM_WIN *Window)
{
    if (DwmD3dIsActive())
        DwmD3dCommitStableWindow(Window);
}

BOOL
DwmGpuComposeVisualTree(const DWM_WIN *Window, BOOL Topmost,
                        LONG OriginX, LONG OriginY)
{
    if (!DwmD3dIsActive())
        return FALSE;
    return DwmD3dVisualTree(Window, Topmost, OriginX, OriginY);
}

BOOL
DwmGpuComposeBlurRect(const RECT *Rect, ULONG Radius)
{
    DPT_SCOPE Trace;
    BOOL Result;

    if (!DwmD3dIsActive())
        return FALSE;
    Trace = DptBegin(&g_DwmPresentTrace, DPT_BLUR);
    Result = DwmD3dBlurRect(Rect, Radius);
    DptEnd(&g_DwmPresentTrace, Trace, Result, 0);
    return Result;
}

BOOL
DwmGpuComposeCaptureBackdrop(const DWM_WIN *Window, const RECTL *Rectangles,
                             LONG OriginX, LONG OriginY, ULONG Radius)
{
    DPT_SCOPE Trace;
    BOOL Result;

    if (!DwmD3dIsActive())
        return FALSE;
    Trace = DptBegin(&g_DwmPresentTrace, DPT_BLUR);
    Result = DwmD3dCaptureBackdrop(Window, Rectangles, OriginX, OriginY, Radius);
    DptEnd(&g_DwmPresentTrace, Trace, Result, 0);
    return Result;
}

BOOL
DwmGpuComposeBlurWindow(const DWM_WIN *Window, const RECTL *Rectangles,
                        LONG OriginX, LONG OriginY, ULONG Radius)
{
    DPT_SCOPE Trace;
    BOOL Result;

    if (!DwmD3dIsActive())
        return FALSE;
    Trace = DptBegin(&g_DwmPresentTrace, DPT_BLUR);
    Result = DwmD3dBlurWindow(Window, Rectangles, OriginX, OriginY, Radius);
    DptEnd(&g_DwmPresentTrace, Trace, Result, 0);
    return Result;
}

BOOL
DwmGpuComposeWindowExtendedButtons(const DWM_WIN *Window, LONG OriginX, LONG OriginY)
{
    DPT_SCOPE Trace;
    BOOL Result;

    if (!DwmD3dIsActive())
        return FALSE;
    Trace = DptBegin(&g_DwmPresentTrace, DPT_WINDOW);
    Result = DwmD3dWindowExtendedButtons(Window, OriginX, OriginY);
    DptEnd(&g_DwmPresentTrace, Trace, Result, 0);
    return Result;
}

BOOL
DwmGpuComposeWindowChrome(const DWM_WIN *Window, LONG OriginX, LONG OriginY)
{
    DPT_SCOPE Trace;
    BOOL Result;

    if (!DwmD3dIsActive())
        return FALSE;
    Trace = DptBegin(&g_DwmPresentTrace, DPT_WINDOW);
    Result = DwmD3dWindowChrome(Window, OriginX, OriginY);
    DptEnd(&g_DwmPresentTrace, Trace, Result, 0);
    return Result;
}

BOOL
DwmGpuComposeShadow(const RECT *Bounds, const RECT *Extent, LONGLONG X, LONGLONG Y,
                    LONG Width, LONG Height, FLOAT WideSigma, FLOAT TightSigma,
                    LONG WideOffset, LONG TightOffset, LONG Radius, ULONG WideOpacity,
                    ULONG TightOpacity, ULONG WindowAlpha)
{
    DPT_SCOPE Trace;
    BOOL Result;

    if (!DwmD3dIsActive())
        return FALSE;
    Trace = DptBegin(&g_DwmPresentTrace, DPT_SHADOW);
    Result = DwmD3dShadow(Bounds, Extent, X, Y, Width, Height, WideSigma, TightSigma, WideOffset, TightOffset,
                          Radius, WideOpacity, TightOpacity, WindowAlpha);
    DptEnd(&g_DwmPresentTrace, Trace, Result, 0);
    return Result;
}

BOOL
DwmGpuComposeOutline(const DWM_WIN *Window, LONG OriginX, LONG OriginY, ULONG Rgb)
{
    return DwmD3dIsActive() && DwmD3dOutline(Window, OriginX, OriginY, Rgb);
}

BOOL
DwmGpuComposeClientCopiesRetired(void)
{
    return DwmD3dIsActive() && DwmD3dClientCopiesRetired();
}

BOOL
DwmGpuComposeSupportsPointer(void)
{
    return DwmD3dIsActive();
}

BOOL
DwmGpuComposeHasPointerImage(void)
{
    return DwmD3dHasPointerImage();
}

BOOL
DwmGpuComposeSetPointerImage(LONG Width, LONG Height, const ULONG *Image, const ULONG *Invert)
{
    return DwmD3dSetPointerImage(Width, Height, Image, Invert);
}

BOOL
DwmGpuComposeMirror(HDC Screen, ULONG ReadRequest, ULONG CaptureStamp)
{
    return DwmD3dMirrorCanvas(Screen, ReadRequest, CaptureStamp);
}

BOOL
DwmGpuComposePointer(const RECT *Rect)
{
    return DwmD3dDrawPointer(Rect);
}

void
DwmGpuComposeDirectOutput(const RECT *Output)
{
    DwmD3dDirectOutput(Output);
}

void
DwmGpuComposeMoved(const RECT *Moved, POINT Offset)
{
    DwmD3dMoved(Moved, Offset);
}

DWM_GPU_RESULT
DwmGpuComposeEnd(void)
{
    DPT_SCOPE Trace;
    DWM_GPU_RESULT Result;

    if (!DwmD3dIsActive())
        return DWM_GPU_FAILED;
    Trace = DptBegin(&g_DwmPresentTrace, DPT_SWAP);
    Result = DwmD3dEnd();
    DptEnd(&g_DwmPresentTrace, Trace, Result == DWM_GPU_COMPLETE || Result == DWM_GPU_DEFERRED, 0);
    return Result;
}

DWM_WINDOW_FAILURE
DwmGpuComposeWindowFailure(void)
{
    return DwmGpuWindowFailure(DwmD3dPixelsPending(), DwmD3dDeviceLost());
}

DWM_GPU_RESULT
DwmGpuComposeAbort(void)
{
    return DwmD3dPixelsPending() ? DwmGpuComposeRetry() : DWM_GPU_FAILED;
}

DWM_GPU_RESULT
DwmGpuComposeRetry(void)
{
    return DwmD3dIsActive() ? DwmD3dRetry() : DWM_GPU_FAILED;
}

DWM_GPU_RESULT
DwmGpuComposeCheckOutput(void)
{
    return DwmD3dIsActive() ? DwmD3dCheckOutput() : DWM_GPU_FAILED;
}

void
DwmGpuComposeShutdown(void)
{
    DwmD3dShutdown();
}
