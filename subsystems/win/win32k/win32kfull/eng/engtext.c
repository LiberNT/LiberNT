/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GDI engine text output and string objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "engfullp.h"

ENGAPI
VOID
APIENTRY
STROBJ_vEnumStart(
    _Inout_ STROBJ *StrObj)
{
    if (StrObj != NULL)
        W32K_STRING_OF(StrObj)->Next = 0;
}

ENGAPI
BOOL
APIENTRY
STROBJ_bEnum(
    _Inout_ STROBJ *StrObj,
    _Out_ ULONG *Count,
    _Out_ PGLYPHPOS *Glyphs)
{
    PW32K_STRING String;

    if (StrObj == NULL || Count == NULL || Glyphs == NULL)
        return DDI_ERROR;
    String = W32K_STRING_OF(StrObj);
    if (String->Next >= StrObj->cGlyphs)
    {
        *Count = 0;
        *Glyphs = NULL;
        return FALSE;
    }
    *Count = StrObj->cGlyphs - String->Next;
    *Glyphs = &String->Glyphs[String->Next];
    String->Next = StrObj->cGlyphs;
    return FALSE;
}

ENGAPI
BOOL
APIENTRY
STROBJ_bEnumPositionsOnly(
    _In_ STROBJ *StrObj,
    _Out_ ULONG *Count,
    _Out_ PGLYPHPOS *Glyphs)
{
    return STROBJ_bEnum(StrObj, Count, Glyphs);
}

ENGAPI
DWORD
APIENTRY
STROBJ_dwGetCodePage(
    _In_ STROBJ *StrObj)
{
    UNREFERENCED_PARAMETER(StrObj);
    return 0;
}

static
VOID
W32kFillRect(
    _In_ SURFOBJ *Surface,
    _In_opt_ CLIPOBJ *Clip,
    _In_ BRUSHOBJ *Brush,
    _In_opt_ POINTL *BrushOrigin,
    _In_ const RECTL *Rect,
    _In_ ULONG Rop2)
{
    ULONG Rop3 = W32kEngRop2ToRop3(Rop2);
    RECTL Target = *Rect;

    EngBitBlt(Surface, NULL, NULL, Clip, NULL, &Target, NULL, NULL, Brush, BrushOrigin, (ROP4)((Rop3 << 8) | Rop3));
}

static
ULONG
W32kMixColor(
    _In_ ULONG Format,
    _In_ ULONG Foreground,
    _In_ ULONG Background,
    _In_ ULONG Coverage)
{
    ULONG Result = 0, Shift;

    if (Format != BMF_32BPP && Format != BMF_24BPP)
        return Coverage >= 8 ? Foreground : Background;

    for (Shift = 0; Shift < 24; Shift += 8)
    {
        ULONG Fore = (Foreground >> Shift) & 0xFF, Back = (Background >> Shift) & 0xFF;

        Result |= ((Fore * Coverage + Back * (15 - Coverage) + 7) / 15) << Shift;
    }
    return Result | (Background & 0xFF000000);
}

static
VOID
W32kDrawGlyph(
    _In_ SURFOBJ *Surface,
    _In_opt_ CLIPOBJ *Clip,
    _In_ const GLYPHPOS *Position,
    _In_ BOOLEAN Gray,
    _In_ ULONG Color,
    _In_ ULONG Rop2)
{
    GLYPHBITS *Bits;
    LONG Width, Height, Stride, X, Y;

    if (Position->pgdf == NULL || Position->pgdf->pgb == NULL)
        return;
    Bits = Position->pgdf->pgb;
    Width = Bits->sizlBitmap.cx;
    Height = Bits->sizlBitmap.cy;
    Stride = Gray ? (Width + 1) / 2 : (Width + 7) / 8;

    for (Y = 0; Y < Height; Y++)
    {
        const BYTE *Row = Bits->aj + (SIZE_T)Y * Stride;

        for (X = 0; X < Width; X++)
        {
            LONG TargetX = Position->ptl.x + Bits->ptlOrigin.x + X;
            LONG TargetY = Position->ptl.y + Bits->ptlOrigin.y + Y;

            if (Gray)
            {
                ULONG Coverage = (X & 1) ? (Row[X / 2] & 0x0F) : (Row[X / 2] >> 4);

                if (Coverage == 0 || TargetX < 0 || TargetY < 0 || TargetX >= Surface->sizlBitmap.cx ||
                    TargetY >= Surface->sizlBitmap.cy || !W32kEngClipContains(Clip, TargetX, TargetY))
                    continue;
                W32kEngPutPixel(Surface, TargetX, TargetY,
                                W32kMixColor(Surface->iBitmapFormat, Color,
                                             W32kEngGetPixel(Surface, TargetX, TargetY), Coverage));
            }
            else if (Row[X / 8] & (0x80 >> (X & 7)))
            {
                W32kPlotRop2(Surface, Clip, TargetX, TargetY, Color, Rop2);
            }
        }
    }
}

ENGAPI
BOOL
APIENTRY
EngTextOut(
    _In_ SURFOBJ *Surface,
    _In_ STROBJ *StrObj,
    _In_ FONTOBJ *Font,
    _In_ CLIPOBJ *Clip,
    _Null_ RECTL *Extra,
    _In_opt_ RECTL *Opaque,
    _In_ BRUSHOBJ *Foreground,
    _In_ BRUSHOBJ *OpaqueBrush,
    _In_ POINTL *BrushOrigin,
    _In_ MIX Mix)
{
    PGLYPHPOS Glyphs;
    ULONG Count, Index, Color;
    BOOLEAN More, Gray;

    if (Surface == NULL || StrObj == NULL || Surface->pvScan0 == NULL ||
        W32kEngBitsPerPixel(Surface->iBitmapFormat) == 0)
        return FALSE;

    if (Opaque != NULL && OpaqueBrush != NULL)
        W32kFillRect(Surface, Clip, OpaqueBrush, BrushOrigin, Opaque, R2_COPYPEN);

    Gray = Font != NULL && (Font->flFontType & FO_GRAY16) != 0;
    /* FIXME: ClearType glyphs (FO_CLEARTYPE_X) are drawn from their coverage like FO_GRAY16 ones */
    Color = W32kEngBrushColor(Foreground, NULL, 0, 0);
    STROBJ_vEnumStart(StrObj);
    do
    {
        More = STROBJ_bEnum(StrObj, &Count, &Glyphs) == TRUE;
        for (Index = 0; Index < Count; Index++)
            W32kDrawGlyph(Surface, Clip, &Glyphs[Index], Gray, Color, Mix & 0xFF);
    } while (More);

    if (Extra != NULL && Foreground != NULL)
    {
        for (; Extra->left < Extra->right && Extra->top < Extra->bottom; Extra++)
            W32kFillRect(Surface, Clip, Foreground, BrushOrigin, Extra, Mix & 0xFF);
    }

    Surface->iUniq++;
    return TRUE;
}
