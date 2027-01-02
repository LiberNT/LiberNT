/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private declarations of the GDI engine drawing in win32kfull.sys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define _W32KFULL_

#include <ntifs.h>
#include <windef.h>
#include <winerror.h>
#include <wingdi.h>
#include <winddi.h>

#include "../../include/w32kbase.h"
#include "../../include/w32keng.h"

#define W32K_TAG_DRAW 'fK3W'

BOOL W32kEngStretch(_In_ SURFOBJ *Target, _In_opt_ SURFOBJ *Source, _In_opt_ SURFOBJ *Mask, _In_opt_ CLIPOBJ *Clip, _In_opt_ XLATEOBJ *Xlate, _In_ const RECTL *TargetRect, _In_ const RECTL *SourceRect, _In_opt_ const POINTL *MaskPoint, _In_ ULONG Mode, _In_opt_ BRUSHOBJ *Brush, _In_opt_ const POINTL *BrushOrigin, _In_ ROP4 Rop4, _In_ BOOLEAN Dib);
ULONG W32kApplyRop2(_In_ ULONG Rop2, _In_ ULONG Pen, _In_ ULONG Destination);
VOID W32kPlotRop2(_In_ SURFOBJ *Surface, _In_opt_ CLIPOBJ *Clip, _In_ LONG X, _In_ LONG Y, _In_ ULONG Color, _In_ ULONG Rop2);
BOOL W32kDrawLine(_In_ SURFOBJ *Surface, _In_opt_ CLIPOBJ *Clip, _In_ BRUSHOBJ *Brush, _In_opt_ const POINTL *BrushOrigin, _In_ LONG X1, _In_ LONG Y1, _In_ LONG X2, _In_ LONG Y2, _In_ ULONG Rop2, _Inout_opt_ PW32K_LINE_STYLE Style);
