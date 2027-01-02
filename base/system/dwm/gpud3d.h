/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Direct3D compositor backend
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#pragma once

#include <windows.h>
#include <libernt/dwmframe.h>
#include "gpucomp.h"

#ifdef __cplusplus
extern "C" {
#endif

void DwmGpuLog(const char *Message);
BOOL DwmD3dPrepare(void);
BOOL DwmD3dPreparing(void);
BOOL DwmD3dWaitPrepared(HANDLE Stop);
DWM_GPU_INITIALIZE_RESULT DwmD3dInitialize(LONG Width, LONG Height);
BOOL DwmD3dIsActive(void);
void DwmD3dFinishPipelines(void);
const char *DwmD3dRendererName(void);
void DwmD3dShutdown(void);
BOOL DwmD3dResize(LONG Width, LONG Height);
void DwmD3dScene(const DWM_WIN *Windows, ULONG Count, const RECTL *BlurRects,
                 ULONG BlurRectCount, LONG OriginX, LONG OriginY,
                 BOOL RefreshBackdrop, ULONG BlurRadius, const RECT *ShadowMargins);
void DwmD3dPrepareWindow(const DWM_WIN *Window, ULONG Index);
BOOL DwmD3dNeedsSurfacePixels(const DWM_WIN *Window);
BOOL DwmD3dKeepClosedWindow(DWM_WIN *Window, ULONG KeptId);
BOOL DwmD3dHasClosedWindow(const DWM_WIN *Window);
BOOL DwmD3dBegin(ULONG BackdropColor, const BYTE *BackdropPixels,
                 BOOL RefreshBackdrop, const RECT *Damage, ULONG DamageCount, BOOL Capture);
BOOL DwmD3dWindow(const DWM_WIN *Window, const BYTE *Pixels, LONG OriginX, LONG OriginY);
BOOL DwmD3dAnimatedWindow(const DWM_WIN *Window, const BYTE *Pixels, LONG OriginX, LONG OriginY);
void DwmD3dCommitStableWindow(const DWM_WIN *Window);
BOOL DwmD3dVisualTree(const DWM_WIN *Window, BOOL Topmost, LONG OriginX, LONG OriginY);
BOOL DwmD3dBlurRect(const RECT *Rect, ULONG Radius);
BOOL DwmD3dCaptureBackdrop(const DWM_WIN *Window, const RECTL *Rectangles,
                           LONG OriginX, LONG OriginY, ULONG Radius);
BOOL DwmD3dBlurWindow(const DWM_WIN *Window, const RECTL *Rectangles,
                      LONG OriginX, LONG OriginY, ULONG Radius);
BOOL DwmD3dWindowExtendedButtons(const DWM_WIN *Window, LONG OriginX, LONG OriginY);
BOOL DwmD3dWindowChrome(const DWM_WIN *Window, LONG OriginX, LONG OriginY);
BOOL DwmD3dShadow(const RECT *Bounds, const RECT *Extent, LONGLONG X, LONGLONG Y, LONG Width,
                  LONG Height, FLOAT WideSigma, FLOAT TightSigma, LONG WideOffset, LONG TightOffset,
                  LONG Radius, ULONG WideOpacity, ULONG TightOpacity, ULONG WindowAlpha);
BOOL DwmD3dOutline(const DWM_WIN *Window, LONG OriginX, LONG OriginY, ULONG Rgb);
ULONGLONG DwmD3dRedrawnPixels(void);
void DwmD3dBlurStats(ULONGLONG *Filtered, ULONGLONG *Reused);
BOOL DwmD3dClientCopiesRetired(void);
BOOL DwmD3dHasPointerImage(void);
BOOL DwmD3dSetPointerImage(LONG Width, LONG Height, const ULONG *Image, const ULONG *Invert);
BOOL DwmD3dDrawPointer(const RECT *Rect);
BOOL DwmD3dMirrorCanvas(HDC Screen, ULONG ReadRequest, ULONG CaptureStamp);
void DwmD3dDirectOutput(const RECT *Output);
void DwmD3dMoved(const RECT *Moved, POINT Offset);
DWM_GPU_RESULT DwmD3dEnd(void);
BOOL DwmD3dPixelsPending(void);
BOOL DwmD3dDeviceLost(void);
DWM_GPU_RESULT DwmD3dRetry(void);
DWM_GPU_RESULT DwmD3dCheckOutput(void);
BOOL DwmD3dOutputMoved(void);

#ifdef __cplusplus
}
#endif
