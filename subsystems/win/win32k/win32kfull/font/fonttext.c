/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Glyph rendering of the text output on the surface of a DC
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "fontp.h"
#include "../gdi/draw.h"
#include "../gdi/pathp.h"

#define W32K_TEXT_SCRATCH 4096
#define W32K_TEXT_ROOM 512
#define W32K_TEXT_ROOM_GLYPHS 64

static const MAT2 W32kTextIdentity = { { 0, 1 }, { 0, 0 }, { 0, 0 }, { 0, 1 } };

static
VOID
W32kTextDeviceToSurface(
    _In_ PW32K_DC Dc,
    _In_ const RECT *Device,
    _Out_ PRECTL Surface)
{
    Surface->left = Device->left + Dc->Origin.x;
    Surface->top = Device->top + Dc->Origin.y;
    Surface->right = Device->right + Dc->Origin.x;
    Surface->bottom = Device->bottom + Dc->Origin.y;
}

static
BOOL
W32kTextFill(
    _In_ DC *dc,
    _In_ const RECT *Device,
    _In_ COLORREF Color)
{
    W32K_DRAW Draw;
    RECTL Target;
    BOOL Result;

    ASSERT(dc->Dc->FontState.Owner == KeGetCurrentThread());
    W32kTextDeviceToSurface(dc->Dc, Device, &Target);
    if (Target.left >= Target.right || Target.top >= Target.bottom)
        return TRUE;
    if (!W32kDrawBegin(dc->Dc, &Draw, NULL))
        return TRUE;
    Result = W32kDrawSolidRect(&Draw, &Target, Color);
    W32kDrawEnd(&Draw);
    return Result;
}

BOOL
W32kFontTextBackground(
    DC *dc,
    const RECT *rect)
{
    POINT Corners[4];

    if (dc->Dc->PathOpen)
    {
        Corners[0].x = Corners[3].x = rect->left;
        Corners[0].y = Corners[1].y = rect->top;
        Corners[1].x = Corners[2].x = rect->right;
        Corners[2].y = Corners[3].y = rect->bottom;
        return W32kPathAddPolygon(dc->Dc->Path, Corners, RTL_NUMBER_OF(Corners));
    }
    return W32kTextFill(dc, rect, dc->attr->background_color);
}

BOOL
W32kFontTextLine(
    DC *dc,
    const POINT *points,
    UINT count)
{
    RECT Box;
    UINT Index;

    ASSERT(count != 0);
    if (dc->Dc->PathOpen)
        return W32kPathAddPolygon(dc->Dc->Path, points, count);
    Box.left = Box.right = points[0].x;
    Box.top = Box.bottom = points[0].y;
    for (Index = 1; Index < count; Index++)
    {
        Box.left = min(Box.left, points[Index].x);
        Box.top = min(Box.top, points[Index].y);
        Box.right = max(Box.right, points[Index].x);
        Box.bottom = max(Box.bottom, points[Index].y);
    }
    /* FIXME: the underline and strikeout of escaped text are filled as their bounding box */
    return W32kTextFill(dc, &Box, dc->attr->text_color);
}

static
DWORD
W32kTextOutline(
    _In_ PHYSDEV Dev,
    _In_ UINT Index,
    _In_ UINT Format,
    _Out_ GLYPHMETRICS *Metrics,
    _In_ DWORD Size,
    _Out_writes_bytes_opt_(Size) PVOID Buffer)
{
    return Dev->funcs->pGetGlyphOutline(Dev, Index, Format, Metrics, Size, Buffer, &W32kTextIdentity);
}

static
BOOLEAN
W32kTextFetchGlyph(
    _In_ PHYSDEV Dev,
    _In_ UINT Index,
    _In_ UINT Format,
    _Inout_updates_bytes_(W32K_TEXT_SCRATCH) PUCHAR Scratch,
    _Out_ GLYPHMETRICS *Metrics,
    _Out_ DWORD *Size,
    _Outptr_result_maybenull_ PUCHAR *Bits)
{
    const UINT Candidates[3] = { Index, 0, 0x20 };
    PUCHAR Allocated;
    DWORD Needed;
    UINT Candidate;

    *Bits = NULL;
    *Size = 0;
    for (Candidate = 0; Candidate < RTL_NUMBER_OF(Candidates); Candidate++)
    {
        Needed = W32kTextOutline(Dev, Candidates[Candidate], Format, Metrics, W32K_TEXT_SCRATCH, Scratch);
        if (Needed != GDI_ERROR)
        {
            ASSERT(Needed <= W32K_TEXT_SCRATCH);
            *Size = Needed;
            *Bits = Needed != 0 ? Scratch : NULL;
            return TRUE;
        }
        Needed = W32kTextOutline(Dev, Candidates[Candidate], Format, Metrics, 0, NULL);
        if (Needed == GDI_ERROR)
            continue;
        if (Needed == 0)
            return TRUE;
        Allocated = W32kFontAlloc(Needed, FALSE);
        if (Allocated == NULL)
            return FALSE;
        if (W32kTextOutline(Dev, Candidates[Candidate], Format, Metrics, Needed, Allocated) == GDI_ERROR)
        {
            W32kFontFree(Allocated);
            continue;
        }
        *Size = Needed;
        *Bits = Allocated;
        return TRUE;
    }
    return FALSE;
}

static
GLYPHBITS *
W32kTextConvertGlyph(
    _In_ const GLYPHMETRICS *Metrics,
    _In_ BOOLEAN Gray,
    _In_reads_bytes_(Size) const UCHAR *Source,
    _In_ DWORD Size)
{
    ULONG Width = Metrics->gmBlackBoxX, Height = Metrics->gmBlackBoxY;
    ULONG SourceStride, TargetStride, X, Y;
    GLYPHBITS *Bits;

    if (Width == 0 || Height == 0 || Width > 0x8000 || Height > 0x8000)
        return NULL;
    SourceStride = Gray ? (Width + 3) & ~3UL : ((Width + 31) / 32) * 4;
    TargetStride = Gray ? (Width + 1) / 2 : (Width + 7) / 8;
    if ((ULONGLONG)SourceStride * Height > Size)
        return NULL;
    Bits = W32kFontAlloc(FIELD_OFFSET(GLYPHBITS, aj) + (SIZE_T)TargetStride * Height, TRUE);
    if (Bits == NULL)
        return NULL;
    Bits->ptlOrigin.x = Metrics->gmptGlyphOrigin.x;
    Bits->ptlOrigin.y = -Metrics->gmptGlyphOrigin.y;
    Bits->sizlBitmap.cx = (LONG)Width;
    Bits->sizlBitmap.cy = (LONG)Height;
    for (Y = 0; Y < Height; Y++)
    {
        const UCHAR *Row = Source + (SIZE_T)Y * SourceStride;
        PUCHAR Target = Bits->aj + (SIZE_T)Y * TargetStride;

        if (!Gray)
        {
            RtlCopyMemory(Target, Row, TargetStride);
            continue;
        }
        for (X = 0; X < Width; X++)
        {
            /* A pixel with a single sample inside the glyph stays as it is */
            ULONG Coverage = (Row[X] != 0) ? min(Row[X], 16U) - 1 : 0;

            Target[X / 2] |= (UCHAR)((X & 1) ? Coverage : Coverage << 4);
        }
    }
    return Bits;
}

static
VOID
W32kTextAddBox(
    _Inout_ PRECTL Box,
    _In_ const GLYPHPOS *Glyph)
{
    const GLYPHBITS *Bits = Glyph->pgdf->pgb;
    LONG Left = Glyph->ptl.x + Bits->ptlOrigin.x;
    LONG Top = Glyph->ptl.y + Bits->ptlOrigin.y;

    Box->left = min(Box->left, Left);
    Box->top = min(Box->top, Top);
    Box->right = max(Box->right, Left + Bits->sizlBitmap.cx);
    Box->bottom = max(Box->bottom, Top + Bits->sizlBitmap.cy);
}

static
BOOL
W32kTextDraw(
    _In_ DC *dc,
    _In_ UINT flags,
    _In_ const RECT *rect,
    _In_ BOOLEAN Gray,
    _In_reads_(Count) GLYPHPOS *Glyphs,
    _In_ ULONG Count,
    _In_ const RECTL *Box)
{
    W32K_STRING String;
    W32K_BRUSH Foreground;
    FONTOBJ Font;
    W32K_DRAW Draw;
    RECTL Limit;
    BOOL Result;

    if (flags & ETO_CLIPPED)
        W32kTextDeviceToSurface(dc->Dc, rect, &Limit);
    if (!W32kDrawBegin(dc->Dc, &Draw, (flags & ETO_CLIPPED) ? &Limit : NULL))
        return TRUE;
    RtlZeroMemory(&String, sizeof(String));
    String.StrObj.cGlyphs = Count;
    String.StrObj.rclBkGround = *Box;
    String.StrObj.pgp = Glyphs;
    String.Glyphs = Glyphs;
    String.Palette = Draw.Palette;
    RtlZeroMemory(&Font, sizeof(Font));
    Font.flFontType = FO_TYPE_TRUETYPE | (Gray ? FO_GRAY16 : 0);
    RtlZeroMemory(&Foreground, sizeof(Foreground));
    Foreground.Rgb = dc->attr->text_color;
    Foreground.BrushObj.iSolidColor = W32kDrawColor(&Draw, dc->attr->text_color);
    Result = W32kDrawText(&Draw, &String.StrObj, &Font, &Foreground);
    W32kDrawEnd(&Draw);
    return Result;
}

static
VOID
W32kTextAdvance(
    _Inout_ INT *X,
    _Inout_ INT *Y,
    _In_ UINT Flags,
    _In_opt_ const INT *Dx,
    _In_ UINT Index,
    _In_ const GLYPHMETRICS *Metrics)
{
    if (Dx == NULL)
    {
        *X += Metrics->gmCellIncX;
        *Y += Metrics->gmCellIncY;
    }
    else if (Flags & ETO_PDY)
    {
        *X += Dx[Index * 2];
        *Y += Dx[Index * 2 + 1];
    }
    else
    {
        *X += Dx[Index];
    }
}

/* Text is drawn in one bit on a surface with few colors, whatever the quality of its font */
static
BOOLEAN
W32kTextTakesSmoothing(
    _In_ DC *dc)
{
    PW32K_DC Object = dc->Dc;

    return Object->Surface != NULL && W32kEngBitsPerPixel(Object->Surface->SurfObj.iBitmapFormat) > 8;
}

static
BOOLEAN
W32kTextTakesSubpixel(
    _In_ DC *dc)
{
    if (dc->aa_flags != WINE_GGO_HRGB_BITMAP && dc->aa_flags != WINE_GGO_HBGR_BITMAP &&
        dc->aa_flags != WINE_GGO_VRGB_BITMAP && dc->aa_flags != WINE_GGO_VBGR_BITMAP)
    {
        return FALSE;
    }
    return W32kTextTakesSmoothing(dc);
}

static
BOOL
W32kTextSubpixelGlyphs(
    _In_ DC *dc,
    _In_ INT x,
    _In_ INT y,
    _In_ UINT flags,
    _In_opt_ const RECT *rect,
    _In_reads_(count) const WCHAR *str,
    _In_ UINT count,
    _In_opt_ const INT *dx)
{
    PHYSDEV Dev = GET_DC_PHYSDEV(dc, pGetGlyphOutline);
    PW32K_DC Object = dc->Dc;
    PW32K_SUBPIXEL_GLYPH Glyphs;
    GLYPHMETRICS Metrics;
    PUCHAR Scratch, Source;
    PUCHAR Room;
    SIZE_T RoomSize, Used = 0;
    RECTL Box = { MAXLONG, MAXLONG, MINLONG, MINLONG }, Limit;
    W32K_DRAW Draw;
    UINT Format, Index;
    ULONG Drawn = 0, Width, Height;
    PULONG Coverage;
    DWORD Size;
    BOOL Result = TRUE;

    ASSERT(Object->FontState.Owner == KeGetCurrentThread());
    ASSERT(count != 0);
    if (count > MAXULONG / sizeof(*Glyphs))
        return FALSE;
    Format = dc->aa_flags | ((flags & ETO_GLYPH_INDEX) ? GGO_GLYPH_INDEX : 0);
    Glyphs = W32kFontAlloc((SIZE_T)count * sizeof(*Glyphs), TRUE);
    /* The coverage of small glyphs lies side by side; one that finds no room there gets a block of its own */
    RoomSize = (SIZE_T)min(count, W32K_TEXT_ROOM_GLYPHS) * W32K_TEXT_ROOM;
    Scratch = W32kFontAlloc(W32K_TEXT_SCRATCH + RoomSize, FALSE);
    if (Glyphs == NULL || Scratch == NULL)
    {
        W32kFontFree(Scratch);
        W32kFontFree(Glyphs);
        return FALSE;
    }
    Room = Scratch + W32K_TEXT_SCRATCH;

    for (Index = 0; Index < count; Index++)
    {
        if (!W32kTextFetchGlyph(Dev, str[Index], Format, Scratch, &Metrics, &Size, &Source))
            continue;
        Width = Metrics.gmBlackBoxX;
        Height = Metrics.gmBlackBoxY;
        Coverage = NULL;
        if (Source != NULL && Width != 0 && Height != 0 && Width <= 0x8000 && Height <= 0x8000 &&
            (ULONGLONG)Width * Height * sizeof(ULONG) <= Size)
        {
            if (Source == Scratch)
            {
                SIZE_T Bytes = (SIZE_T)Width * Height * sizeof(ULONG);

                ASSERT(Used <= RoomSize);
                if (Bytes <= RoomSize - Used)
                {
                    Coverage = (PULONG)(Room + Used);
                    Used += Bytes;
                }
                else
                {
                    Coverage = W32kFontAlloc(Bytes, FALSE);
                }
                if (Coverage != NULL)
                    RtlCopyMemory(Coverage, Scratch, (SIZE_T)Width * Height * sizeof(ULONG));
            }
            else
            {
                Coverage = (PULONG)Source;
                Source = NULL;
            }
        }
        if (Source != NULL && Source != Scratch)
            W32kFontFree(Source);
        if (Coverage != NULL)
        {
            Glyphs[Drawn].Origin.x = x + Object->Origin.x + Metrics.gmptGlyphOrigin.x;
            Glyphs[Drawn].Origin.y = y + Object->Origin.y - Metrics.gmptGlyphOrigin.y;
            Glyphs[Drawn].Size.cx = (LONG)Width;
            Glyphs[Drawn].Size.cy = (LONG)Height;
            Glyphs[Drawn].Coverage = Coverage;
            Box.left = min(Box.left, Glyphs[Drawn].Origin.x);
            Box.top = min(Box.top, Glyphs[Drawn].Origin.y);
            Box.right = max(Box.right, Glyphs[Drawn].Origin.x + (LONG)Width);
            Box.bottom = max(Box.bottom, Glyphs[Drawn].Origin.y + (LONG)Height);
            Drawn++;
        }
        W32kTextAdvance(&x, &y, flags, dx, Index, &Metrics);
    }

    if (Drawn != 0)
    {
        if (flags & ETO_CLIPPED)
            W32kTextDeviceToSurface(Object, rect, &Limit);
        if (W32kDrawBegin(Object, &Draw, (flags & ETO_CLIPPED) ? &Limit : NULL))
        {
            Result = W32kDrawSubpixelText(&Draw, &Box, Glyphs, Drawn, dc->attr->text_color, W32kFontLinearRamp(),
                                          W32kFontGammaCurve());
            W32kDrawEnd(&Draw);
        }
    }
    for (Index = 0; Index < Drawn; Index++)
    {
        if ((PUCHAR)Glyphs[Index].Coverage < Room || (PUCHAR)Glyphs[Index].Coverage >= Room + RoomSize)
            W32kFontFree((PVOID)Glyphs[Index].Coverage);
    }
    W32kFontFree(Scratch);
    W32kFontFree(Glyphs);
    return Result;
}

static
BOOL
W32kTextPath(
    _In_ DC *dc,
    _In_ INT x,
    _In_ INT y,
    _In_ UINT flags,
    _In_reads_(count) const WCHAR *str,
    _In_ UINT count,
    _In_opt_ const INT *dx)
{
    PHYSDEV Dev = GET_DC_PHYSDEV(dc, pGetGlyphOutline);
    PW32K_DC Object = dc->Dc;
    UINT Format = GGO_BEZIER | ((flags & ETO_GLYPH_INDEX) ? GGO_GLYPH_INDEX : 0);
    GLYPHMETRICS Metrics;
    PUCHAR Outline;
    DWORD Size;
    UINT Index;
    BOOL Result = TRUE;

    ASSERT(Object->FontState.Owner == KeGetCurrentThread());
    ASSERT(Object->PathOpen);
    ASSERT(Object->Path != NULL);
    for (Index = 0; Index < count && Result; Index++)
    {
        Size = W32kTextOutline(Dev, str[Index], Format, &Metrics, 0, NULL);
        if (Size == GDI_ERROR)
            continue;
        if (Size != 0)
        {
            Outline = W32kFontAlloc(Size, FALSE);
            if (Outline == NULL)
                return FALSE;
            if (W32kTextOutline(Dev, str[Index], Format, &Metrics, Size, Outline) != GDI_ERROR)
                Result = W32kPathAddOutline(Object->Path, x, y, Outline, Size);
            W32kFontFree(Outline);
        }
        W32kTextAdvance(&x, &y, flags, dx, Index, &Metrics);
    }
    return Result;
}

BOOL
W32kFontTextGlyphs(
    DC *dc,
    INT x,
    INT y,
    UINT flags,
    const RECT *rect,
    const WCHAR *str,
    UINT count,
    const INT *dx)
{
    PHYSDEV Dev = GET_DC_PHYSDEV(dc, pGetGlyphOutline);
    PW32K_DC Object = dc->Dc;
    GLYPHMETRICS Metrics;
    GLYPHPOS *Glyphs;
    GLYPHDEF *Defs;
    PUCHAR Scratch, Source;
    RECTL Box = { MAXLONG, MAXLONG, MINLONG, MINLONG };
    BOOLEAN Gray;
    UINT Format, Index;
    ULONG Drawn = 0;
    DWORD Size;
    BOOL Result = TRUE;

    ASSERT(Object->FontState.Owner == KeGetCurrentThread());
    if (count == 0)
        return TRUE;
    if (count > MAXULONG / sizeof(GLYPHPOS))
        return FALSE;
    /* Clipped text adds nothing to a path */
    if (Object->PathOpen && (flags & ETO_CLIPPED))
        return TRUE;
    if (Object->PathOpen)
        return W32kTextPath(dc, x, y, flags, str, count, dx);
    if (W32kTextTakesSubpixel(dc))
        return W32kTextSubpixelGlyphs(dc, x, y, flags, rect, str, count, dx);
    Gray = dc->aa_flags != GGO_BITMAP && W32kTextTakesSmoothing(dc);
    Format = (Gray ? GGO_GRAY4_BITMAP : GGO_BITMAP) | ((flags & ETO_GLYPH_INDEX) ? GGO_GLYPH_INDEX : 0);
    Glyphs = W32kFontAlloc((SIZE_T)count * sizeof(GLYPHPOS), TRUE);
    Defs = W32kFontAlloc((SIZE_T)count * sizeof(GLYPHDEF), TRUE);
    Scratch = W32kFontAlloc(W32K_TEXT_SCRATCH, FALSE);
    if (Glyphs == NULL || Defs == NULL || Scratch == NULL)
    {
        W32kFontFree(Scratch);
        W32kFontFree(Defs);
        W32kFontFree(Glyphs);
        return FALSE;
    }

    for (Index = 0; Index < count; Index++)
    {
        if (!W32kTextFetchGlyph(Dev, str[Index], Format, Scratch, &Metrics, &Size, &Source))
            continue;
        if (Source != NULL)
        {
            Defs[Drawn].pgb = W32kTextConvertGlyph(&Metrics, Gray, Source, Size);
            if (Source != Scratch)
                W32kFontFree(Source);
            if (Defs[Drawn].pgb != NULL)
            {
                Glyphs[Drawn].hg = Index;
                Glyphs[Drawn].pgdf = &Defs[Drawn];
                Glyphs[Drawn].ptl.x = x + Object->Origin.x;
                Glyphs[Drawn].ptl.y = y + Object->Origin.y;
                W32kTextAddBox(&Box, &Glyphs[Drawn]);
                Drawn++;
            }
        }
        W32kTextAdvance(&x, &y, flags, dx, Index, &Metrics);
    }

    if (Drawn != 0)
        Result = W32kTextDraw(dc, flags, rect, Gray, Glyphs, Drawn, &Box);
    for (Index = 0; Index < Drawn; Index++)
        W32kFontFree(Defs[Index].pgb);
    W32kFontFree(Scratch);
    W32kFontFree(Defs);
    W32kFontFree(Glyphs);
    return Result;
}
