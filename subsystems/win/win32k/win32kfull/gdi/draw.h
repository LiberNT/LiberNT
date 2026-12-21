/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private declarations of the drawing on the surface of a DC
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "gdip.h"

#define W32K_ROP4_PATCOPY 0xF0F0

typedef union _W32K_DRAW_PALETTE
{
    W32K_PALETTE Palette;
    UCHAR Storage[FIELD_OFFSET(W32K_PALETTE, Storage) + 2 * sizeof(ULONG)];
} W32K_DRAW_PALETTE;

typedef struct _W32K_DRAW
{
    PW32K_DC Dc;
    PW32K_BITMAP Bitmap;
    SURFOBJ *Surface;
    W32K_DC_ATTR Attr;
    W32K_CLIP Clip;
    PW32K_PALETTE Palette;
    PW32K_PALETTE Referenced;
    HPALETTE Created;
    RECTL Drawn;
    BOOLEAN Active;
    BOOLEAN Limited;
    BOOLEAN GeometryBounds;
    W32K_RGN Limit;
    W32K_DRAW_PALETTE Local;
} W32K_DRAW, *PW32K_DRAW;

BOOLEAN W32kDrawBegin(_In_ PW32K_DC Dc, _Out_ PW32K_DRAW Draw, _In_opt_ const RECTL *Limit);
VOID W32kDrawEnd(_Inout_ PW32K_DRAW Draw);
BOOLEAN W32kDrawBeginSource(_In_ PW32K_DC Dc, _Out_ PW32K_DRAW Draw);
VOID W32kDrawBeginBitmap(_In_ PW32K_BITMAP Bitmap, _Out_ PW32K_DRAW Draw);
BOOLEAN W32kDrawAlphaBlend(_Inout_ PW32K_DRAW Draw, _In_ SURFOBJ *Source, _In_opt_ XLATEOBJ *Xlate, _In_ RECTL *Target, _In_ RECTL *SourceRect, _In_ BLENDFUNCTION Function);
BOOLEAN W32kDrawIsMonoDdb(_In_ const W32K_DRAW *Draw);
VOID W32kDrawInitXlate(_In_ PW32K_DRAW Target, _In_ PW32K_DRAW Source, _Out_ PW32K_XLATE Xlate);
BOOLEAN W32kDrawStretch(_Inout_ PW32K_DRAW Draw, _In_ SURFOBJ *Source, _In_opt_ SURFOBJ *Mask, _In_opt_ POINTL *MaskPoint, _In_opt_ XLATEOBJ *Xlate, _In_ RECTL *Target, _In_ RECTL *SourceRect, _In_opt_ PW32K_BRUSH Brush, _In_ ROP4 Rop4);
BOOLEAN W32kDrawTransparentBlt(_Inout_ PW32K_DRAW Draw, _In_ SURFOBJ *Source, _In_opt_ XLATEOBJ *Xlate, _In_ RECTL *Target, _In_ RECTL *SourceRect, _In_ ULONG TransparentColor);
BOOLEAN W32kDrawGradientFill(_Inout_ PW32K_DRAW Draw, _In_reads_(VertexCount) TRIVERTEX *Vertices, _In_ ULONG VertexCount, _In_ PVOID Mesh, _In_ ULONG MeshCount, _In_ RECTL *Extents, _In_ ULONG Mode);
BOOLEAN W32kDrawPlgBlt(_Inout_ PW32K_DRAW Draw, _In_ SURFOBJ *Source, _In_opt_ SURFOBJ *Mask, _In_opt_ POINTL *MaskPoint, _In_opt_ XLATEOBJ *Xlate, _In_ POINTFIX *Points, _In_ RECTL *SourceRect, _In_ const RECTL *Bounds);
ULONG W32kDrawColor(_In_ PW32K_DRAW Draw, _In_ COLORREF Color);
VOID W32kDrawLogicalToSurface(_In_ PW32K_DRAW Draw, _Inout_updates_(Count) PPOINT Points, _In_ ULONG Count);
VOID W32kDrawLogicalRect(_In_ PW32K_DRAW Draw, _In_ const RECT *Logical, _Out_ PRECTL Surface);
VOID W32kDrawAddBounds(_Inout_ PW32K_DRAW Draw, _In_ const RECTL *Rect);
BOOLEAN W32kDrawRealizeBrush(_In_ PW32K_DRAW Draw, _In_opt_ PW32K_GDI_BRUSH Brush, _Out_ PW32K_BRUSH Realized);
BOOLEAN W32kDrawBlt(_Inout_ PW32K_DRAW Draw, _In_ RECTL *Target, _In_opt_ SURFOBJ *Source, _In_opt_ POINTL *SourcePoint, _In_opt_ XLATEOBJ *Xlate, _In_opt_ PW32K_BRUSH Brush, _In_ ROP4 Rop4);
BOOLEAN W32kDrawMaskBlt(_Inout_ PW32K_DRAW Draw, _In_ RECTL *Target, _In_opt_ SURFOBJ *Source, _In_opt_ POINTL *SourcePoint, _In_opt_ SURFOBJ *Mask, _In_opt_ POINTL *MaskPoint, _In_opt_ XLATEOBJ *Xlate, _In_opt_ PW32K_BRUSH Brush, _In_ ROP4 Rop4);
BOOLEAN W32kDrawText(_Inout_ PW32K_DRAW Draw, _In_ STROBJ *StrObj, _In_ FONTOBJ *FontObj, _In_ PW32K_BRUSH Foreground);

typedef struct _W32K_SUBPIXEL_GLYPH
{
    POINTL Origin;
    SIZEL Size;
    const ULONG *Coverage;
} W32K_SUBPIXEL_GLYPH, *PW32K_SUBPIXEL_GLYPH;

BOOLEAN W32kDrawSubpixelText(_Inout_ PW32K_DRAW Draw, _In_ const RECTL *Bounds, _In_reads_(Count) const W32K_SUBPIXEL_GLYPH *Glyphs, _In_ ULONG Count, _In_ COLORREF Color);
BOOLEAN W32kDrawFillPath(_Inout_ PW32K_DRAW Draw, _In_ PATHOBJ *PathObj, _In_ PW32K_BRUSH Brush, _In_ MIX Mix, _In_ FLONG Options);
BOOLEAN W32kDrawStrokePath(_Inout_ PW32K_DRAW Draw, _In_ PATHOBJ *PathObj, _In_ PW32K_BRUSH Brush, _In_ LINEATTRS *LineAttributes, _In_ MIX Mix);
COLORREF W32kDrawNearestColor(_In_ PW32K_DRAW Draw, _In_ COLORREF Color);
BOOLEAN W32kDrawSolidRect(_Inout_ PW32K_DRAW Draw, _In_ const RECTL *Rect, _In_ COLORREF Color);
