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
    SURFOBJ *Opened; /* stays the screen when a capture replaces Surface */
    W32K_DC_ATTR Attr;
    W32K_CLIP Clip;
    PW32K_PALETTE Palette;
    PW32K_PALETTE Referenced;
    HPALETTE Created;
    struct _W32K_SCRATCH_PATTERN *Scratch;
    RECTL Drawn;
    BOOLEAN Active;
    BOOLEAN Limited;
    BOOLEAN GeometryBounds;
    W32K_RGN Limit;
    W32K_DRAW_PALETTE Local;
} W32K_DRAW, *PW32K_DRAW;

/* A blit source; protected windows are hidden from it when it is the screen or a window of another process, and Picture
 * is drawn over Backing, the bitmap of the window it reads, except on the pixels in Covered */
typedef struct _W32K_CAPTURE
{
    W32K_RGN Hidden;
    HSURF Handle;
    SURFOBJ *Surface;
    struct _W32K_WINDOW_PICTURE *Picture;
    const SURFOBJ *Backing;
    W32K_RGN Covered;
} W32K_CAPTURE, *PW32K_CAPTURE;

typedef struct _W32K_SCRATCH_PATTERN *PW32K_SCRATCH_PATTERN;

BOOLEAN W32kDrawIsMonoDdb(_In_ const W32K_DRAW *Draw);
BOOLEAN W32kDitherSolidBrush(_Inout_ PW32K_DRAW Draw, _In_ COLORREF Rgb, _Inout_ PW32K_BRUSH Realized);
BOOLEAN W32kDitherPatternBrush(_Inout_ PW32K_DRAW Draw, _In_ SURFOBJ *Source, _In_opt_ PW32K_PALETTE Palette, _In_reads_opt_(Count) const COLORREF *Colors, _In_ ULONG Count, _Inout_ PW32K_BRUSH Realized);
BOOLEAN W32kHalftoneMonoBrush(_Inout_ PW32K_DRAW Draw, _In_ SURFOBJ *Source, _Inout_ PW32K_BRUSH Realized);
VOID W32kFreeScratchPatterns(_Inout_ PW32K_DRAW Draw);

VOID W32kBeginCapture(_Out_ PW32K_CAPTURE Capture, _In_opt_ HDC Source);
VOID W32kBeginWindowCapture(_Out_ PW32K_CAPTURE Capture, _In_ HDC Source, _In_opt_ const POINT *Pixel);
BOOLEAN W32kDrawBeginCapture(_Inout_ PW32K_CAPTURE Capture, _In_ PW32K_DC Dc, _Out_ PW32K_DRAW Source);
VOID W32kEndCapture(_Inout_ PW32K_CAPTURE Capture);
VOID W32kReadWindowPicture(_In_ HDC Source, _In_opt_ const POINT *Pixel, _Inout_ PW32K_CAPTURE Capture);
VOID W32kEndPictureRead(_Inout_ PW32K_CAPTURE Capture);
BOOLEAN W32kIsPictureOf(_In_ const W32K_CAPTURE *Capture, _In_ const SURFOBJ *Surface);
VOID W32kDrawCapturedPicture(_In_ const W32K_CAPTURE *Capture, _Inout_ SURFOBJ *Copy);
COLORREF W32kCapturedPixel(_In_ const W32K_CAPTURE *Capture, _In_ const SURFOBJ *Surface, _In_ const POINT *Pixel);

BOOLEAN W32kDrawBegin(_In_ PW32K_DC Dc, _Out_ PW32K_DRAW Draw, _In_opt_ const RECTL *Limit);
VOID W32kDrawEnd(_Inout_ PW32K_DRAW Draw);
BOOLEAN W32kDrawBeginSource(_In_ PW32K_DC Dc, _Out_ PW32K_DRAW Draw);
VOID W32kDrawBeginSurface(_In_ PW32K_SURFACE Surface, _Out_ PW32K_DRAW Draw);
VOID W32kDrawBeginBitmap(_In_ PW32K_BITMAP Bitmap, _Out_ PW32K_DRAW Draw);
BOOLEAN W32kDrawAlphaBlend(_Inout_ PW32K_DRAW Draw, _In_ SURFOBJ *Source, _In_opt_ XLATEOBJ *Xlate, _In_ RECTL *Target, _In_ RECTL *SourceRect, _In_ BLENDFUNCTION Function);
BOOLEAN W32kDrawIsMonoDdb(_In_ const W32K_DRAW *Draw);
VOID W32kDrawInitXlate(_In_ PW32K_DRAW Target, _In_ PW32K_DRAW Source, _Out_ PW32K_XLATE Xlate);
VOID W32kDrawInitDibXlate(_In_ PW32K_DRAW Target, _In_opt_ PW32K_PALETTE Source, _Out_ PW32K_XLATE Xlate);
BOOLEAN W32kDrawStretch(_Inout_ PW32K_DRAW Draw, _In_ SURFOBJ *Source, _In_opt_ SURFOBJ *Mask, _In_opt_ POINTL *MaskPoint, _In_opt_ XLATEOBJ *Xlate, _In_ RECTL *Target, _In_ RECTL *SourceRect, _In_opt_ PW32K_BRUSH Brush, _In_ ROP4 Rop4, _In_ BOOLEAN Dib);
BOOLEAN W32kDrawTransparentBlt(_Inout_ PW32K_DRAW Draw, _In_ SURFOBJ *Source, _In_opt_ XLATEOBJ *Xlate, _In_ RECTL *Target, _In_ RECTL *SourceRect, _In_ ULONG TransparentColor);
BOOLEAN W32kDrawGradientFill(_Inout_ PW32K_DRAW Draw, _In_reads_(VertexCount) TRIVERTEX *Vertices, _In_ ULONG VertexCount, _In_ PVOID Mesh, _In_ ULONG MeshCount, _In_ RECTL *Extents, _In_ ULONG Mode);
BOOL W32kEngStretch(_In_ SURFOBJ *Target, _In_opt_ SURFOBJ *Source, _In_opt_ SURFOBJ *Mask, _In_opt_ CLIPOBJ *Clip, _In_opt_ XLATEOBJ *Xlate, _In_ const RECTL *TargetRect, _In_ const RECTL *SourceRect, _In_opt_ const POINTL *MaskPoint, _In_ ULONG Mode, _In_opt_ BRUSHOBJ *Brush, _In_opt_ const POINTL *BrushOrigin, _In_ ROP4 Rop4, _In_ BOOLEAN Dib);
BOOLEAN W32kDrawPlgBlt(_Inout_ PW32K_DRAW Draw, _In_ SURFOBJ *Source, _In_opt_ SURFOBJ *Mask, _In_opt_ POINTL *MaskPoint, _In_opt_ XLATEOBJ *Xlate, _In_ POINTFIX *Points, _In_ RECTL *SourceRect, _In_ const RECTL *Bounds);
ULONG W32kDrawColor(_In_ PW32K_DRAW Draw, _In_ COLORREF Color);
ULONG W32kDrawPaintColor(_In_ PW32K_DRAW Draw, _In_ COLORREF Color);
VOID W32kDrawLogicalToSurface(_In_ PW32K_DRAW Draw, _Inout_updates_(Count) PPOINT Points, _In_ ULONG Count);
VOID W32kDrawLogicalRect(_In_ PW32K_DRAW Draw, _In_ const RECT *Logical, _Out_ PRECTL Surface);
VOID W32kDrawAddBounds(_Inout_ PW32K_DRAW Draw, _In_ const RECTL *Rect);
BOOLEAN W32kDrawRealizeBrush(_Inout_ PW32K_DRAW Draw, _In_opt_ PW32K_GDI_BRUSH Brush, _Out_ PW32K_BRUSH Realized);
BOOLEAN W32kDrawBlt(_Inout_ PW32K_DRAW Draw, _In_ RECTL *Target, _In_opt_ SURFOBJ *Source, _In_opt_ POINTL *SourcePoint, _In_opt_ XLATEOBJ *Xlate, _In_opt_ PW32K_BRUSH Brush, _In_ ROP4 Rop4);
BOOLEAN W32kDrawMaskBlt(_Inout_ PW32K_DRAW Draw, _In_ RECTL *Target, _In_opt_ SURFOBJ *Source, _In_opt_ POINTL *SourcePoint, _In_opt_ SURFOBJ *Mask, _In_opt_ POINTL *MaskPoint, _In_opt_ XLATEOBJ *Xlate, _In_opt_ PW32K_BRUSH Brush, _In_ ROP4 Rop4);
BOOLEAN W32kDrawText(_Inout_ PW32K_DRAW Draw, _In_ STROBJ *StrObj, _In_ FONTOBJ *FontObj, _In_ PW32K_BRUSH Foreground);

typedef struct _W32K_SUBPIXEL_GLYPH
{
    POINTL Origin;
    SIZEL Size;
    const ULONG *Coverage;
} W32K_SUBPIXEL_GLYPH, *PW32K_SUBPIXEL_GLYPH;

BOOLEAN W32kDrawSubpixelText(_Inout_ PW32K_DRAW Draw, _In_ const RECTL *Bounds, _In_reads_(Count) const W32K_SUBPIXEL_GLYPH *Glyphs, _In_ ULONG Count, _In_ COLORREF Color, _In_reads_(256) const UCHAR *Linear, _In_reads_(256) const UCHAR *Curve);
BOOLEAN W32kDrawFillPath(_Inout_ PW32K_DRAW Draw, _In_ PATHOBJ *PathObj, _In_ PW32K_BRUSH Brush, _In_ MIX Mix, _In_ FLONG Options);
BOOLEAN W32kDrawStrokePath(_Inout_ PW32K_DRAW Draw, _In_ PATHOBJ *PathObj, _In_ PW32K_BRUSH Brush, _In_ LINEATTRS *LineAttributes, _In_ MIX Mix);
COLORREF W32kDrawNearestColor(_In_ PW32K_DRAW Draw, _In_ COLORREF Color);
BOOLEAN W32kDrawSolidRect(_Inout_ PW32K_DRAW Draw, _In_ const RECTL *Rect, _In_ COLORREF Color);
