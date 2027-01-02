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

/* The first row is filled by doubling what it has, the others are copies of it */
static
VOID
W32kFillRows(
    _Out_ PUCHAR Line,
    _In_ LONG Delta,
    _In_ LONG Width,
    _In_ LONG Height,
    _In_ ULONG PixelBytes,
    _In_ ULONG Color)
{
    SIZE_T Bytes = (SIZE_T)Width * PixelBytes, Done;
    const UCHAR *First = Line;

    ASSERT(Width > 0 && Height > 0);
    ASSERT(PixelBytes >= 1 && PixelBytes <= 4);

    if (PixelBytes == 1 || (PixelBytes == 2 && (Color & 0xFF) == ((Color >> 8) & 0xFF)) ||
        (PixelBytes == 3 && (Color & 0xFFFFFF) == (Color & 0xFF) * 0x010101) ||
        (PixelBytes == 4 && Color == (Color & 0xFF) * 0x01010101))
    {
        for (; Height > 0; Height--, Line += Delta)
            RtlFillMemory(Line, Bytes, (UCHAR)Color);
        return;
    }
    for (Done = 0; Done < PixelBytes; Done++)
        Line[Done] = (UCHAR)(Color >> (Done * 8));
    for (; Done < Bytes; Done += min(Done, Bytes - Done))
        RtlCopyMemory(Line + Done, Line, min(Done, Bytes - Done));
    while (--Height > 0)
    {
        Line += Delta;
        RtlCopyMemory(Line, First, Bytes);
    }
}

/* The colors W32kEngBrushColor has for a run: the row of the pattern is read once and repeated */
W32K_PIXEL_LOOP
static
VOID
W32kBrushRun(
    _In_opt_ BRUSHOBJ *Brush,
    _In_opt_ const POINTL *Origin,
    _In_ LONG X,
    _In_ LONG Y,
    _In_ LONG Count,
    _Out_writes_(Count) PULONG Colors)
{
    PW32K_BRUSH Engine;
    SURFOBJ *Pattern;
    LONG Index, Width, First, Size;
    ULONG Solid = 0;

    Engine = Brush != NULL && Brush->iSolidColor == 0xFFFFFFFF ? W32K_BRUSH_OF(Brush) : NULL;
    Pattern = Engine != NULL ? Engine->Pattern : NULL;
    if (Pattern == NULL || Pattern->pvScan0 == NULL || Pattern->sizlBitmap.cx <= 0 || Pattern->sizlBitmap.cy <= 0)
    {
        if (Brush != NULL && Brush->iSolidColor != 0xFFFFFFFF)
            Solid = Brush->iSolidColor;
        for (Index = 0; Index < Count; Index++)
            Colors[Index] = Solid;
        return;
    }
    Width = Pattern->sizlBitmap.cx;
    First = W32kWrap(X - (Origin != NULL ? Origin->x : 0), Width);
    Y = W32kWrap(Y - (Origin != NULL ? Origin->y : 0), Pattern->sizlBitmap.cy);
    Size = min(Count, Width);
    Index = min(Size, Width - First);
    W32kEngReadRun(Pattern, First, Y, Index, Colors);
    if (Index < Size)
        W32kEngReadRun(Pattern, 0, Y, Size - Index, Colors + Index);
    if ((Engine->PatternXlate.XlateObj.flXlate & (XO_TABLE | XO_TO_MONO)) || Engine->PatternXlate.SourcePalette != NULL)
        W32kEngTranslateRun(&Engine->PatternXlate.XlateObj, Colors, Size);
    for (Index = Size; Index < Count; Index++)
        Colors[Index] = Colors[Index - Size];
}

/* W32kApplyRop3 for a run. The operands an operation does not use are not read. */
W32K_PIXEL_LOOP
static
VOID
W32kApplyRop3Run(
    _In_ UCHAR Rop3,
    _In_reads_(Count) const ULONG *Pattern,
    _In_reads_(Count) const ULONG *Source,
    _In_reads_(Count) const ULONG *Destination,
    _Out_writes_(Count) PULONG Result,
    _In_ LONG Count)
{
    ULONG Index, InvertPattern, InvertSource, InvertDestination;
    LONG Pixel;

    switch (Rop3)
    {
        case 0xCC: /* SRCCOPY */
            RtlCopyMemory(Result, Source, (SIZE_T)Count * sizeof(ULONG));
            return;
        case 0xF0: /* PATCOPY */
            RtlCopyMemory(Result, Pattern, (SIZE_T)Count * sizeof(ULONG));
            return;
        case 0x88: /* SRCAND */
            for (Pixel = 0; Pixel < Count; Pixel++)
                Result[Pixel] = Source[Pixel] & Destination[Pixel];
            return;
        case 0xEE: /* SRCPAINT */
            for (Pixel = 0; Pixel < Count; Pixel++)
                Result[Pixel] = Source[Pixel] | Destination[Pixel];
            return;
        case 0x66: /* SRCINVERT */
            for (Pixel = 0; Pixel < Count; Pixel++)
                Result[Pixel] = Source[Pixel] ^ Destination[Pixel];
            return;
        case 0x5A: /* PATINVERT */
            for (Pixel = 0; Pixel < Count; Pixel++)
                Result[Pixel] = Pattern[Pixel] ^ Destination[Pixel];
            return;
        case 0x55: /* DSTINVERT */
            for (Pixel = 0; Pixel < Count; Pixel++)
                Result[Pixel] = ~Destination[Pixel];
            return;
    }
    RtlZeroMemory(Result, (SIZE_T)Count * sizeof(ULONG));
    for (Index = 0; Index < 8; Index++)
    {
        if (!(Rop3 & (1 << Index)))
            continue;
        InvertPattern = (Index & 4) ? 0 : MAXULONG;
        InvertSource = (Index & 2) ? 0 : MAXULONG;
        InvertDestination = (Index & 1) ? 0 : MAXULONG;
        for (Pixel = 0; Pixel < Count; Pixel++)
        {
            Result[Pixel] |= (Pattern[Pixel] ^ InvertPattern) & (Source[Pixel] ^ InvertSource) &
                             (Destination[Pixel] ^ InvertDestination);
        }
    }
}

/* The operations of one operand with a 32 bpp target, in place */
W32K_PIXEL_LOOP
static
BOOLEAN
W32kCombineRun(
    _In_ UCHAR Rop3,
    _Inout_updates_(Count) PULONG Target,
    _In_reads_(Count) const ULONG *Operand,
    _In_ LONG Count)
{
    LONG Index;

    switch (Rop3)
    {
        case 0x88: /* SRCAND */
            for (Index = 0; Index < Count; Index++)
                Target[Index] &= Operand[Index];
            return TRUE;
        case 0xEE: /* SRCPAINT */
            for (Index = 0; Index < Count; Index++)
                Target[Index] |= Operand[Index];
            return TRUE;
        case 0x66: /* SRCINVERT */
        case 0x5A: /* PATINVERT */
            for (Index = 0; Index < Count; Index++)
                Target[Index] ^= Operand[Index];
            return TRUE;
        case 0x55: /* DSTINVERT */
            for (Index = 0; Index < Count; Index++)
                Target[Index] = ~Target[Index];
            return TRUE;
    }
    return FALSE;
}

/* A monochrome source in two colors on a 32 bpp target: every four of its pixels are one of sixteen groups */
W32K_PIXEL_LOOP
static
VOID
W32kExpandMonoRows(
    _In_ SURFOBJ *Target,
    _In_ SURFOBJ *Source,
    _In_ const RECTL *Rect,
    _In_ LONG SourceX,
    _In_ LONG SourceY,
    _In_reads_(2) const ULONG *Colors)
{
    ULONG Groups[16][4], Index, Bit;
    LONG Width = Rect->right - Rect->left, X, Y;

    ASSERT(Source->iBitmapFormat == BMF_1BPP && Target->iBitmapFormat == BMF_32BPP);
    ASSERT(SourceX >= 0 && SourceX <= Source->sizlBitmap.cx - Width);

    for (Index = 0; Index < 16; Index++)
        for (Bit = 0; Bit < 4; Bit++)
            Groups[Index][Bit] = Colors[(Index >> (3 - Bit)) & 1];
    for (Y = Rect->top; Y < Rect->bottom; Y++)
    {
        PULONG Line = (PULONG)((PUCHAR)Target->pvScan0 + (LONG_PTR)Y * Target->lDelta) + Rect->left;
        const UCHAR *Row = (const UCHAR *)Source->pvScan0 + (LONG_PTR)(SourceY + Y - Rect->top) * Source->lDelta;

        for (X = 0; X < Width && ((SourceX + X) & 7) != 0; X++)
            Line[X] = Colors[(Row[(SourceX + X) >> 3] >> (7 - ((SourceX + X) & 7))) & 1];
        for (; X <= Width - 8; X += 8)
        {
            const ULONG *High = Groups[Row[(SourceX + X) >> 3] >> 4], *Low = Groups[Row[(SourceX + X) >> 3] & 0x0F];

            for (Bit = 0; Bit < 4; Bit++)
            {
                Line[X + Bit] = High[Bit];
                Line[X + 4 + Bit] = Low[Bit];
            }
        }
        for (; X < Width; X++)
            Line[X] = Colors[(Row[(SourceX + X) >> 3] >> (7 - ((SourceX + X) & 7))) & 1];
    }
}

/* One run of a blit. All of it is read before any of it is written, so a source on the same row may overlap it. */
W32K_PIXEL_LOOP
static
VOID
W32kBltRun(
    _In_ SURFOBJ *Target,
    _In_opt_ SURFOBJ *Source,
    _In_opt_ SURFOBJ *Mask,
    _In_opt_ XLATEOBJ *Xlate,
    _In_ LONG X,
    _In_ LONG Y,
    _In_ LONG SourceX,
    _In_ LONG SourceY,
    _In_ LONG MaskX,
    _In_ LONG MaskY,
    _In_ LONG Count,
    _In_opt_ BRUSHOBJ *Brush,
    _In_opt_ const POINTL *BrushOrigin,
    _In_ UCHAR Foreground,
    _In_ UCHAR Background)
{
    ULONG Patterns[W32K_ENG_RUN], Sources[W32K_ENG_RUN], Destinations[W32K_ENG_RUN], Results[W32K_ENG_RUN];
    LONG Index;

    ASSERT(Count > 0 && Count <= W32K_ENG_RUN);

    if (Mask == NULL && Foreground == W32K_ROP3_SRCCOPY && Source != NULL)
    {
        W32kEngReadRun(Source, SourceX, SourceY, Count, Sources);
        W32kEngTranslateRun(Xlate, Sources, Count);
        W32kEngWriteRun(Target, X, Y, Count, Sources);
        return;
    }
    if (Mask == NULL && Foreground == W32K_ROP3_PATCOPY)
    {
        W32kBrushRun(Brush, BrushOrigin, X, Y, Count, Patterns);
        W32kEngWriteRun(Target, X, Y, Count, Patterns);
        return;
    }
    if (Mask == NULL && Target->iBitmapFormat == BMF_32BPP && (Source != NULL || !W32kRopUsesSource(Foreground)))
    {
        PULONG Line = (PULONG)((PUCHAR)Target->pvScan0 + (LONG_PTR)Y * Target->lDelta) + X;

        if (Foreground == 0x5A)
        {
            W32kBrushRun(Brush, BrushOrigin, X, Y, Count, Sources);
        }
        else if (Foreground == 0x88 || Foreground == 0xEE || Foreground == 0x66)
        {
            W32kEngReadRun(Source, SourceX, SourceY, Count, Sources);
            W32kEngTranslateRun(Xlate, Sources, Count);
        }
        if (W32kCombineRun(Foreground, Line, Sources, Count))
            return;
    }
    if (W32kRopUsesPattern(Foreground) || (Mask != NULL && W32kRopUsesPattern(Background)))
        W32kBrushRun(Brush, BrushOrigin, X, Y, Count, Patterns);
    else
        RtlZeroMemory(Patterns, (SIZE_T)Count * sizeof(ULONG));
    if (Source != NULL && (W32kRopUsesSource(Foreground) || (Mask != NULL && W32kRopUsesSource(Background))))
    {
        W32kEngReadRun(Source, SourceX, SourceY, Count, Sources);
        W32kEngTranslateRun(Xlate, Sources, Count);
    }
    else
    {
        RtlZeroMemory(Sources, (SIZE_T)Count * sizeof(ULONG));
    }
    W32kEngReadRun(Target, X, Y, Count, Destinations);
    W32kApplyRop3Run(Foreground, Patterns, Sources, Destinations, Results, Count);
    if (Mask != NULL)
    {
        ULONG Second[W32K_ENG_RUN];

        W32kApplyRop3Run(Background, Patterns, Sources, Destinations, Second, Count);
        W32kEngReadRun(Mask, MaskX, MaskY, Count, Patterns);
        for (Index = 0; Index < Count; Index++)
            Results[Index] = Patterns[Index] != 0 ? Results[Index] : Second[Index];
    }
    W32kEngWriteRun(Target, X, Y, Count, Results);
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
    LONG Row, Column, Count, X, Y;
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

        if (Foreground == W32K_ROP3_SRCCOPY && Source != NULL && Xlate != NULL && (Xlate->flXlate & XO_TABLE) &&
            Xlate->cEntries == 2 && Source->iBitmapFormat == BMF_1BPP && Target->iBitmapFormat == BMF_32BPP)
        {
            W32kExpandMonoRows(Target, Source, Rect, SourceX, SourceY, Xlate->pulXlate);
            return;
        }

        if (Foreground == W32K_ROP3_BLACKNESS || Foreground == W32K_ROP3_WHITENESS ||
            (Foreground == W32K_ROP3_PATCOPY && Brush != NULL && Brush->iSolidColor != 0xFFFFFFFF))
        {
            ULONG Color = Foreground == W32K_ROP3_BLACKNESS ? 0 :
                          Foreground == W32K_ROP3_WHITENESS ? MAXULONG : Brush->iSolidColor;

            W32kFillRows((PUCHAR)Target->pvScan0 + (LONG_PTR)Rect->top * Target->lDelta + (SIZE_T)Rect->left * (Bits / 8),
                         Target->lDelta, Width, Height, Bits / 8, Color);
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

    if (Foreground == Background)
        Mask = NULL;
    if (Brush == NULL || Brush->iSolidColor != 0xFFFFFFFF || W32K_BRUSH_OF(Brush)->PatternMask == NULL ||
        (!W32kRopUsesPattern(Foreground) && !W32kRopUsesPattern(Background)))
    {
        LONG Repeat = MAXLONG;

        /* A pattern that covers the target comes back after its own height */
        if (Mask == NULL && Foreground == W32K_ROP3_PATCOPY && Bits >= 8 && !BottomUp && Brush != NULL &&
            W32K_BRUSH_OF(Brush)->Pattern != NULL && W32K_BRUSH_OF(Brush)->Pattern->sizlBitmap.cy > 0)
        {
            Repeat = W32K_BRUSH_OF(Brush)->Pattern->sizlBitmap.cy;
        }
        for (Row = 0; Row < Height; Row++)
        {
            Y = BottomUp ? Height - 1 - Row : Row;
            if (Row >= Repeat)
            {
                PUCHAR Line = (PUCHAR)Target->pvScan0 + (LONG_PTR)(Rect->top + Row) * Target->lDelta +
                              (SIZE_T)Rect->left * (Bits / 8);

                RtlCopyMemory(Line, Line - (LONG_PTR)Repeat * Target->lDelta, (SIZE_T)Width * (Bits / 8));
                continue;
            }
            for (Column = 0; Column < Width; Column += Count)
            {
                Count = min(Width - Column, W32K_ENG_RUN);
                X = RightToLeft ? Width - Column - Count : Column;
                W32kBltRun(Target, Source, Mask, Xlate, Rect->left + X, Rect->top + Y, SourceX + X, SourceY + Y,
                           MaskX + X, MaskY + Y, Count, Brush, BrushOrigin, Foreground, Background);
            }
        }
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
