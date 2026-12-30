/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     True-alpha caption buttons for DWM window chrome
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <libernt/lnttheme.h>

#ifdef __cplusplus
extern "C" {
#endif

const ULONG *
DwmFrameButtonImage(const DWM_WIN *Window, ULONG Button);

VOID
DwmFrameInterior(const DWM_WIN *Window, RECTL *Interior);

BOOL
DwmFrameFillColor(const DWM_WIN *Window, COLORREF *Color);

ULONG
DwmFrameButtonSignature(const DWM_WIN *Window);

BOOL
DwmFrameButtonBounds(const DWM_WIN *Window, RECTL *Bounds);

BOOL
DwmFrameCaptionLayout(const DWM_WIN *Window, PLNT_CAPTION_METRICS Metrics);

BOOL
DwmFrameOutlineColor(const DWM_WIN *Window, ULONG *Rgb);

ULONG
DwmFrameOutlineCoverage(LONG X, LONG Y, LONG Width, LONG Height, LONG Radius);

typedef VOID (*DWM_FRAME_SPAN_PROC)(LONG Left, LONG Top, LONG Right, LONG Bottom, ULONG Cover, PVOID Context);

VOID
DwmFrameOutlineSpans(const DWM_WIN *Window, LONG OriginX, LONG OriginY, DWM_FRAME_SPAN_PROC Proc, PVOID Context);

VOID
DwmFrameBlendOutline(ULONG *Pixels, LONG Width, LONG Height, const RECT *Clip, LONG OriginX, LONG OriginY,
                     const DWM_WIN *Window, ULONG Rgb);

ULONG *
DwmFrameButtonAtlas(const DWM_WIN *Window, RECTL *Bounds);

#ifdef __cplusplus
}
#endif
