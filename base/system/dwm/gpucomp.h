/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GPU-accelerated compositor effects
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#pragma once

#include <windows.h>
#include "gpuretry.h"

struct _DWM_WIN;

typedef enum _DWM_GPU_RESULT
{
    DWM_GPU_FAILED,
    DWM_GPU_COMPLETE,
    DWM_GPU_DEFERRED,
    DWM_GPU_RETRY
} DWM_GPU_RESULT;

/* The mapped pixels of the bitmap a window has, NULL when they cannot be had */
typedef const BYTE *(*DWM_SURFACE_VIEW)(const struct _DWM_WIN *Window);

#ifdef __cplusplus
extern "C"
#endif
BOOL DwmGpuComposeReadChrome(const struct _DWM_WIN *Window, ULONGLONG Request, ULONG Content,
                             LONG OriginX, LONG OriginY, DWM_SURFACE_VIEW SurfaceView);
BOOL DwmGpuComposePrepare(void);
BOOL DwmGpuComposePreparing(void);
BOOL DwmGpuComposeWaitPrepared(HANDLE Stop);
DWM_GPU_INITIALIZE_RESULT DwmGpuComposeInitialize(LONG Width, LONG Height);
BOOL DwmGpuComposeResize(LONG Width, LONG Height);
BOOL DwmGpuComposeOutputMoved(void);
BOOL DwmGpuComposeIsActive(void);
void DwmGpuComposeFinishPipelines(void);

/* Starts with cached wallpaper. NULL damage requests a full redraw; several
 * rectangles may be repaired separately. Buffer preservation follows the
 * selected backend's actual swap contract. */
BOOL DwmGpuComposeBegin(ULONG BackdropColor, const BYTE *BackdropPixels,
                        BOOL RefreshBackdrop, const RECT *Damage, ULONG DamageCount, BOOL Capture);

/* Describe the scene before Begin so damage can include blur dependencies. */
void DwmGpuComposeScene(const struct _DWM_WIN *Windows, ULONG Count,
                        const RECTL *BlurRects, ULONG BlurRectCount,
                        LONG OriginX, LONG OriginY, BOOL RefreshBackdrop,
                        ULONG BlurRadius, const RECT *ShadowMargins);
void DwmGpuComposePrepareWindow(const struct _DWM_WIN *Window, ULONG Index);
void DwmGpuComposeBlurStats(ULONGLONG *Filtered, ULONGLONG *Reused);
BOOL DwmGpuComposeNeedsSurfacePixels(const struct _DWM_WIN *Window);
/* Moves the last drawn pictures of a closed window to KeptId, where a new window cannot replace them */
BOOL DwmGpuComposeKeepClosedWindow(struct _DWM_WIN *Window, ULONG KeptId);
BOOL DwmGpuComposeHasClosedWindow(const struct _DWM_WIN *Window);

/*
 * Draws the window base and optional shared client content. Supply the raw
 * GDI FRONT section pixels only when NeedsSurfacePixels requests an update.
 */
BOOL DwmGpuComposeWindow(const struct _DWM_WIN *Window, const BYTE *Pixels,
                         LONG OriginX, LONG OriginY);
BOOL DwmGpuComposeAnimatedWindow(const struct _DWM_WIN *Window, const BYTE *Pixels,
                                 LONG OriginX, LONG OriginY);
void DwmGpuComposeCommitStableWindow(const struct _DWM_WIN *Window);
BOOL DwmGpuComposeVisualTree(const struct _DWM_WIN *Window, BOOL Topmost,
                             LONG OriginX, LONG OriginY);

/* Blurs the frame behind Rect in place, on the GPU, with no readback. */
BOOL DwmGpuComposeBlurRect(const RECT *Rect, ULONG Radius);

/* Captures any live lower-scene backdrop before drawing the window's shadow,
 * then renders the window's backdrop and non-client chrome layers. */
BOOL DwmGpuComposeCaptureBackdrop(const struct _DWM_WIN *Window,
                                  const RECTL *Rectangles,
                                  LONG OriginX, LONG OriginY, ULONG Radius);
BOOL DwmGpuComposeBlurWindow(const struct _DWM_WIN *Window,
                             const RECTL *Rectangles,
                             LONG OriginX, LONG OriginY, ULONG Radius);
BOOL DwmGpuComposeWindowExtendedButtons(const struct _DWM_WIN *Window,
                                        LONG OriginX, LONG OriginY);
BOOL DwmGpuComposeWindowChrome(const struct _DWM_WIN *Window,
                               LONG OriginX, LONG OriginY);

/* Extent: the whole shadow relative to its window, whatever part of it is on the screen */
BOOL DwmGpuComposeShadow(const RECT *Bounds, const RECT *Extent, LONGLONG X, LONGLONG Y,
                          LONG Width, LONG Height, FLOAT WideSigma, FLOAT TightSigma,
                          LONG WideOffset, LONG TightOffset, LONG Radius, ULONG WideOpacity,
                          ULONG TightOpacity, ULONG WindowAlpha);

BOOL DwmGpuComposeOutline(const struct _DWM_WIN *Window, LONG OriginX, LONG OriginY, ULONG Rgb);

/* TRUE when the frame's copies of new client publications have completed on
 * the GPU, so they may be acknowledged before the frame is presented. */
BOOL DwmGpuComposeClientCopiesRetired(void);

/* The pointer of a display device without one in hardware; Direct3D path only. */
BOOL DwmGpuComposeSupportsPointer(void);
BOOL DwmGpuComposeHasPointerImage(void);
BOOL DwmGpuComposeSetPointerImage(LONG Width, LONG Height, const ULONG *Image, const ULONG *Invert);
BOOL DwmGpuComposePointer(const RECT *Rect);

/* Gives CDD a copy of the frame so far, for a screen read. */
BOOL DwmGpuComposeMirror(HDC Screen, ULONG ReadRequest, ULONG CaptureStamp);

/* COMPLETE means presentation was accepted. DEFERRED means the output is
 * temporarily unavailable and GPU reads have completed, so client copies
 * may be acknowledged without counting the frame as presented. */
void DwmGpuComposeDirectOutput(const RECT *Output);
void DwmGpuComposeMoved(const RECT *Moved, POINT Offset);
DWM_GPU_RESULT DwmGpuComposeEnd(void);

/* Discards an unpresented frame. A stale GDI FRONT import may be retried
 * because a window can disappear between GETFRAME and OpenResource. */
DWM_WINDOW_FAILURE DwmGpuComposeWindowFailure(void);
DWM_GPU_RESULT DwmGpuComposeAbort(void);
DWM_GPU_RESULT DwmGpuComposeRetry(void);

/* Tests a deferred output without rendering, presenting or rotating buffers. */
DWM_GPU_RESULT DwmGpuComposeCheckOutput(void);

void DwmGpuComposeShutdown(void);
