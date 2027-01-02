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

/* The weight of the lighter of the text and background colors, by the sixteenths of the pixel it has */
static const UCHAR W32kLightWeight[17] =
{
    0, 77, 104, 124, 140, 154, 167, 178, 189, 199, 208, 217, 225, 233, 240, 248, 255
};

static
ULONG
W32kMixColor(
    _In_ ULONG Foreground,
    _In_ ULONG Background,
    _In_ ULONG Coverage)
{
    ULONG Result = 0, Shift;

    ASSERT(Coverage != 0 && Coverage <= 15);
    for (Shift = 0; Shift < 24; Shift += 8)
    {
        ULONG Fore = (Foreground >> Shift) & 0xFF, Back = (Background >> Shift) & 0xFF;
        ULONG Weight = W32kLightWeight[(Fore > Back) ? Coverage + 1 : 15 - Coverage];

        Result |= ((max(Fore, Back) * Weight + min(Fore, Back) * (255 - Weight) + 127) / 255) << Shift;
    }
    return Result | (Background & 0xFF000000);
}

/* The channels of a pixel are mixed at eight bits, whatever width the surface has them in */
static
ULONG
W32kMixPixel(
    _In_ SURFOBJ *Surface,
    _In_opt_ PW32K_PALETTE Palette,
    _In_ ULONG Foreground,
    _In_ ULONG Background,
    _In_ ULONG Coverage)
{
    if (Palette != NULL && Palette->Mode == PAL_BITFIELDS &&
        (Surface->iBitmapFormat == BMF_16BPP || Surface->iBitmapFormat == BMF_32BPP))
    {
        return W32kEngPaletteFromRgb(Palette, W32kMixColor(W32kEngPaletteToRgb(Palette, Foreground) & 0x00FFFFFF,
                                                           W32kEngPaletteToRgb(Palette, Background) & 0x00FFFFFF,
                                                           Coverage));
    }
    if (Surface->iBitmapFormat != BMF_32BPP && Surface->iBitmapFormat != BMF_24BPP)
        return Coverage >= 8 ? Foreground : Background;
    return W32kMixColor(Foreground, Background, Coverage);
}

/* Cuts a box to the surface and the bounds of the clip; FALSE when the clip may still cut pixels out of it */
static
BOOLEAN
W32kClipTextBox(
    _In_ const SURFOBJ *Surface,
    _In_opt_ const CLIPOBJ *Clip,
    _Inout_ PRECTL Box)
{
    Box->left = max(Box->left, 0);
    Box->top = max(Box->top, 0);
    Box->right = min(Box->right, Surface->sizlBitmap.cx);
    Box->bottom = min(Box->bottom, Surface->sizlBitmap.cy);
    if (Clip == NULL || Clip->iDComplexity == DC_TRIVIAL)
        return TRUE;
    Box->left = max(Box->left, Clip->rclBounds.left);
    Box->top = max(Box->top, Clip->rclBounds.top);
    Box->right = min(Box->right, Clip->rclBounds.right);
    Box->bottom = min(Box->bottom, Clip->rclBounds.bottom);
    return Clip->iDComplexity == DC_RECT;
}

static
VOID
W32kDrawGlyph(
    _In_ SURFOBJ *Surface,
    _In_opt_ CLIPOBJ *Clip,
    _In_ const GLYPHPOS *Position,
    _In_ ULONG Color,
    _In_ ULONG Rop2)
{
    GLYPHBITS *Bits;
    LONG Width, Height, Stride, Left, Top, X, Y;
    ULONG Mask;
    RECTL Box;
    BOOLEAN Whole;

    if (Position->pgdf == NULL || Position->pgdf->pgb == NULL)
        return;
    Bits = Position->pgdf->pgb;
    Width = Bits->sizlBitmap.cx;
    Height = Bits->sizlBitmap.cy;
    Stride = (Width + 7) / 8;

    Left = Position->ptl.x + Bits->ptlOrigin.x;
    Top = Position->ptl.y + Bits->ptlOrigin.y;
    Box.left = Left;
    Box.top = Top;
    Box.right = Left + Width;
    Box.bottom = Top + Height;
    Whole = W32kClipTextBox(Surface, Clip, &Box) && Rop2 == R2_COPYPEN;
    Mask = Surface->iBitmapFormat == BMF_32BPP ? MAXULONG : (1UL << W32kEngBitsPerPixel(Surface->iBitmapFormat)) - 1;

    for (Y = Box.top; Y < Box.bottom; Y++)
    {
        const BYTE *Row = Bits->aj + (SIZE_T)(Y - Top) * Stride;
        PULONG Line = (PULONG)((PUCHAR)Surface->pvScan0 + (LONG_PTR)Y * Surface->lDelta);

        for (X = Box.left; X < Box.right; X++)
        {
            if (!(Row[(X - Left) / 8] & (0x80 >> ((X - Left) & 7))))
                continue;
            if (!Whole)
                W32kPlotRop2(Surface, Clip, X, Y, Color, Rop2);
            else if (Surface->iBitmapFormat == BMF_32BPP)
                Line[X] = Color;
            else
                W32kEngPutPixel(Surface, X, Y, Color & Mask);
        }
    }
}

static
VOID
W32kMergeGrayGlyph(
    _Inout_ PUCHAR Coverage,
    _In_ const RECTL *Box,
    _In_ const GLYPHPOS *Position)
{
    LONG Width, Height, Left, Top, X, Y;
    SIZE_T Pitch = (SIZE_T)(Box->right - Box->left);
    GLYPHBITS *Bits;

    if (Position->pgdf == NULL || Position->pgdf->pgb == NULL)
        return;
    Bits = Position->pgdf->pgb;
    Width = Bits->sizlBitmap.cx;
    Height = Bits->sizlBitmap.cy;
    Left = Position->ptl.x + Bits->ptlOrigin.x;
    Top = Position->ptl.y + Bits->ptlOrigin.y;
    for (Y = max(0, Box->top - Top); Y < Height && Top + Y < Box->bottom; Y++)
    {
        const BYTE *Row = Bits->aj + (SIZE_T)Y * (SIZE_T)((Width + 1) / 2);
        PUCHAR Target = Coverage + (SIZE_T)(Top + Y - Box->top) * Pitch;

        for (X = max(0, Box->left - Left); X < Width && Left + X < Box->right; X++)
            Target[Left + X - Box->left] |= (X & 1) ? (Row[X / 2] & 0x0F) : (Row[X / 2] >> 4);
    }
}

/* The gray glyphs of a string are put together first and mixed with the surface once, their coverage ORed where
 * they overlap */
static
BOOLEAN
W32kDrawGrayGlyphs(
    _In_ SURFOBJ *Surface,
    _In_opt_ CLIPOBJ *Clip,
    _In_ STROBJ *StrObj,
    _In_ ULONG Color)
{
    RECTL Box = StrObj->rclBkGround;
    PGLYPHPOS Glyphs;
    PUCHAR Coverage, Pixel;
    ULONG Mixed[16], Background, MixedBackground = 0, Valid = 0, Count, Index;
    BOOLEAN More, Whole;
    LONG X, Y;

    Whole = W32kClipTextBox(Surface, Clip, &Box);
    if (Box.left >= Box.right || Box.top >= Box.bottom)
        return TRUE;

    Coverage = ExAllocatePoolZero(PagedPool, (SIZE_T)(Box.right - Box.left) * (SIZE_T)(Box.bottom - Box.top),
                                  W32K_TAG_DRAW);
    if (Coverage == NULL)
        return FALSE;
    STROBJ_vEnumStart(StrObj);
    do
    {
        More = STROBJ_bEnum(StrObj, &Count, &Glyphs) == TRUE;
        for (Index = 0; Index < Count; Index++)
            W32kMergeGrayGlyph(Coverage, &Box, &Glyphs[Index]);
    } while (More);

    Pixel = Coverage;
    for (Y = Box.top; Y < Box.bottom; Y++)
    {
        for (X = Box.left; X < Box.right; X++, Pixel++)
        {
            if (*Pixel == 0 || (!Whole && !W32kEngClipContains(Clip, X, Y)))
                continue;
            ASSERT(*Pixel < RTL_NUMBER_OF(Mixed));
            Background = W32kEngGetPixel(Surface, X, Y);
            /* Most text lies on one color: its mixtures are worked out once */
            if (Background != MixedBackground)
            {
                MixedBackground = Background;
                Valid = 0;
            }
            if (!(Valid & (1UL << *Pixel)))
            {
                Mixed[*Pixel] = W32kMixPixel(Surface, W32K_STRING_OF(StrObj)->Palette, Color, Background, *Pixel);
                Valid |= 1UL << *Pixel;
            }
            W32kEngPutPixel(Surface, X, Y, Mixed[*Pixel]);
        }
    }
    ExFreePoolWithTag(Coverage, W32K_TAG_DRAW);
    return TRUE;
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
    BOOLEAN More;

    if (Surface == NULL || StrObj == NULL || Surface->pvScan0 == NULL ||
        W32kEngBitsPerPixel(Surface->iBitmapFormat) == 0)
        return FALSE;

    if (Opaque != NULL && OpaqueBrush != NULL)
        W32kFillRect(Surface, Clip, OpaqueBrush, BrushOrigin, Opaque, R2_COPYPEN);

    /* FIXME: ClearType glyphs (FO_CLEARTYPE_X) are drawn from their coverage like FO_GRAY16 ones */
    Color = W32kEngBrushColor(Foreground, NULL, 0, 0);
    if (Font != NULL && (Font->flFontType & FO_GRAY16) != 0)
    {
        if (!W32kDrawGrayGlyphs(Surface, Clip, StrObj, Color))
            return FALSE;
    }
    else
    {
        STROBJ_vEnumStart(StrObj);
        do
        {
            More = STROBJ_bEnum(StrObj, &Count, &Glyphs) == TRUE;
            for (Index = 0; Index < Count; Index++)
                W32kDrawGlyph(Surface, Clip, &Glyphs[Index], Color, Mix & 0xFF);
        } while (More);
    }

    if (Extra != NULL && Foreground != NULL)
    {
        for (; Extra->left < Extra->right && Extra->top < Extra->bottom; Extra++)
            W32kFillRect(Surface, Clip, Foreground, BrushOrigin, Extra, Mix & 0xFF);
    }

    Surface->iUniq++;
    return TRUE;
}
