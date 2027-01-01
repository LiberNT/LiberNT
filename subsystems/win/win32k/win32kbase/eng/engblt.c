/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GDI engine block transfers with raster operations, and brush objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "engp.h"

#define W32K_ROP3_SRCCOPY 0xCC
#define W32K_ROP3_PATCOPY 0xF0
#define W32K_ROP3_BLACKNESS 0x00
#define W32K_ROP3_WHITENESS 0xFF
#define W32K_ROP4_SRCCOPY 0xCCCC

static
BOOLEAN
W32kRopUsesSource(
    _In_ UCHAR Rop3)
{
    return (((Rop3 >> 2) ^ Rop3) & 0x33) != 0;
}

static
BOOLEAN
W32kRopUsesPattern(
    _In_ UCHAR Rop3)
{
    return (((Rop3 >> 4) ^ Rop3) & 0x0F) != 0;
}

static
ULONG
W32kApplyRop3(
    _In_ UCHAR Rop3,
    _In_ ULONG Pattern,
    _In_ ULONG Source,
    _In_ ULONG Destination)
{
    ULONG Result = 0;
    ULONG Index;

    for (Index = 0; Index < 8; Index++)
    {
        if (Rop3 & (1 << Index))
        {
            Result |= ((Index & 4) ? Pattern : ~Pattern) & ((Index & 2) ? Source : ~Source) &
                      ((Index & 1) ? Destination : ~Destination);
        }
    }
    return Result;
}

static
ULONG
W32kFormatMask(
    _In_ ULONG Format)
{
    ULONG Bits = W32kEngBitsPerPixel(Format);

    return Bits >= 32 ? MAXULONG : (1UL << Bits) - 1;
}

static
LONG
W32kWrap(
    _In_ LONG Value,
    _In_ LONG Modulus)
{
    LONG Result;

    ASSERT(Modulus > 0);
    Result = Value % Modulus;
    return Result < 0 ? Result + Modulus : Result;
}

ULONG
NTAPI
W32kEngBrushColor(
    _In_opt_ BRUSHOBJ *Brush,
    _In_opt_ const POINTL *Origin,
    _In_ LONG X,
    _In_ LONG Y)
{
    PW32K_BRUSH Engine;
    SURFOBJ *Pattern;
    ULONG Color;
    LONG OriginX = Origin != NULL ? Origin->x : 0;
    LONG OriginY = Origin != NULL ? Origin->y : 0;

    if (Brush == NULL)
        return 0;
    if (Brush->iSolidColor != 0xFFFFFFFF)
        return Brush->iSolidColor;

    Engine = W32K_BRUSH_OF(Brush);
    Pattern = Engine->Pattern;
    if (Pattern == NULL || Pattern->pvScan0 == NULL || Pattern->sizlBitmap.cx <= 0 || Pattern->sizlBitmap.cy <= 0)
        return 0;
    Color = W32kEngGetPixel(Pattern, W32kWrap(X - OriginX, Pattern->sizlBitmap.cx),
                            W32kWrap(Y - OriginY, Pattern->sizlBitmap.cy));
    if ((Engine->PatternXlate.XlateObj.flXlate & (XO_TABLE | XO_TO_MONO)) || Engine->PatternXlate.SourcePalette != NULL)
        Color = W32kEngTranslate(&Engine->PatternXlate.XlateObj, Color);
    return Color;
}

/* A brush realized with a mask leaves the target under the zero bits of the mask */
BOOLEAN
NTAPI
W32kEngBrushTransparent(
    _In_opt_ BRUSHOBJ *Brush,
    _In_opt_ const POINTL *Origin,
    _In_ LONG X,
    _In_ LONG Y)
{
    SURFOBJ *Mask;
    LONG OriginX = Origin != NULL ? Origin->x : 0;
    LONG OriginY = Origin != NULL ? Origin->y : 0;

    if (Brush == NULL || Brush->iSolidColor != 0xFFFFFFFF)
        return FALSE;
    Mask = W32K_BRUSH_OF(Brush)->PatternMask;
    if (Mask == NULL)
        return FALSE;
    ASSERT(Mask->iBitmapFormat == BMF_1BPP);
    ASSERT(Mask->pvScan0 != NULL);
    ASSERT(Mask->sizlBitmap.cx > 0);
    ASSERT(Mask->sizlBitmap.cy > 0);
    return W32kEngGetPixel(Mask, W32kWrap(X - OriginX, Mask->sizlBitmap.cx),
                           W32kWrap(Y - OriginY, Mask->sizlBitmap.cy)) == 0;
}

static
BOOLEAN
W32kIsEngineBitmap(
    _In_opt_ SURFOBJ *Surface)
{
    return Surface != NULL && Surface->pvScan0 != NULL && W32kEngBitsPerPixel(Surface->iBitmapFormat) != 0;
}

static
BOOLEAN
W32kClipToSurface(
    _Inout_ PRECTL Rect,
    _Inout_ PLONG SourceX,
    _Inout_ PLONG SourceY,
    _In_ const SIZEL *SourceSize)
{
    LONG Shift;

    if (*SourceX < 0)
    {
        Rect->left -= *SourceX;
        *SourceX = 0;
    }
    if (*SourceY < 0)
    {
        Rect->top -= *SourceY;
        *SourceY = 0;
    }
    Shift = *SourceX + (Rect->right - Rect->left) - SourceSize->cx;
    if (Shift > 0)
        Rect->right -= Shift;
    Shift = *SourceY + (Rect->bottom - Rect->top) - SourceSize->cy;
    if (Shift > 0)
        Rect->bottom -= Shift;
    return Rect->left < Rect->right && Rect->top < Rect->bottom;
}

static
VOID
W32kFillMonoRect(
    _In_ SURFOBJ *Target,
    _In_ const RECTL *Rect,
    _In_ BOOLEAN Set)
{
    LONG First = Rect->left >> 3, Last = (Rect->right - 1) >> 3, Row;
    UCHAR FirstBits = (UCHAR)(0xFF >> (Rect->left & 7));
    UCHAR LastBits = (UCHAR)(0xFF << (7 - ((Rect->right - 1) & 7)));

    if (First == Last)
        FirstBits &= LastBits;
    for (Row = Rect->top; Row < Rect->bottom; Row++)
    {
        PUCHAR Line = (PUCHAR)Target->pvScan0 + (LONG_PTR)Row * Target->lDelta;

        Line[First] = Set ? (Line[First] | FirstBits) : (Line[First] & ~FirstBits);
        if (First == Last)
            continue;
        if (Last - First > 1)
            RtlFillMemory(Line + First + 1, Last - First - 1, Set ? 0xFF : 0);
        Line[Last] = Set ? (Line[Last] | LastBits) : (Line[Last] & ~LastBits);
    }
}

static
VOID
W32kBltRect(
    _In_ SURFOBJ *Target,
    _In_opt_ SURFOBJ *Source,
    _In_opt_ SURFOBJ *Mask,
    _In_opt_ XLATEOBJ *Xlate,
    _In_ const RECTL *Rect,
    _In_ LONG SourceX,
    _In_ LONG SourceY,
    _In_ LONG MaskX,
    _In_ LONG MaskY,
    _In_opt_ BRUSHOBJ *Brush,
    _In_opt_ const POINTL *BrushOrigin,
    _In_ ROP4 Rop4,
    _In_ BOOLEAN BottomUp,
    _In_ BOOLEAN RightToLeft)
{
    UCHAR Foreground = (UCHAR)(Rop4 & 0xFF);
    UCHAR Background = (UCHAR)((Rop4 >> 8) & 0xFF);
    ULONG TargetMask = W32kFormatMask(Target->iBitmapFormat);
    ULONG Bits = W32kEngBitsPerPixel(Target->iBitmapFormat);
    LONG Width = Rect->right - Rect->left;
    LONG Height = Rect->bottom - Rect->top;
    LONG Row, Column, X, Y;
    BOOLEAN TrivialXlate = Xlate == NULL || (Xlate->flXlate & XO_TRIVIAL);

    ASSERT(Width > 0 && Height > 0);

    if (Mask == NULL && Foreground == Background && Bits >= 8)
    {
        if (Foreground == W32K_ROP3_SRCCOPY && Source != NULL && TrivialXlate &&
            Source->iBitmapFormat == Target->iBitmapFormat)
        {
            SIZE_T Bytes = (SIZE_T)Width * (Bits / 8);

            for (Row = 0; Row < Height; Row++)
            {
                Y = BottomUp ? Height - 1 - Row : Row;
                RtlMoveMemory((PUCHAR)Target->pvScan0 + (LONG_PTR)(Rect->top + Y) * Target->lDelta +
                                  (SIZE_T)Rect->left * (Bits / 8),
                              (PUCHAR)Source->pvScan0 + (LONG_PTR)(SourceY + Y) * Source->lDelta +
                                  (SIZE_T)SourceX * (Bits / 8),
                              Bytes);
            }
            return;
        }

        if (Bits == 32 && (Foreground == W32K_ROP3_BLACKNESS || Foreground == W32K_ROP3_WHITENESS ||
                           (Foreground == W32K_ROP3_PATCOPY && Brush != NULL && Brush->iSolidColor != 0xFFFFFFFF)))
        {
            ULONG Color = Foreground == W32K_ROP3_BLACKNESS ? 0 :
                          Foreground == W32K_ROP3_WHITENESS ? MAXULONG : Brush->iSolidColor;

            for (Row = 0; Row < Height; Row++)
            {
                PULONG Line = (PULONG)((PUCHAR)Target->pvScan0 + (LONG_PTR)(Rect->top + Row) * Target->lDelta) +
                              Rect->left;

                for (Column = 0; Column < Width; Column++)
                    Line[Column] = Color;
            }
            return;
        }
    }

    if (Mask == NULL && Foreground == Background && Bits == 1 &&
        (Foreground == W32K_ROP3_BLACKNESS || Foreground == W32K_ROP3_WHITENESS ||
         (Foreground == W32K_ROP3_PATCOPY && Brush != NULL && Brush->iSolidColor != 0xFFFFFFFF)))
    {
        W32kFillMonoRect(Target, Rect, Foreground == W32K_ROP3_WHITENESS ||
                                           (Foreground == W32K_ROP3_PATCOPY && (Brush->iSolidColor & 1)));
        return;
    }

    for (Row = 0; Row < Height; Row++)
    {
        Y = BottomUp ? Height - 1 - Row : Row;
        for (Column = 0; Column < Width; Column++)
        {
            UCHAR Rop3 = Foreground;
            ULONG Pattern = 0, SourceColor = 0, Destination, Result;

            X = RightToLeft ? Width - 1 - Column : Column;
            if (Mask != NULL && Foreground != Background && W32kEngGetPixel(Mask, MaskX + X, MaskY + Y) == 0)
                Rop3 = Background;
            if (W32kRopUsesPattern(Rop3))
            {
                if (W32kEngBrushTransparent(Brush, BrushOrigin, Rect->left + X, Rect->top + Y))
                    continue;
                Pattern = W32kEngBrushColor(Brush, BrushOrigin, Rect->left + X, Rect->top + Y);
            }
            if (W32kRopUsesSource(Rop3) && Source != NULL)
                SourceColor = W32kEngTranslate(Xlate, W32kEngGetPixel(Source, SourceX + X, SourceY + Y));
            Destination = W32kEngGetPixel(Target, Rect->left + X, Rect->top + Y);
            Result = W32kApplyRop3(Rop3, Pattern, SourceColor, Destination) & TargetMask;
            W32kEngPutPixel(Target, Rect->left + X, Rect->top + Y, Result);
        }
    }
}

ULONG
NTAPI
W32kEngRop2ToRop3(
    _In_ ULONG Rop2)
{
    ULONG Table = (Rop2 - 1) & 0x0F;
    ULONG Rop3 = 0;
    ULONG Index;

    for (Index = 0; Index < 8; Index++)
    {
        ULONG Pattern = (Index >> 2) & 1;
        ULONG Destination = Index & 1;

        if ((Table >> (Pattern * 2 + Destination)) & 1)
            Rop3 |= 1UL << Index;
    }
    return Rop3;
}

ENGAPI
BOOL
APIENTRY
EngBitBlt(
    _Inout_ SURFOBJ *Target,
    _In_opt_ SURFOBJ *Source,
    _In_opt_ SURFOBJ *Mask,
    _In_opt_ CLIPOBJ *Clip,
    _In_opt_ XLATEOBJ *Xlate,
    _In_ RECTL *TargetRect,
    _In_opt_ POINTL *SourcePoint,
    _In_opt_ POINTL *MaskPoint,
    _In_opt_ BRUSHOBJ *Brush,
    _In_opt_ POINTL *BrushOrigin,
    _In_ ROP4 Rop4)
{
    UCHAR Foreground = (UCHAR)(Rop4 & 0xFF);
    UCHAR Background = (UCHAR)((Rop4 >> 8) & 0xFF);
    BOOLEAN UsesSource = W32kRopUsesSource(Foreground) || W32kRopUsesSource(Background);
    BOOLEAN UsesMask = Foreground != Background;
    BOOLEAN BottomUp = FALSE, RightToLeft = FALSE;
    RECTL Bounds, Rect, Ordered;
    ULONG State = 0, Direction = CD_RIGHTDOWN;
    SIZEL TargetSize;

    if (Target == NULL || TargetRect == NULL || !W32kIsEngineBitmap(Target))
    {
        /* FIXME: device-managed surfaces without bits are not drawn through a temporary bitmap */
        return FALSE;
    }
    if (UsesSource && (SourcePoint == NULL || !W32kIsEngineBitmap(Source)))
        return FALSE;
    if (!UsesSource)
        Source = NULL;
    if (UsesMask && Mask != NULL && (MaskPoint == NULL || Mask->iBitmapFormat != BMF_1BPP || Mask->pvScan0 == NULL))
        return FALSE;
    if (!UsesMask)
        Mask = NULL;
    /* FIXME: a ROP4 that needs a mask but gets none applies its foreground ROP3 everywhere */

    Ordered = *TargetRect;
    if (Ordered.left > Ordered.right)
    {
        LONG Swap = Ordered.left;

        Ordered.left = Ordered.right;
        Ordered.right = Swap;
    }
    if (Ordered.top > Ordered.bottom)
    {
        LONG Swap = Ordered.top;

        Ordered.top = Ordered.bottom;
        Ordered.bottom = Swap;
    }

    TargetSize = Target->sizlBitmap;
    Bounds.left = 0;
    Bounds.top = 0;
    Bounds.right = TargetSize.cx;
    Bounds.bottom = TargetSize.cy;
    if (!W32kEngIntersectRect(&Bounds, &Bounds, &Ordered))
        return TRUE;

    if (Source != NULL && Source->pvScan0 == Target->pvScan0)
    {
        BottomUp = Ordered.top > SourcePoint->y;
        RightToLeft = Ordered.top == SourcePoint->y && Ordered.left > SourcePoint->x;
        /* The pieces of a clip region are copied in an order in which none overwrites what another one still reads */
        Direction = (BottomUp ? CD_RIGHTUP : CD_RIGHTDOWN) | (Ordered.left > SourcePoint->x ? CD_LEFTDOWN : CD_RIGHTDOWN);
        C_ASSERT((CD_RIGHTUP | CD_LEFTDOWN) == CD_LEFTUP);
        C_ASSERT(CD_RIGHTDOWN == 0);
    }

    while (W32kEngClipNext(Clip, &Bounds, Direction, &State, &Rect))
    {
        LONG SourceX = 0, SourceY = 0, MaskX = 0, MaskY = 0;
        LONG Left, Top;

        if (Source != NULL)
        {
            SourceX = SourcePoint->x + (Rect.left - Ordered.left);
            SourceY = SourcePoint->y + (Rect.top - Ordered.top);
            if (!W32kClipToSurface(&Rect, &SourceX, &SourceY, &Source->sizlBitmap))
                continue;
        }
        Left = Rect.left;
        Top = Rect.top;
        if (Mask != NULL)
        {
            MaskX = MaskPoint->x + (Rect.left - Ordered.left);
            MaskY = MaskPoint->y + (Rect.top - Ordered.top);
            if (!W32kClipToSurface(&Rect, &MaskX, &MaskY, &Mask->sizlBitmap))
                continue;
            if (Source != NULL)
            {
                SourceX += Rect.left - Left;
                SourceY += Rect.top - Top;
            }
        }

        W32kBltRect(Target, Source, Mask, Xlate, &Rect, SourceX, SourceY, MaskX, MaskY, Brush, BrushOrigin, Rop4,
                    BottomUp, RightToLeft);
    }

    Target->iUniq++;
    return TRUE;
}

ENGAPI
BOOL
APIENTRY
EngCopyBits(
    _In_ SURFOBJ *Target,
    _In_ SURFOBJ *Source,
    _In_opt_ CLIPOBJ *Clip,
    _In_opt_ XLATEOBJ *Xlate,
    _In_ __in_data_source(USER_MODE) RECTL *TargetRect,
    _In_ __in_data_source(USER_MODE) POINTL *SourcePoint)
{
    return EngBitBlt(Target, Source, NULL, Clip, Xlate, TargetRect, SourcePoint, NULL, NULL, NULL, W32K_ROP4_SRCCOPY);
}

ENGAPI
BOOL
APIENTRY
EngEraseSurface(
    _In_ SURFOBJ *Target,
    _In_ RECTL *Rect,
    _In_ ULONG Color)
{
    W32K_BRUSH Brush;

    RtlZeroMemory(&Brush, sizeof(Brush));
    Brush.BrushObj.iSolidColor = Color;
    return EngBitBlt(Target, NULL, NULL, NULL, NULL, Rect, NULL, NULL, &Brush.BrushObj, NULL,
                     (W32K_ROP3_PATCOPY << 8) | W32K_ROP3_PATCOPY);
}

ENGAPI
PVOID
APIENTRY
BRUSHOBJ_pvAllocRbrush(
    _In_ BRUSHOBJ *Brush,
    _In_ ULONG Size)
{
    PW32K_BRUSH Engine;

    if (Brush == NULL || Size == 0)
        return NULL;
    Engine = W32K_BRUSH_OF(Brush);
    if (Engine->Realized != NULL)
        ExFreePoolWithTag(Engine->Realized, W32K_TAG_ENGINE);
    Engine->Realized = ExAllocatePoolZero(PagedPool, Size, W32K_TAG_ENGINE);
    Engine->RealizedSize = Engine->Realized != NULL ? Size : 0;
    Brush->pvRbrush = Engine->Realized;
    return Engine->Realized;
}

ENGAPI
PVOID
APIENTRY
BRUSHOBJ_pvGetRbrush(
    _In_ BRUSHOBJ *Brush)
{
    if (Brush == NULL)
        return NULL;
    /* TODO: a brush not yet realized is not handed to the driver's DrvRealizeBrush */
    return Brush->pvRbrush;
}

ENGAPI
ULONG
APIENTRY
BRUSHOBJ_ulGetBrushColor(
    _In_ BRUSHOBJ *Brush)
{
    if (Brush == NULL || Brush->iSolidColor == 0xFFFFFFFF)
        return 0xFFFFFFFF;
    return W32K_BRUSH_OF(Brush)->Rgb;
}

ENGAPI
HANDLE
APIENTRY
BRUSHOBJ_hGetColorTransform(
    _In_ BRUSHOBJ *Brush)
{
    UNREFERENCED_PARAMETER(Brush);
    return NULL;
}
