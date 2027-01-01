/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Retained server-side DirectComposition visual tree engine
 * COPYRIGHT:   Copyright 2026 Earzu Chan <contact@earzuchan.me>
 */

#pragma once

#include <windows.h>
#include <libernt/dwmframe.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DWM_VISUAL_MAX_SHADER_CLIPS 2u

typedef struct _DWM_VISUAL_CLIP
{
    BOOL Enabled;
    FLOAT Left;
    FLOAT Top;
    FLOAT Right;
    FLOAT Bottom;
    FLOAT RadiiX[4];
    FLOAT RadiiY[4];
} DWM_VISUAL_CLIP;

typedef struct _DWM_VISUAL_CLIP_PLANE
{
    FLOAT Left;
    FLOAT Top;
    FLOAT Right;
    FLOAT Bottom;
    FLOAT RadiiX[4];
    FLOAT RadiiY[4];
    FLOAT InvMatrix[16];
} DWM_VISUAL_CLIP_PLANE;

typedef struct _DWM_VISUAL_CLIP_STACK
{
    ULONG Count;
    DWM_VISUAL_CLIP_PLANE Planes[DWM_VISUAL_MAX_SHADER_CLIPS];
} DWM_VISUAL_CLIP_STACK;

typedef struct _DWM_VISUAL_SURFACE_DESC
{
    ULONGLONG SurfaceToken;
    LUID AdapterLuid;
    ULONG GlobalShare;
    ULONG Generation;
    ULONGLONG UpdateId;
    ULONG Width;
    ULONG Height;
    ULONG Format;
    ULONG Flags;
    ULONG SourceWidth;
    ULONG SourceHeight;
} DWM_VISUAL_SURFACE_DESC;

BOOL DwmVisualTreePull(ULONGLONG *OutBatchSeq, BOOL *OutTreeChanged, BOOL *OutAnimating);
void DwmVisualTreeAcknowledge(ULONGLONG BatchSeq);
void DwmVisualTreeShutdown(void);
BOOL DwmVisualTreeHasWindow(ULONGLONG WindowHandle);
BOOL DwmVisualTreeHasTarget(ULONGLONG WindowHandle, BOOL Topmost);
BOOL DwmVisualTreeRenderWindow(ULONGLONG WindowHandle, BOOL Topmost,
                               LONG ClientScreenX, LONG ClientScreenY,
                               const RECT *ClientScreenClip, FLOAT WindowAlpha);

/* Windows whose client area is the content of a visual */
BOOL DwmVisualTreeUpdateSources(const DWM_WIN *Windows, ULONG Count, BOOL TreeChanged);
BOOL DwmVisualTreeNextSource(const DWM_WIN *Windows, ULONG Count, ULONG *Index);
BOOL DwmVisualTreeCaptureSource(const DWM_WIN *Window, const BYTE *Pixels);

/* Implemented by gpud3d.cpp */
BOOL DwmD3dVisualHasCapture(ULONGLONG SurfaceToken);
BOOL DwmD3dVisualCaptureWindow(ULONGLONG SurfaceToken, const DWM_WIN *Window, const BYTE *Pixels, SIZE *Size);
BOOL DwmD3dVisualDrawSurface(const DWM_VISUAL_SURFACE_DESC *Surface,
                             const FLOAT WorldMatrix[16],
                             const DWM_VISUAL_CLIP_STACK *Clips,
                             const RECT *ScissorClip,
                             FLOAT Opacity,
                             BOOL NearestFilter,
                             BOOL Premultiplied,
                             ULONG CompositeMode);
BOOL DwmD3dVisualDrawBackdrop(const FLOAT WorldMatrix[16],
                              FLOAT Width, FLOAT Height,
                              const DWM_VISUAL_CLIP_STACK *Clips,
                              const RECT *ScissorClip,
                              FLOAT BlurRadius,
                              const FLOAT TintRGBA[4],
                              FLOAT Saturation,
                              FLOAT Opacity);
BOOL DwmD3dVisualBeginLayer(const RECT *Bounds);
BOOL DwmD3dVisualEndLayer(const RECT *Bounds,
                          const DWM_VISUAL_CLIP_STACK *Clips,
                          const RECT *ScissorClip,
                          FLOAT Opacity,
                          FLOAT BlurRadius);
void DwmD3dVisualDropSurface(ULONGLONG SurfaceToken);
BOOL DwmD3dVisualRetainSurface(ULONGLONG FromToken, ULONGLONG ToToken);

#ifdef __cplusplus
}
#endif
