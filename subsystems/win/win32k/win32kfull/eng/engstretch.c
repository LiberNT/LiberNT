/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GDI engine stretching, transparent and alpha blits, gradients and parallelograms
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "engfullp.h"

typedef struct _W32K_STRETCH
{
    RECTL Target;
    LONG SourceLeft;
    LONG SourceTop;
    LONG SourceWidth;
    LONG SourceHeight;
    BOOLEAN MirrorX;
    BOOLEAN MirrorY;
} W32K_STRETCH, *PW32K_STRETCH;

static
BOOLEAN
W32kIsDrawable(
    _In_opt_ SURFOBJ *Surface)
{
    return Surface != NULL && Surface->pvScan0 != NULL && W32kEngBitsPerPixel(Surface->iBitmapFormat) != 0;
}

static
BOOLEAN
W32kPrepareStretch(
    _In_ const RECTL *Target,
    _In_ const RECTL *Source,
    _Out_ PW32K_STRETCH Stretch)
{
    BOOLEAN TargetFlipX = Target->left > Target->right, TargetFlipY = Target->top > Target->bottom;
    BOOLEAN SourceFlipX = Source->left > Source->right, SourceFlipY = Source->top > Source->bottom;

    Stretch->Target.left = min(Target->left, Target->right);
    Stretch->Target.right = max(Target->left, Target->right);
    Stretch->Target.top = min(Target->top, Target->bottom);
    Stretch->Target.bottom = max(Target->top, Target->bottom);
    Stretch->SourceLeft = min(Source->left, Source->right);
    Stretch->SourceTop = min(Source->top, Source->bottom);
    Stretch->SourceWidth = max(Source->left, Source->right) - Stretch->SourceLeft;
    Stretch->SourceHeight = max(Source->top, Source->bottom) - Stretch->SourceTop;
    Stretch->MirrorX = TargetFlipX != SourceFlipX;
    Stretch->MirrorY = TargetFlipY != SourceFlipY;
    return Stretch->Target.left < Stretch->Target.right && Stretch->Target.top < Stretch->Target.bottom &&
           Stretch->SourceWidth > 0 && Stretch->SourceHeight > 0;
}

/* The source pixels of one target column or row, counted from the first source pixel of the axis */
typedef struct _W32K_STRETCH_CELL
{
    LONG Sample;
    LONG First;
    LONG Last;
    USHORT FirstWeight;
    USHORT LastWeight;
} W32K_STRETCH_CELL, *PW32K_STRETCH_CELL;

#define W32K_CELL_WEIGHT 4096

static
LONG
W32kStretchSample(
    _In_ LONG Index,
    _In_ LONG SourceSize,
    _In_ LONG TargetSize,
    _In_ BOOLEAN Mirror,
    _In_ BOOLEAN Dib)
{
    LONG Sample = (LONG)(((2 * (LONGLONG)Index + 1) * SourceSize) / (2 * (LONGLONG)TargetSize));

    if (Mirror)
        return SourceSize - 1 - Sample;
    if (!Dib && (TargetSize - SourceSize == 1 || SourceSize - TargetSize == 1))
        return min(Index, SourceSize - 1);
    return Sample;
}

static
VOID
W32kCombineCell(
    _In_ LONG Index,
    _In_ LONG SourceSize,
    _In_ LONG TargetSize,
    _In_ BOOLEAN Mirror,
    _In_ BOOLEAN Dib,
    _Inout_ PW32K_STRETCH_CELL Cell)
{
    LONG Even = Mirror ? TargetSize - 1 - Index : Index;

    ASSERT(TargetSize < SourceSize);
    if (Dib)
    {
        Cell->First = (LONG)(((LONGLONG)Even * SourceSize) / TargetSize);
        Cell->Last = (LONG)((((LONGLONG)Even + 1) * SourceSize) / TargetSize);
    }
    else if (Mirror)
    {
        Cell->First = W32kStretchSample(Index, SourceSize, TargetSize, TRUE, FALSE);
        Cell->Last = Index != 0 ? W32kStretchSample(Index - 1, SourceSize, TargetSize, TRUE, FALSE) : SourceSize;
    }
    else
    {
        Cell->First = Index != 0 ? W32kStretchSample(Index - 1, SourceSize, TargetSize, FALSE, FALSE) + 1 : 0;
        Cell->Last = W32kStretchSample(Index, SourceSize, TargetSize, FALSE, FALSE) + 1;
    }
    ASSERT(Cell->First >= 0);
    ASSERT(Cell->First < Cell->Last);
    ASSERT(Cell->Last <= SourceSize);
}

static
VOID
W32kHalftoneCell(
    _In_ LONG Index,
    _In_ LONG SourceSize,
    _In_ LONG TargetSize,
    _In_ BOOLEAN Mirror,
    _Inout_ PW32K_STRETCH_CELL Cell)
{
    LONGLONG Start, End;
    LONG Even = Mirror ? TargetSize - 1 - Index : Index;

    Start = ((LONGLONG)Even * SourceSize * W32K_CELL_WEIGHT) / TargetSize;
    Cell->First = (LONG)(Start / W32K_CELL_WEIGHT);
    if (TargetSize >= SourceSize)
    {
        Cell->LastWeight = (USHORT)(Start % W32K_CELL_WEIGHT);
        Cell->FirstWeight = (USHORT)(W32K_CELL_WEIGHT - Cell->LastWeight);
        if (Cell->LastWeight == 0 || Cell->First == SourceSize - 1)
        {
            Cell->Last = Cell->First + 1;
            Cell->FirstWeight = W32K_CELL_WEIGHT;
        }
        else
        {
            Cell->Last = Cell->First + 2;
        }
        return;
    }
    End = (((LONGLONG)Even + 1) * SourceSize * W32K_CELL_WEIGHT) / TargetSize;
    ASSERT(End > Start);
    Cell->FirstWeight = (USHORT)(W32K_CELL_WEIGHT - Start % W32K_CELL_WEIGHT);
    Cell->LastWeight = (USHORT)(End % W32K_CELL_WEIGHT);
    Cell->Last = (LONG)(End / W32K_CELL_WEIGHT) + (Cell->LastWeight != 0);
    if (Cell->LastWeight == 0)
        Cell->LastWeight = W32K_CELL_WEIGHT;
    ASSERT(Cell->Last <= SourceSize);
}

typedef enum _W32K_STRETCH_KIND
{
    W32kStretchPoint,
    W32kStretchCombine,
    W32kStretchHalftone
} W32K_STRETCH_KIND;

static
VOID
W32kStretchAxis(
    _Out_writes_(Count) PW32K_STRETCH_CELL Cells,
    _In_ LONG Count,
    _In_ LONG Skipped,
    _In_ LONG SourceStart,
    _In_ LONG SourceSize,
    _In_ LONG TargetSize,
    _In_ BOOLEAN Mirror,
    _In_ BOOLEAN Dib,
    _In_ W32K_STRETCH_KIND Kind)
{
    PW32K_STRETCH_CELL Cell;
    LONG Index;

    ASSERT(Skipped >= 0);
    ASSERT(Count >= 0 && Count <= TargetSize - Skipped);
    for (Index = 0; Index < Count; Index++)
    {
        Cell = &Cells[Index];
        Cell->Sample = W32kStretchSample(Skipped + Index, SourceSize, TargetSize, Mirror, Dib);
        ASSERT(Cell->Sample >= 0 && Cell->Sample < SourceSize);
        Cell->First = Cell->Sample;
        Cell->Last = Cell->Sample + 1;
        Cell->FirstWeight = W32K_CELL_WEIGHT;
        Cell->LastWeight = W32K_CELL_WEIGHT;
        if (Kind == W32kStretchCombine && TargetSize < SourceSize)
            W32kCombineCell(Skipped + Index, SourceSize, TargetSize, Mirror, Dib, Cell);
        else if (Kind == W32kStretchHalftone)
            W32kHalftoneCell(Skipped + Index, SourceSize, TargetSize, Mirror, Cell);
        Cell->Sample += SourceStart;
        Cell->First += SourceStart;
        Cell->Last += SourceStart;
    }
}

static
ULONG
W32kCombinePixels(
    _In_ SURFOBJ *Source,
    _In_ const W32K_STRETCH_CELL *Column,
    _In_ const W32K_STRETCH_CELL *Row,
    _In_ BOOLEAN And)
{
    LONG Right = min(Column->Last, Source->sizlBitmap.cx), Bottom = min(Row->Last, Source->sizlBitmap.cy);
    ULONG Result = And ? MAXULONG : 0, Pixel;
    LONG X, Y;

    for (Y = max(Row->First, 0); Y < Bottom; Y++)
    {
        for (X = max(Column->First, 0); X < Right; X++)
        {
            Pixel = W32kEngGetPixel(Source, X, Y);
            Result = And ? Result & Pixel : Result | Pixel;
        }
    }
    return Result;
}

static
BOOLEAN
W32kAveragePixels(
    _In_ SURFOBJ *Source,
    _In_opt_ XLATEOBJ *Xlate,
    _In_ const W32K_STRETCH_CELL *Column,
    _In_ const W32K_STRETCH_CELL *Row,
    _Out_ PULONG Result)
{
    LONG Right = min(Column->Last, Source->sizlBitmap.cx), Bottom = min(Row->Last, Source->sizlBitmap.cy);
    ULONGLONG Sum[3] = { 0, 0, 0 }, Total = 0, Weight, RowWeight;
    ULONG Pixel;
    LONG X, Y;

    *Result = 0;
    for (Y = max(Row->First, 0); Y < Bottom; Y++)
    {
        RowWeight = Y == Row->First ? Row->FirstWeight : Y == Row->Last - 1 ? Row->LastWeight : W32K_CELL_WEIGHT;
        for (X = max(Column->First, 0); X < Right; X++)
        {
            Weight = RowWeight * (X == Column->First ? Column->FirstWeight
                                  : X == Column->Last - 1 ? Column->LastWeight : W32K_CELL_WEIGHT);
            Pixel = W32kEngTranslate(Xlate, W32kEngGetPixel(Source, X, Y));
            Sum[0] += Weight * (Pixel & 0xFF);
            Sum[1] += Weight * ((Pixel >> 8) & 0xFF);
            Sum[2] += Weight * ((Pixel >> 16) & 0xFF);
            Total += Weight;
        }
    }
    if (Total == 0)
        return FALSE;
    *Result = (ULONG)((Sum[0] + Total / 2) / Total) | ((ULONG)((Sum[1] + Total / 2) / Total) << 8) |
              ((ULONG)((Sum[2] + Total / 2) / Total) << 16);
    return TRUE;
}

/* The weighted channels of the source columns, added up over the source rows of one target row */
typedef struct _W32K_HALFTONE_SUMS
{
    PULONG Channels[3];
    LONG First;
    LONG Count;
} W32K_HALFTONE_SUMS, *PW32K_HALFTONE_SUMS;

/* More rows than this could overflow the 32 bits of a sum */
#define W32K_HALFTONE_ROWS (MAXULONG / (W32K_CELL_WEIGHT * 0xFF))

C_ASSERT(W32K_HALFTONE_ROWS >= 4096);

W32K_PIXEL_LOOP
static
VOID
W32kAddHalftoneRun(
    _Inout_updates_(Count) PULONG Blue,
    _Inout_updates_(Count) PULONG Green,
    _Inout_updates_(Count) PULONG Red,
    _In_reads_(Count) const ULONG *Colors,
    _In_ LONG Count,
    _In_ ULONG Weight)
{
    LONG Index;

    for (Index = 0; Index < Count; Index++)
        Blue[Index] += Weight * (Colors[Index] & 0xFF);
    for (Index = 0; Index < Count; Index++)
        Green[Index] += Weight * ((Colors[Index] >> 8) & 0xFF);
    for (Index = 0; Index < Count; Index++)
        Red[Index] += Weight * ((Colors[Index] >> 16) & 0xFF);
}

/* W32kAveragePixels for a row: the weight of a source pixel is a product, so columns and rows add up apart */
W32K_PIXEL_LOOP
static
VOID
W32kHalftoneRow(
    _In_ SURFOBJ *Target,
    _In_ SURFOBJ *Source,
    _In_opt_ XLATEOBJ *Xlate,
    _In_ LONG Left,
    _In_ LONG Right,
    _In_ LONG Y,
    _In_ const W32K_STRETCH_CELL *Columns,
    _In_ const W32K_STRETCH_CELL *Row,
    _Inout_ PW32K_HALFTONE_SUMS Sums)
{
    ULONG Colors[W32K_ENG_RUN];
    ULONG RowTotal = 0, Weight;
    LONG SourceX, SourceY, Count, X, Bottom = min(Row->Last, Source->sizlBitmap.cy);

    ASSERT(Row->Last - Row->First <= (LONG)W32K_HALFTONE_ROWS);
    RtlZeroMemory(Sums->Channels[0], (SIZE_T)Sums->Count * 3 * sizeof(ULONG));
    for (SourceY = max(Row->First, 0); SourceY < Bottom; SourceY++)
    {
        Weight = SourceY == Row->First ? Row->FirstWeight : SourceY == Row->Last - 1 ? Row->LastWeight : W32K_CELL_WEIGHT;
        RowTotal += Weight;
        for (X = 0; X < Sums->Count; X += Count)
        {
            Count = min(Sums->Count - X, W32K_ENG_RUN);
            W32kEngReadRun(Source, Sums->First + X, SourceY, Count, Colors);
            W32kEngTranslateRun(Xlate, Colors, Count);
            W32kAddHalftoneRun(Sums->Channels[0] + X, Sums->Channels[1] + X, Sums->Channels[2] + X, Colors, Count,
                               Weight);
        }
    }
    if (RowTotal == 0)
        return;
    for (X = Left; X < Right; X++, Columns++)
    {
        LONG Last = min(Columns->Last, Source->sizlBitmap.cx);
        ULONGLONG Blue = 0, Green = 0, Red = 0, Total = 0;

        for (SourceX = max(Columns->First, 0); SourceX < Last; SourceX++)
        {
            LONG Index = SourceX - Sums->First;

            ASSERT(Index >= 0 && Index < Sums->Count);
            Weight = SourceX == Columns->First ? Columns->FirstWeight
                     : SourceX == Columns->Last - 1 ? Columns->LastWeight : W32K_CELL_WEIGHT;
            Blue += (ULONGLONG)Weight * Sums->Channels[0][Index];
            Green += (ULONGLONG)Weight * Sums->Channels[1][Index];
            Red += (ULONGLONG)Weight * Sums->Channels[2][Index];
            Total += Weight;
        }
        if (Total == 0)
            continue;
        Total *= RowTotal;
        Weight = (ULONG)((Blue + Total / 2) / Total) | ((ULONG)((Green + Total / 2) / Total) << 8) |
                 ((ULONG)((Red + Total / 2) / Total) << 16);
        if (Target->iBitmapFormat == BMF_32BPP)
            ((PULONG)((PUCHAR)Target->pvScan0 + (LONG_PTR)Y * Target->lDelta))[X] = Weight;
        else
            W32kEngPutPixel(Target, X, Y, Weight);
    }
}

/* Without memory for the sums, or with a source that is drawn on, each pixel is averaged on its own */
static
BOOLEAN
W32kAllocHalftoneSums(
    _In_ const SURFOBJ *Target,
    _In_ const SURFOBJ *Source,
    _In_reads_(Count) const W32K_STRETCH_CELL *Columns,
    _In_ LONG Count,
    _Out_ PW32K_HALFTONE_SUMS Sums)
{
    LONG Last;

    ASSERT(Count > 0);
    Sums->First = max(min(Columns[0].First, Columns[Count - 1].First), 0);
    Last = min(max(Columns[0].Last, Columns[Count - 1].Last), Source->sizlBitmap.cx);
    Sums->Count = Last - Sums->First;
    Sums->Channels[0] = NULL;
    if (Sums->Count <= 0 || Source->pvScan0 == Target->pvScan0 || Source->pvBits == Target->pvBits)
        return FALSE;
    Sums->Channels[0] = ExAllocatePoolWithTag(PagedPool, (SIZE_T)Sums->Count * 3 * sizeof(ULONG), W32K_TAG_DRAW);
    if (Sums->Channels[0] == NULL)
        return FALSE;
    Sums->Channels[1] = Sums->Channels[0] + Sums->Count;
    Sums->Channels[2] = Sums->Channels[1] + Sums->Count;
    return TRUE;
}

static
BOOLEAN
W32kStretchSource(
    _In_ const W32K_STRETCH *Stretch,
    _In_ SURFOBJ *Source,
    _In_ LONG X,
    _In_ LONG Y,
    _Out_ PLONG SourceX,
    _Out_ PLONG SourceY)
{
    LONG Width = Stretch->Target.right - Stretch->Target.left;
    LONG Height = Stretch->Target.bottom - Stretch->Target.top;
    LONG Dx = X - Stretch->Target.left, Dy = Y - Stretch->Target.top;

    if (Stretch->MirrorX)
        Dx = Width - 1 - Dx;
    if (Stretch->MirrorY)
        Dy = Height - 1 - Dy;
    *SourceX = Stretch->SourceLeft + (LONG)(((LONGLONG)Dx * Stretch->SourceWidth) / Width);
    *SourceY = Stretch->SourceTop + (LONG)(((LONGLONG)Dy * Stretch->SourceHeight) / Height);
    return *SourceX >= 0 && *SourceY >= 0 && *SourceX < Source->sizlBitmap.cx && *SourceY < Source->sizlBitmap.cy;
}

static
BOOLEAN
W32kBlendSource(
    _In_ const W32K_STRETCH *Stretch,
    _In_ SURFOBJ *Source,
    _In_ LONG X,
    _In_ LONG Y,
    _Out_ PLONG SourceX,
    _Out_ PLONG SourceY)
{
    LONG Width = Stretch->Target.right - Stretch->Target.left;
    LONG Height = Stretch->Target.bottom - Stretch->Target.top;
    LONG Dx = X - Stretch->Target.left, Dy = Y - Stretch->Target.top;

    ASSERT(Width > 0);
    ASSERT(Height > 0);
    if (Stretch->MirrorX)
        Dx = Width - 1 - Dx;
    if (Stretch->MirrorY)
        Dy = Height - 1 - Dy;
    *SourceX = Stretch->SourceLeft + (LONG)(((2 * (LONGLONG)Dx + 1) * Stretch->SourceWidth) / (2 * (LONGLONG)Width));
    *SourceY = Stretch->SourceTop + (LONG)(((2 * (LONGLONG)Dy + 1) * Stretch->SourceHeight) / (2 * (LONGLONG)Height));
    return *SourceX >= 0 && *SourceY >= 0 && *SourceX < Source->sizlBitmap.cx && *SourceY < Source->sizlBitmap.cy;
}

static
BOOLEAN
W32kTargetBounds(
    _In_ SURFOBJ *Target,
    _In_ const RECTL *Rect,
    _Out_ PRECTL Bounds)
{
    RECTL Surface = {0, 0, Target->sizlBitmap.cx, Target->sizlBitmap.cy};

    return W32kEngIntersectRect(Bounds, Rect, &Surface);
}

static
BOOLEAN
W32kRopUsesSource(
    _In_ ULONG Rop3)
{
    return (((Rop3 >> 2) ^ Rop3) & 0x33) != 0;
}

static
BOOLEAN
W32kRopUsesPattern(
    _In_ ULONG Rop3)
{
    return (((Rop3 >> 4) ^ Rop3) & 0x0F) != 0;
}

static
ULONG
W32kApplyRop3Full(
    _In_ ULONG Rop3,
    _In_ ULONG Pattern,
    _In_ ULONG Source,
    _In_ ULONG Destination)
{
    ULONG Result = 0, Index;

    for (Index = 0; Index < 8; Index++)
    {
        if (Rop3 & (1UL << Index))
        {
            Result |= ((Index & 4) ? Pattern : ~Pattern) & ((Index & 2) ? Source : ~Source) &
                      ((Index & 1) ? Destination : ~Destination);
        }
    }
    return Result;
}

W32K_PIXEL_LOOP
static
BOOLEAN
W32kStretchCopyRow(
    _In_ SURFOBJ *Target,
    _In_ SURFOBJ *Source,
    _In_ LONG Y,
    _In_ LONG Left,
    _In_ LONG Right,
    _In_ LONG SourceY,
    _In_ const W32K_STRETCH_CELL *Columns)
{
    PULONG TargetRow = (PULONG)((PUCHAR)Target->pvScan0 + (LONG_PTR)Y * Target->lDelta);
    const ULONG *SourceRow = (const ULONG *)((PUCHAR)Source->pvScan0 + (LONG_PTR)SourceY * Source->lDelta);
    LONG X, Width = Source->sizlBitmap.cx;

    ASSERT(Target->iBitmapFormat == BMF_32BPP);
    ASSERT(Source->iBitmapFormat == BMF_32BPP);
    ASSERT(Y >= 0 && Y < Target->sizlBitmap.cy);
    ASSERT(Left >= 0 && Right <= Target->sizlBitmap.cx);
    if (SourceY < 0 || SourceY >= Source->sizlBitmap.cy)
        return FALSE;
    /* The samples run one way, so those outside the source are at the ends */
    for (; Left < Right && (ULONG)Columns->Sample >= (ULONG)Width; Left++)
        Columns++;
    while (Left < Right && (ULONG)Columns[Right - Left - 1].Sample >= (ULONG)Width)
        Right--;
    TargetRow += Left;
    for (X = 0; X < Right - Left; X++)
        TargetRow[X] = SourceRow[Columns[X].Sample];
    return TRUE;
}

static
BOOL
W32kEngStretchFrom(
    _In_ SURFOBJ *Target,
    _In_opt_ SURFOBJ *Source,
    _In_opt_ SURFOBJ *Mask,
    _In_opt_ CLIPOBJ *Clip,
    _In_opt_ XLATEOBJ *Xlate,
    _In_ const RECTL *TargetRect,
    _In_ const RECTL *SourceRect,
    _In_opt_ const POINTL *MaskPoint,
    _In_ ULONG Mode,
    _In_opt_ BRUSHOBJ *Brush,
    _In_opt_ const POINTL *BrushOrigin,
    _In_ ROP4 Rop4,
    _In_ BOOLEAN Dib)
{
    W32K_STRETCH Stretch;
    W32K_STRETCH_KIND Kind = W32kStretchPoint;
    PW32K_STRETCH_CELL Columns, Rows;
    const W32K_STRETCH_CELL *Column, *Row;
    RECTL Bounds, Rect;
    ULONG State = 0, Bits, Mask32;
    UCHAR Foreground = (UCHAR)(Rop4 & 0xFF), Background = (UCHAR)((Rop4 >> 8) & 0xFF);
    BOOLEAN UsesSource = W32kRopUsesSource(Foreground) || W32kRopUsesSource(Background), Direct, Whole = FALSE;
    LONG X, Y, Width, Height, CountX, CountY;
    W32K_HALFTONE_SUMS Sums;
    BOOLEAN Summed = FALSE;

    if (!W32kIsDrawable(Target) || TargetRect == NULL || SourceRect == NULL)
        return FALSE;
    if (UsesSource && !W32kIsDrawable(Source))
        return FALSE;
    if (Mask != NULL && (MaskPoint == NULL || Mask->iBitmapFormat != BMF_1BPP || Mask->pvScan0 == NULL))
        return FALSE;
    if (!W32kPrepareStretch(TargetRect, SourceRect, &Stretch))
        return TRUE;
    if (!W32kTargetBounds(Target, &Stretch.Target, &Bounds))
        return TRUE;
    if (Clip != NULL && Clip->iDComplexity != DC_TRIVIAL)
    {
        Rect = Bounds;
        if (!W32kEngIntersectRect(&Bounds, &Rect, &Clip->rclBounds))
            return TRUE;
    }

    Width = Stretch.Target.right - Stretch.Target.left;
    Height = Stretch.Target.bottom - Stretch.Target.top;
    CountX = Bounds.right - Bounds.left;
    CountY = Bounds.bottom - Bounds.top;
    ASSERT(CountX > 0 && CountX <= Width);
    ASSERT(CountY > 0 && CountY <= Height);
    if (UsesSource && Mode == HALFTONE && Mask == NULL && Rop4 == 0xCCCC &&
        (Target->iBitmapFormat == BMF_24BPP || Target->iBitmapFormat == BMF_32BPP))
    {
        Kind = W32kStretchHalftone;
    }
    else if (UsesSource && (Mode == BLACKONWHITE || Mode == WHITEONBLACK) &&
             (Stretch.SourceWidth > Width || Stretch.SourceHeight > Height))
    {
        Kind = W32kStretchCombine;
    }

    Columns = ExAllocatePoolWithTag(PagedPool, ((SIZE_T)CountX + (SIZE_T)CountY) * sizeof(*Columns), W32K_TAG_DRAW);
    if (Columns == NULL)
    {
        EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Rows = Columns + CountX;
    W32kStretchAxis(Columns, CountX, Bounds.left - Stretch.Target.left, Stretch.SourceLeft, Stretch.SourceWidth, Width,
                    Stretch.MirrorX, Dib, Kind);
    W32kStretchAxis(Rows, CountY, Bounds.top - Stretch.Target.top, Stretch.SourceTop, Stretch.SourceHeight, Height,
                    Stretch.MirrorY, Dib, Kind);

    if (Kind == W32kStretchHalftone)
        Summed = W32kAllocHalftoneSums(Target, Source, Columns, CountX, &Sums);
    Direct = Kind == W32kStretchPoint && Mask == NULL && Rop4 == 0xCCCC && Target->iBitmapFormat == BMF_32BPP &&
             Source->iBitmapFormat == BMF_32BPP && (Xlate == NULL || (Xlate->flXlate & XO_TRIVIAL));
    Bits = W32kEngBitsPerPixel(Target->iBitmapFormat);
    Mask32 = Bits >= 32 ? MAXULONG : (1UL << Bits) - 1;
    while (W32kEngClipNext(Clip, &Bounds, CD_RIGHTDOWN, &State, &Rect))
    {
        for (Y = Rect.top; Y < Rect.bottom; Y++)
        {
            Row = &Rows[Y - Bounds.top];
            if (Direct)
            {
                /* An enlarged row is the one above it again, unless the source lacks some of its columns */
                if (Y > Rect.top && Row->Sample == Row[-1].Sample && Whole)
                {
                    RtlCopyMemory((PULONG)((PUCHAR)Target->pvScan0 + (LONG_PTR)Y * Target->lDelta) + Rect.left,
                                  (PULONG)((PUCHAR)Target->pvScan0 + (LONG_PTR)(Y - 1) * Target->lDelta) + Rect.left,
                                  (SIZE_T)(Rect.right - Rect.left) * sizeof(ULONG));
                    continue;
                }
                Whole = W32kStretchCopyRow(Target, Source, Y, Rect.left, Rect.right, Row->Sample,
                                           &Columns[Rect.left - Bounds.left]) &&
                        Source->pvScan0 != Target->pvScan0 &&
                        (ULONG)Columns[Rect.left - Bounds.left].Sample < (ULONG)Source->sizlBitmap.cx &&
                        (ULONG)Columns[Rect.right - Bounds.left - 1].Sample < (ULONG)Source->sizlBitmap.cx;
                continue;
            }
            if (Summed && Row->Last - Row->First <= (LONG)W32K_HALFTONE_ROWS)
            {
                W32kHalftoneRow(Target, Source, Xlate, Rect.left, Rect.right, Y, &Columns[Rect.left - Bounds.left], Row,
                                &Sums);
                continue;
            }
            for (X = Rect.left; X < Rect.right; X++)
            {
                ULONG Rop3 = Foreground, Pattern = 0, Color = 0;

                Column = &Columns[X - Bounds.left];
                if (Kind == W32kStretchHalftone)
                {
                    if (W32kAveragePixels(Source, Xlate, Column, Row, &Color))
                        W32kEngPutPixel(Target, X, Y, Color);
                    continue;
                }
                if (UsesSource && (Column->Sample < 0 || Row->Sample < 0 || Column->Sample >= Source->sizlBitmap.cx ||
                                   Row->Sample >= Source->sizlBitmap.cy))
                {
                    continue;
                }
                if (Mask != NULL && Foreground != Background)
                {
                    LONG MaskX = MaskPoint->x + (Column->Sample - Stretch.SourceLeft);
                    LONG MaskY = MaskPoint->y + (Row->Sample - Stretch.SourceTop);

                    if (MaskX < 0 || MaskY < 0 || MaskX >= Mask->sizlBitmap.cx || MaskY >= Mask->sizlBitmap.cy ||
                        W32kEngGetPixel(Mask, MaskX, MaskY) == 0)
                        Rop3 = Background;
                }
                if (Brush != NULL && W32kRopUsesPattern(Rop3))
                {
                    if (W32kEngBrushTransparent(Brush, BrushOrigin, X, Y))
                        continue;
                    Pattern = W32kEngBrushColor(Brush, BrushOrigin, X, Y);
                }
                if (W32kRopUsesSource(Rop3))
                {
                    Color = Kind == W32kStretchCombine ? W32kCombinePixels(Source, Column, Row, Mode == BLACKONWHITE)
                                                       : W32kEngGetPixel(Source, Column->Sample, Row->Sample);
                    Color = W32kEngTranslate(Xlate, Color);
                }
                W32kEngPutPixel(Target, X, Y,
                                W32kApplyRop3Full(Rop3, Pattern, Color, W32kEngGetPixel(Target, X, Y)) & Mask32);
            }
        }
    }
    if (Summed)
        ExFreePoolWithTag(Sums.Channels[0], W32K_TAG_DRAW);
    ExFreePoolWithTag(Columns, W32K_TAG_DRAW);
    Target->iUniq++;
    return TRUE;
}

BOOL
W32kEngStretch(
    _In_ SURFOBJ *Target,
    _In_opt_ SURFOBJ *Source,
    _In_opt_ SURFOBJ *Mask,
    _In_opt_ CLIPOBJ *Clip,
    _In_opt_ XLATEOBJ *Xlate,
    _In_ const RECTL *TargetRect,
    _In_ const RECTL *SourceRect,
    _In_opt_ const POINTL *MaskPoint,
    _In_ ULONG Mode,
    _In_opt_ BRUSHOBJ *Brush,
    _In_opt_ const POINTL *BrushOrigin,
    _In_ ROP4 Rop4,
    _In_ BOOLEAN Dib)
{
    W32K_STRETCH Stretch;
    RECTL Used, Whole, Overlap, Moved;
    SURFOBJ *Copy;
    POINTL Origin;
    HBITMAP Handle;
    SIZEL Size;
    BOOL Result = FALSE;

    if (!W32kIsDrawable(Target) || !W32kIsDrawable(Source) || Target->pvScan0 != Source->pvScan0 || TargetRect == NULL ||
        SourceRect == NULL || !W32kPrepareStretch(TargetRect, SourceRect, &Stretch))
    {
        return W32kEngStretchFrom(Target, Source, Mask, Clip, Xlate, TargetRect, SourceRect, MaskPoint, Mode, Brush,
                                  BrushOrigin, Rop4, Dib);
    }
    Whole.left = 0;
    Whole.top = 0;
    Whole.right = Source->sizlBitmap.cx;
    Whole.bottom = Source->sizlBitmap.cy;
    Used.left = Stretch.SourceLeft;
    Used.top = Stretch.SourceTop;
    Used.right = Stretch.SourceLeft + Stretch.SourceWidth;
    Used.bottom = Stretch.SourceTop + Stretch.SourceHeight;
    if (!W32kEngIntersectRect(&Used, &Used, &Whole) || !W32kEngIntersectRect(&Overlap, &Used, &Stretch.Target))
    {
        return W32kEngStretchFrom(Target, Source, Mask, Clip, Xlate, TargetRect, SourceRect, MaskPoint, Mode, Brush,
                                  BrushOrigin, Rop4, Dib);
    }

    /* What a stretch has drawn must not be read again as its source */
    Size.cx = Used.right - Used.left;
    Size.cy = Used.bottom - Used.top;
    Origin.x = Used.left;
    Origin.y = Used.top;
    Whole.right = Size.cx;
    Whole.bottom = Size.cy;
    Moved.left = SourceRect->left - Origin.x;
    Moved.top = SourceRect->top - Origin.y;
    Moved.right = SourceRect->right - Origin.x;
    Moved.bottom = SourceRect->bottom - Origin.y;
    Handle = EngCreateBitmap(Size, (LONG)W32kEngStride(Source->iBitmapFormat, Size.cx), Source->iBitmapFormat, BMF_TOPDOWN,
                             NULL);
    Copy = (Handle != NULL) ? EngLockSurface((HSURF)Handle) : NULL;
    if (Copy != NULL)
    {
        Result = EngCopyBits(Copy, Source, NULL, NULL, &Whole, &Origin) &&
                 W32kEngStretchFrom(Target, Copy, Mask, Clip, Xlate, TargetRect, &Moved, MaskPoint, Mode, Brush, BrushOrigin,
                                    Rop4, Dib);
        EngUnlockSurface(Copy);
    }
    else
    {
        EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
    }
    if (Handle != NULL)
        EngDeleteSurface((HSURF)Handle);
    return Result;
}

ENGAPI
BOOL
APIENTRY
EngStretchBltROP(
    _In_ SURFOBJ *Target,
    _In_ SURFOBJ *Source,
    _In_opt_ SURFOBJ *Mask,
    _In_opt_ CLIPOBJ *Clip,
    _In_opt_ XLATEOBJ *Xlate,
    _In_opt_ COLORADJUSTMENT *Adjustment,
    _In_ POINTL *HalftoneOrigin,
    _In_ RECTL *TargetRect,
    _In_ RECTL *SourceRect,
    _When_(Mask, _In_) POINTL *MaskPoint,
    _In_ ULONG Mode,
    _In_opt_ BRUSHOBJ *Brush,
    _In_ DWORD Rop4)
{
    /* TODO: the color adjustment of HALFTONE */
    UNREFERENCED_PARAMETER(Adjustment);
    return W32kEngStretch(Target, Source, Mask, Clip, Xlate, TargetRect, SourceRect, MaskPoint, Mode, Brush,
                          HalftoneOrigin, Rop4, FALSE);
}

ENGAPI
BOOL
APIENTRY
EngStretchBlt(
    _In_ SURFOBJ *Target,
    _In_ SURFOBJ *Source,
    _In_opt_ SURFOBJ *Mask,
    _In_opt_ CLIPOBJ *Clip,
    _In_opt_ XLATEOBJ *Xlate,
    _In_opt_ COLORADJUSTMENT *Adjustment,
    _In_ POINTL *HalftoneOrigin,
    _In_ RECTL *TargetRect,
    _In_ RECTL *SourceRect,
    _When_(Mask, _In_) POINTL *MaskPoint,
    _In_ ULONG Mode)
{
    return EngStretchBltROP(Target, Source, Mask, Clip, Xlate, Adjustment, HalftoneOrigin, TargetRect, SourceRect,
                            MaskPoint, Mode, NULL, Mask != NULL ? 0xAACC : 0xCCCC);
}

ENGAPI
BOOL
APIENTRY
EngTransparentBlt(
    _Inout_ SURFOBJ *Target,
    _In_ SURFOBJ *Source,
    _In_opt_ CLIPOBJ *Clip,
    _In_opt_ XLATEOBJ *Xlate,
    _In_ RECTL *TargetRect,
    _In_ RECTL *SourceRect,
    _In_ ULONG TransparentColor,
    _In_ ULONG Reserved)
{
    W32K_STRETCH Stretch;
    RECTL Bounds, Rect;
    ULONG State = 0, ColorMask;
    LONG X, Y;

    UNREFERENCED_PARAMETER(Reserved);

    if (!W32kIsDrawable(Target) || !W32kIsDrawable(Source) || TargetRect == NULL || SourceRect == NULL)
        return FALSE;
    if (!W32kPrepareStretch(TargetRect, SourceRect, &Stretch) || !W32kTargetBounds(Target, &Stretch.Target, &Bounds))
        return TRUE;
    ColorMask = Source->iBitmapFormat == BMF_32BPP ? 0x00FFFFFF : MAXULONG;
    TransparentColor &= ColorMask;

    while (W32kEngClipNext(Clip, &Bounds, CD_RIGHTDOWN, &State, &Rect))
    {
        for (Y = Rect.top; Y < Rect.bottom; Y++)
        {
            for (X = Rect.left; X < Rect.right; X++)
            {
                LONG SourceX, SourceY;
                ULONG Color;

                if (!W32kStretchSource(&Stretch, Source, X, Y, &SourceX, &SourceY))
                    continue;
                Color = W32kEngGetPixel(Source, SourceX, SourceY) & ColorMask;
                if (Color == TransparentColor)
                    continue;
                W32kEngPutPixel(Target, X, Y, W32kEngTranslate(Xlate, Color));
            }
        }
    }
    Target->iUniq++;
    return TRUE;
}

static
ULONG
W32kBlendOver(
    _In_ ULONG Source,
    _In_ ULONG Destination,
    _In_ ULONG Alpha)
{
    ULONG Value = Source + (Destination * (255 - Alpha) + 127) / 255;

    return min(Value, 255);
}

static
ULONG
W32kBlendPixel(
    _In_ ULONG Source,
    _In_ ULONG Destination,
    _In_ const BLENDFUNCTION *Function)
{
    ULONG Constant = Function->SourceConstantAlpha, Alpha = 0, Index, Result = 0;
    BOOLEAN PerPixel = (Function->AlphaFormat & AC_SRC_ALPHA) != 0;

    if (PerPixel)
        Alpha = ((Source >> 24) * Constant + 127) / 255;
    for (Index = 0; Index < 32; Index += 8)
    {
        ULONG From = (Source >> Index) & 0xFF, To = (Destination >> Index) & 0xFF;

        /* A constant alpha rounds the sum of both parts, not each of them */
        if (PerPixel)
            To = W32kBlendOver((From * Constant + 127) / 255, To, Alpha);
        else
            To = (From * Constant + To * (255 - Constant) + 127) / 255;
        ASSERT(To <= 255);
        Result |= To << Index;
    }
    return Result;
}

W32K_PIXEL_STEP
static
ULONG
W32kDividePair(
    _In_ ULONG Pair)
{
    ULONG Value = Pair + 0x007F007F;

    return ((Value + 0x00010001 + ((Value >> 8) & 0x00FF00FF)) >> 8) & 0x00FF00FF;
}

W32K_PIXEL_STEP
static
ULONG
W32kBlendPair(
    _In_ ULONG Source,
    _In_ ULONG Target,
    _In_ ULONG Inverse)
{
    ULONG Value = Source + W32kDividePair(Target * Inverse);

    Value |= 0x01000100 - ((Value >> 8) & 0x00010001);
    return Value & 0x00FF00FF;
}

W32K_PIXEL_LOOP
static
VOID
W32kBlendRow(
    _Inout_updates_(Count) PULONG Target,
    _In_reads_(Count) const ULONG *Source,
    _In_ LONG Count,
    _In_ const BLENDFUNCTION *Function)
{
    ULONG Constant = Function->SourceConstantAlpha, Low, High, Inverse;
    LONG Index;

    if (!(Function->AlphaFormat & AC_SRC_ALPHA))
    {
        for (Index = 0; Index < Count; Index++)
        {
            Low = (Source[Index] & 0x00FF00FF) * Constant + (Target[Index] & 0x00FF00FF) * (255 - Constant);
            High = ((Source[Index] >> 8) & 0x00FF00FF) * Constant +
                   ((Target[Index] >> 8) & 0x00FF00FF) * (255 - Constant);
            Target[Index] = W32kDividePair(Low) | (W32kDividePair(High) << 8);
        }
        return;
    }
    /* With nothing left of the target the sum is the source: no pixel needs a case of its own */
    for (Index = 0; Index < Count; Index++)
    {
        Low = W32kDividePair((Source[Index] & 0x00FF00FF) * Constant);
        High = W32kDividePair(((Source[Index] >> 8) & 0x00FF00FF) * Constant);
        Inverse = 255 - (High >> 16);
        Low = W32kBlendPair(Low, Target[Index] & 0x00FF00FF, Inverse);
        High = W32kBlendPair(High, (Target[Index] >> 8) & 0x00FF00FF, Inverse);
        Target[Index] = Low | (High << 8);
    }
}

static
BOOLEAN
W32kIsBgrPalette(
    _In_ const W32K_PALETTE *Palette)
{
    if (Palette->Mode == PAL_BGR)
        return TRUE;
    return Palette->Mode == PAL_BITFIELDS && Palette->Red == 0x00FF0000 && Palette->Green == 0x0000FF00 &&
           Palette->Blue == 0x000000FF;
}

ENGAPI
BOOL
APIENTRY
EngAlphaBlend(
    _Inout_ SURFOBJ *Target,
    _In_ SURFOBJ *Source,
    _In_opt_ CLIPOBJ *Clip,
    _In_opt_ XLATEOBJ *Xlate,
    _In_ RECTL *TargetRect,
    _In_ RECTL *SourceRect,
    _In_ BLENDOBJ *Blend)
{
    W32K_STRETCH Stretch;
    PW32K_XLATE Palettes = NULL;
    RECTL Bounds, Rect;
    ULONG State = 0;
    LONG X, Y, OffsetX, OffsetY, Shift = 0;
    BOOLEAN Direct, Coarse, Rows;

    if (!W32kIsDrawable(Target) || !W32kIsDrawable(Source) || TargetRect == NULL || SourceRect == NULL || Blend == NULL)
        return FALSE;
    if (Blend->BlendFunction.BlendOp != AC_SRC_OVER)
        return FALSE;
    if ((Blend->BlendFunction.AlphaFormat & AC_SRC_ALPHA) && Source->iBitmapFormat != BMF_32BPP)
        return FALSE;
    if (Xlate != NULL)
        Palettes = CONTAINING_RECORD(Xlate, W32K_XLATE, XlateObj);
    /* Only the usual byte order blends pixel by pixel and keeps an alpha; other masks go through RGB and leave the rest of a
     * pixel zero */
    Direct = Target->iBitmapFormat == BMF_24BPP ||
             (Target->iBitmapFormat == BMF_32BPP && (Palettes == NULL || Palettes->DestinationPalette == NULL ||
                                                     W32kIsBgrPalette(Palettes->DestinationPalette)));
    if (!Direct && (Palettes == NULL || Palettes->SourcePalette == NULL || Palettes->DestinationPalette == NULL))
        return FALSE;
    Coarse = Target->iBitmapFormat == BMF_4BPP || Target->iBitmapFormat == BMF_8BPP;
    if (TargetRect->left > TargetRect->right || TargetRect->top > TargetRect->bottom)
        return FALSE;
    if (!W32kPrepareStretch(TargetRect, SourceRect, &Stretch) || !W32kTargetBounds(Target, &Stretch.Target, &Bounds))
        return TRUE;
    /* An unscaled blend onto a two-color surface starts at the byte its first pixel is in */
    if (Target->iBitmapFormat == BMF_1BPP && Stretch.Target.right - Stretch.Target.left == Stretch.SourceWidth &&
        (Source->iBitmapFormat != BMF_1BPP || (Palettes->DestinationPalette->Flags & W32K_PALETTE_MONO_DDB)))
    {
        Shift = Stretch.Target.left & 7;
    }

    OffsetX = Stretch.SourceLeft - Stretch.Target.left;
    OffsetY = Stretch.SourceTop - Stretch.Target.top;
    Rows = Direct && Target->iBitmapFormat == BMF_32BPP && Source->iBitmapFormat == BMF_32BPP &&
           (Xlate == NULL || (Xlate->flXlate & XO_TRIVIAL)) && !Stretch.MirrorX && !Stretch.MirrorY &&
           Stretch.SourceWidth == Stretch.Target.right - Stretch.Target.left &&
           Stretch.SourceHeight == Stretch.Target.bottom - Stretch.Target.top &&
           Bounds.left + OffsetX >= 0 && Bounds.right + OffsetX <= Source->sizlBitmap.cx &&
           Bounds.top + OffsetY >= 0 && Bounds.bottom + OffsetY <= Source->sizlBitmap.cy;

    while (W32kEngClipNext(Clip, &Bounds, CD_RIGHTDOWN, &State, &Rect))
    {
        LONG Left = min(Shift, Rect.left);

        ASSERT(Left >= 0);
        for (Y = Rect.top; Y < Rect.bottom; Y++)
        {
            if (Rows)
            {
                W32kBlendRow((PULONG)((PUCHAR)Target->pvScan0 + (LONG_PTR)Y * Target->lDelta) + Rect.left,
                             (const ULONG *)((PUCHAR)Source->pvScan0 + (LONG_PTR)(Y + OffsetY) * Source->lDelta) +
                                 Rect.left + OffsetX,
                             Rect.right - Rect.left, &Blend->BlendFunction);
                continue;
            }
            for (X = Rect.left; X < Rect.right; X++)
            {
                LONG SourceX, SourceY;
                ULONG Color, Alpha;

                if (!W32kBlendSource(&Stretch, Source, X, Y, &SourceX, &SourceY))
                    continue;
                Color = W32kEngGetPixel(Source, SourceX, SourceY);
                Alpha = Source->iBitmapFormat == BMF_32BPP ? (Color & 0xFF000000) : 0xFF000000;
                if (Direct)
                {
                    Color = (W32kEngTranslate(Xlate, Color) & 0x00FFFFFF) | Alpha;
                    W32kEngPutPixel(Target, X, Y,
                                    W32kBlendPixel(Color, W32kEngGetPixel(Target, X, Y), &Blend->BlendFunction));
                    continue;
                }
                ASSERT(Palettes != NULL);
                Color = (W32kEngPaletteToRgb(Palettes->SourcePalette, Color) & 0x00FFFFFF) | Alpha;
                Color = W32kBlendPixel(Color,
                                       W32kEngPaletteToRgb(Palettes->DestinationPalette,
                                                           W32kEngGetPixel(Target, X - Left, Y)),
                                       &Blend->BlendFunction) & 0x00FFFFFF;
                if (Coarse)
                    Color = (Color & 0x00F8F8F8) | 0x00040404;
                W32kEngPutPixel(Target, X - Left, Y, W32kEngPaletteFromRgb(Palettes->DestinationPalette, Color));
            }
        }
    }
    Target->iUniq++;
    return TRUE;
}

typedef struct _W32K_GRADIENT
{
    XLATEOBJ *Xlate;
    POINTL Origin;
    BOOLEAN Palette;
    UCHAR Nearest[3][3][3];
} W32K_GRADIENT, *PW32K_GRADIENT;

/* The ordered dither of gradients on palette surfaces, by row and column from the dither origin */
static const UCHAR W32kGradientDither[16][16] =
{
    {   8,  72,  24,  88,  12,  76,  28,  92,   9,  73,  25,  89,  13,  77,  29,  93 },
    { 104,  40, 120,  56, 108,  44, 124,  60, 105,  41, 121,  57, 109,  45, 125,  61 },
    {  16,  80,   0,  64,  20,  84,   4,  68,  17,  81,   1,  65,  21,  85,   5,  69 },
    { 112,  48,  96,  32, 116,  52, 100,  36, 113,  49,  97,  33, 117,  53, 101,  37 },
    {  14,  78,  30,  94,  10,  74,  26,  90,  15,  79,  31,  95,  11,  75,  27,  91 },
    { 110,  46, 126,  62, 106,  42, 122,  58, 111,  47, 126,  63, 107,  43, 123,  59 },
    {  22,  86,   6,  70,  18,  82,   2,  66,  23,  87,   7,  71,  19,  83,   3,  67 },
    { 118,  54, 102,  38, 114,  50,  98,  34, 119,  55, 103,  39, 115,  51,  99,  35 },
    {   9,  73,  25,  89,  13,  77,  29,  93,   8,  72,  24,  88,  12,  76,  28,  92 },
    { 105,  41, 121,  57, 109,  45, 125,  61, 104,  40, 120,  56, 108,  44, 124,  60 },
    {  17,  81,   1,  65,  21,  85,   5,  69,  16,  80,   0,  64,  20,  84,   4,  68 },
    { 113,  49,  97,  33, 117,  53, 101,  37, 112,  48,  96,  32, 116,  52, 100,  36 },
    {  15,  79,  31,  95,  11,  75,  27,  91,  14,  78,  30,  94,  10,  74,  26,  90 },
    { 111,  47, 126,  63, 107,  43, 123,  59, 110,  46, 126,  62, 106,  42, 122,  58 },
    {  23,  87,   7,  71,  19,  83,   3,  67,  22,  86,   6,  70,  18,  82,   2,  66 },
    { 119,  55, 103,  39, 115,  51,  99,  35, 118,  54, 102,  38, 114,  50,  98,  34 },
};

static const UCHAR W32kGradientDither16Bpp[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };

/* A dithered channel takes one of three levels, so 27 colors of a palette are looked up at most */
static
VOID
W32kBeginGradient(
    _Out_ PW32K_GRADIENT Gradient,
    _In_ SURFOBJ *Target,
    _In_opt_ XLATEOBJ *Xlate,
    _In_opt_ const POINTL *Origin)
{
    static const UCHAR Level[3] = { 0x04, 0x84, 0xFC };
    PW32K_XLATE Palettes = Xlate != NULL ? CONTAINING_RECORD(Xlate, W32K_XLATE, XlateObj) : NULL;
    ULONG Red, Green, Blue;

    RtlZeroMemory(Gradient, sizeof(*Gradient));
    Gradient->Xlate = Xlate;
    if (Origin != NULL)
        Gradient->Origin = *Origin;
    if (W32kEngBitsPerPixel(Target->iBitmapFormat) > 8 || Palettes == NULL || Palettes->DestinationPalette == NULL ||
        Palettes->DestinationPalette->Mode != PAL_INDEXED)
    {
        return;
    }
    ASSERT(Palettes->DestinationPalette->Count <= 256);
    /* TODO: halftone palettes have six levels a channel and a dither of their own */
    Gradient->Palette = TRUE;
    for (Red = 0; Red < 3; Red++)
    {
        for (Green = 0; Green < 3; Green++)
        {
            for (Blue = 0; Blue < 3; Blue++)
            {
                Gradient->Nearest[Red][Green][Blue] =
                    (UCHAR)W32kEngPaletteFromRgb(Palettes->DestinationPalette, RGB(Level[Red], Level[Green], Level[Blue]));
            }
        }
    }
}

static
ULONG
W32kGradientLevel(
    _In_ const SURFOBJ *Target,
    _In_ ULONG Channel,
    _In_ ULONG Dither)
{
    ASSERT(Channel <= 0xFF);
    ASSERT(Dither < 128);
    if (Target->iBitmapFormat == BMF_1BPP)
        return Channel + 2 * Dither >= 255 ? 2 : 0;
    Channel += Dither;
    return Channel < 128 ? 0 : (Channel < 255 ? 1 : 2);
}

static
UCHAR
W32kGradientChannel(
    _In_ const SURFOBJ *Target,
    _In_ LONG X,
    _In_ LONG Y,
    _In_ ULONG Channel)
{
    if (Target->iBitmapFormat != BMF_16BPP)
        return (UCHAR)(Channel >> 8);
    Channel = min(31, (Channel / 128 + W32kGradientDither16Bpp[Y & 3][X & 3]) / 16);
    return (UCHAR)((Channel << 3) | (Channel >> 2));
}

static
ULONG
W32kVertexColor(
    _In_ SURFOBJ *Target,
    _In_ const W32K_GRADIENT *Gradient,
    _In_ LONG X,
    _In_ LONG Y,
    _In_ ULONG Red,
    _In_ ULONG Green,
    _In_ ULONG Blue,
    _In_ ULONG Alpha)
{
    XLATEOBJ *Xlate = Gradient->Xlate;
    ULONG Color;

    ASSERT(Red <= 0xFFFF);
    ASSERT(Green <= 0xFFFF);
    ASSERT(Blue <= 0xFFFF);
    ASSERT(Alpha <= 0xFFFF);
    if (Gradient->Palette)
    {
        Color = W32kGradientDither[(Y + Gradient->Origin.y) & 15][(X + Gradient->Origin.x) & 15];
        return Gradient->Nearest[W32kGradientLevel(Target, Red >> 8, Color)][W32kGradientLevel(Target, Green >> 8, Color)]
                                [W32kGradientLevel(Target, Blue >> 8, Color)];
    }
    Color = W32kEngTranslate(Xlate, RGB(W32kGradientChannel(Target, X, Y, Red), W32kGradientChannel(Target, X, Y, Green),
                                        W32kGradientChannel(Target, X, Y, Blue)));
    /* a 32 bpp target with color masks gets no alpha */
    if (Target->iBitmapFormat == BMF_32BPP && Xlate != NULL && !(Xlate->iDstType & (PAL_BITFIELDS | PAL_INDEXED)))
        Color = (Color & 0x00FFFFFF) | ((Alpha >> 8) << 24);
    return Color;
}

static
ULONG
W32kRectChannel(
    _In_ ULONG First,
    _In_ ULONG Second,
    _In_ LONGLONG Position,
    _In_ LONGLONG Length)
{
    ASSERT(Length > 0);
    ASSERT(Position >= 0);
    ASSERT(Position < Length);
    return (ULONG)(((LONGLONG)First * (Length - Position) + (LONGLONG)Second * Position) / Length);
}

static
VOID
W32kGradientRect(
    _In_ SURFOBJ *Target,
    _In_opt_ CLIPOBJ *Clip,
    _In_ const W32K_GRADIENT *Gradient,
    _In_ const TRIVERTEX *First,
    _In_ const TRIVERTEX *Second,
    _In_ BOOLEAN Vertical,
    _In_ const RECTL *Extents)
{
    const TRIVERTEX *Start = First, *End = Second;
    RECTL Area, Bounds, Rect;
    ULONG State = 0;
    LONG X, Y;

    Area.left = min(First->x, Second->x);
    Area.right = max(First->x, Second->x);
    Area.top = min(First->y, Second->y);
    Area.bottom = max(First->y, Second->y);
    if (Vertical ? First->y > Second->y : First->x > Second->x)
    {
        Start = Second;
        End = First;
    }
    if (!W32kEngIntersectRect(&Bounds, &Area, Extents) || !W32kTargetBounds(Target, &Bounds, &Bounds))
        return;

    while (W32kEngClipNext(Clip, &Bounds, CD_RIGHTDOWN, &State, &Rect))
    {
        for (Y = Rect.top; Y < Rect.bottom; Y++)
        {
            for (X = Rect.left; X < Rect.right; X++)
            {
                LONGLONG Length = Vertical ? (LONGLONG)End->y - Start->y : (LONGLONG)End->x - Start->x;
                LONGLONG Position = Vertical ? (LONGLONG)Y - Start->y : (LONGLONG)X - Start->x;

                W32kEngPutPixel(Target, X, Y,
                                W32kVertexColor(Target, Gradient, X, Y,
                                                W32kRectChannel(Start->Red, End->Red, Position, Length),
                                                W32kRectChannel(Start->Green, End->Green, Position, Length),
                                                W32kRectChannel(Start->Blue, End->Blue, Position, Length),
                                                W32kRectChannel(Start->Alpha, End->Alpha, Position, Length)));
            }
        }
    }
}

static
LONG
W32kTriangleEdge(
    _In_ LONG Y,
    _In_ const TRIVERTEX *From,
    _In_ const TRIVERTEX *To)
{
    LONGLONG Height = (LONGLONG)To->y - From->y;

    ASSERT(Height > 0);
    /* follow the edge from its right end so that both directions round alike */
    if (To->x > From->x)
        return (LONG)(To->x + ((LONGLONG)Y - To->y) * ((LONGLONG)To->x - From->x) / Height);
    return (LONG)(From->x + ((LONGLONG)Y - From->y) * ((LONGLONG)To->x - From->x) / Height);
}

/* 16-bit channels times weights of this size stay inside 64 bits */
#define W32K_TRIANGLE_AREA_LIMIT (1LL << 45)
#define W32K_VERTEX_LIMIT (1L << 27)

static
BOOLEAN
W32kVertexInRange(
    _In_ const TRIVERTEX *Vertex)
{
    return Vertex->x >= -W32K_VERTEX_LIMIT && Vertex->x < W32K_VERTEX_LIMIT && Vertex->y >= -W32K_VERTEX_LIMIT &&
           Vertex->y < W32K_VERTEX_LIMIT;
}

static
ULONG
W32kTriangleChannel(
    _In_ ULONG A,
    _In_ ULONG B,
    _In_ ULONG C,
    _In_ LONGLONG Wa,
    _In_ LONGLONG Wb,
    _In_ LONGLONG Area)
{
    LONGLONG Value;

    ASSERT(Area > 0);
    ASSERT(Area < W32K_TRIANGLE_AREA_LIMIT);
    ASSERT(Wa >= 0);
    ASSERT(Wb >= 0);
    ASSERT(Wa + Wb <= Area);
    Value = ((LONGLONG)A * Wa + (LONGLONG)B * Wb + (LONGLONG)C * (Area - Wa - Wb)) / Area;
    ASSERT(Value >= 0);
    ASSERT(Value <= 0xFFFF);
    return (ULONG)Value;
}

static
BOOLEAN
W32kGradientTriangle(
    _In_ SURFOBJ *Target,
    _In_opt_ CLIPOBJ *Clip,
    _In_ const W32K_GRADIENT *Gradient,
    _In_ const TRIVERTEX *First,
    _In_ const TRIVERTEX *Second,
    _In_ const TRIVERTEX *Third,
    _In_ const RECTL *Extents)
{
    const TRIVERTEX *A = First, *B = Second, *C = Third, *Swap;
    LONGLONG Area, Scaled, Sign;
    RECTL Box, Bounds, Rect;
    ULONG State = 0, Shift = 0;
    LONG X, Y;

    if (A->y > B->y)
    {
        Swap = A;
        A = B;
        B = Swap;
    }
    if (B->y > C->y)
    {
        Swap = B;
        B = C;
        C = Swap;
    }
    if (A->y > B->y)
    {
        Swap = A;
        A = B;
        B = Swap;
    }
    ASSERT(A->y <= B->y);
    ASSERT(B->y <= C->y);
    if (!W32kVertexInRange(A) || !W32kVertexInRange(B) || !W32kVertexInRange(C))
    {
        /* FIXME: triangles with vertices beyond the 28-bit device space are not drawn */
        return TRUE;
    }

    Box.left = min(A->x, min(B->x, C->x));
    Box.right = max(A->x, max(B->x, C->x));
    Box.top = A->y;
    Box.bottom = C->y;
    if (!W32kEngIntersectRect(&Bounds, &Box, Extents) || !W32kTargetBounds(Target, &Bounds, &Bounds))
        return TRUE;

    Area = ((LONGLONG)C->y - B->y) * ((LONGLONG)C->x - A->x) - ((LONGLONG)C->x - B->x) * ((LONGLONG)C->y - A->y);
    Sign = Area < 0 ? -1 : 1;
    /* FIXME: triangles too large for exact 64-bit weights are shaded with weights of reduced precision */
    while (Area * Sign >= (W32K_TRIANGLE_AREA_LIMIT << Shift))
        Shift++;
    Scaled = (Area * Sign) >> Shift;
    while (W32kEngClipNext(Clip, &Bounds, CD_RIGHTDOWN, &State, &Rect))
    {
        /* a triangle without area that still covers some of the target cannot be shaded */
        if (Area == 0)
            return FALSE;
        for (Y = Rect.top; Y < Rect.bottom; Y++)
        {
            LONG Near = Y < B->y ? W32kTriangleEdge(Y, A, B) : W32kTriangleEdge(Y, B, C);
            LONG Far = W32kTriangleEdge(Y, A, C);
            LONG Left = max(Rect.left, min(Near, Far));
            LONG Right = min(Rect.right, max(Near, Far));

            for (X = Left; X < Right; X++)
            {
                LONGLONG Wa = ((LONGLONG)B->y - C->y) * ((LONGLONG)X - C->x) - ((LONGLONG)B->x - C->x) * ((LONGLONG)Y - C->y);
                LONGLONG Wb = ((LONGLONG)C->y - A->y) * ((LONGLONG)X - C->x) - ((LONGLONG)C->x - A->x) * ((LONGLONG)Y - C->y);

                Wa = (Wa * Sign) >> Shift;
                Wb = (Wb * Sign) >> Shift;

                W32kEngPutPixel(Target, X, Y,
                                W32kVertexColor(Target, Gradient, X, Y,
                                                W32kTriangleChannel(A->Red, B->Red, C->Red, Wa, Wb, Scaled),
                                                W32kTriangleChannel(A->Green, B->Green, C->Green, Wa, Wb, Scaled),
                                                W32kTriangleChannel(A->Blue, B->Blue, C->Blue, Wa, Wb, Scaled),
                                                W32kTriangleChannel(A->Alpha, B->Alpha, C->Alpha, Wa, Wb, Scaled)));
            }
        }
    }
    return TRUE;
}

ENGAPI
BOOL
APIENTRY
EngGradientFill(
    _Inout_ SURFOBJ *Target,
    _In_ CLIPOBJ *Clip,
    _In_opt_ XLATEOBJ *Xlate,
    _In_reads_(VertexCount) TRIVERTEX *Vertices,
    _In_ ULONG VertexCount,
    _In_ PVOID Mesh,
    _In_ ULONG MeshCount,
    _In_ RECTL *Extents,
    _In_ POINTL *DitherOrigin,
    _In_ ULONG Mode)
{
    W32K_GRADIENT Gradient;
    ULONG Index;
    BOOL Result = TRUE;

    if (!W32kIsDrawable(Target) || Vertices == NULL || Mesh == NULL || Extents == NULL)
        return FALSE;
    W32kBeginGradient(&Gradient, Target, Xlate, DitherOrigin);

    for (Index = 0; Index < MeshCount; Index++)
    {
        if (Mode == GRADIENT_FILL_RECT_H || Mode == GRADIENT_FILL_RECT_V)
        {
            const GRADIENT_RECT *Rect = &((const GRADIENT_RECT *)Mesh)[Index];

            if (Rect->UpperLeft >= VertexCount || Rect->LowerRight >= VertexCount)
                return FALSE;
            W32kGradientRect(Target, Clip, &Gradient, &Vertices[Rect->UpperLeft], &Vertices[Rect->LowerRight],
                             Mode == GRADIENT_FILL_RECT_V, Extents);
        }
        else if (Mode == GRADIENT_FILL_TRIANGLE)
        {
            const GRADIENT_TRIANGLE *Triangle = &((const GRADIENT_TRIANGLE *)Mesh)[Index];

            if (Triangle->Vertex1 >= VertexCount || Triangle->Vertex2 >= VertexCount ||
                Triangle->Vertex3 >= VertexCount)
                return FALSE;
            if (!W32kGradientTriangle(Target, Clip, &Gradient, &Vertices[Triangle->Vertex1],
                                      &Vertices[Triangle->Vertex2], &Vertices[Triangle->Vertex3], Extents))
            {
                Result = FALSE;
            }
        }
        else
        {
            return FALSE;
        }
    }
    Target->iUniq++;
    return Result;
}

ENGAPI
BOOL
APIENTRY
EngPlgBlt(
    _In_ SURFOBJ *Target,
    _In_ SURFOBJ *Source,
    _In_opt_ SURFOBJ *Mask,
    _In_ CLIPOBJ *Clip,
    _In_opt_ XLATEOBJ *Xlate,
    _In_opt_ COLORADJUSTMENT *Adjustment,
    _In_opt_ POINTL *BrushOrigin,
    _In_ POINTFIX *Points,
    _In_ RECTL *SourceRect,
    _When_(Mask, _In_) POINTL *MaskPoint,
    _In_ __in_data_source(USER_MODE) ULONG Mode)
{
    LONGLONG Ax, Ay, Ux, Uy, Vx, Vy, Determinant;
    LONG SourceWidth, SourceHeight, X, Y;
    RECTL Box, Bounds, Rect;
    ULONG State = 0;

    UNREFERENCED_PARAMETER(Adjustment);
    UNREFERENCED_PARAMETER(BrushOrigin);
    UNREFERENCED_PARAMETER(Mode);

    if (!W32kIsDrawable(Target) || !W32kIsDrawable(Source) || Points == NULL || SourceRect == NULL)
        return FALSE;
    if (Mask != NULL && (MaskPoint == NULL || Mask->iBitmapFormat != BMF_1BPP || Mask->pvScan0 == NULL))
        return FALSE;

    SourceWidth = SourceRect->right - SourceRect->left;
    SourceHeight = SourceRect->bottom - SourceRect->top;
    if (SourceWidth <= 0 || SourceHeight <= 0)
        return TRUE;

    Ax = Points[0].x;
    Ay = Points[0].y;
    Ux = (LONGLONG)Points[1].x - Ax;
    Uy = (LONGLONG)Points[1].y - Ay;
    Vx = (LONGLONG)Points[2].x - Ax;
    Vy = (LONGLONG)Points[2].y - Ay;
    Determinant = Ux * Vy - Uy * Vx;
    if (Determinant == 0)
        return TRUE;

    Box.left = (LONG)(min(min(Ax, Ax + Ux), min(Ax + Vx, Ax + Ux + Vx)) >> 4);
    Box.top = (LONG)(min(min(Ay, Ay + Uy), min(Ay + Vy, Ay + Uy + Vy)) >> 4);
    Box.right = (LONG)((max(max(Ax, Ax + Ux), max(Ax + Vx, Ax + Ux + Vx)) + 15) >> 4);
    Box.bottom = (LONG)((max(max(Ay, Ay + Uy), max(Ay + Vy, Ay + Uy + Vy)) + 15) >> 4);
    if (!W32kTargetBounds(Target, &Box, &Bounds))
        return TRUE;

    while (W32kEngClipNext(Clip, &Bounds, CD_RIGHTDOWN, &State, &Rect))
    {
        for (Y = Rect.top; Y < Rect.bottom; Y++)
        {
            for (X = Rect.left; X < Rect.right; X++)
            {
                LONGLONG Px = (LONGLONG)X * 16 + 8 - Ax, Py = (LONGLONG)Y * 16 + 8 - Ay;
                LONGLONG U = Px * Vy - Py * Vx;
                LONGLONG V = Ux * Py - Uy * Px;
                LONG SourceX, SourceY;

                if (Determinant < 0)
                {
                    U = -U;
                    V = -V;
                }
                if (U < 0 || V < 0 || U >= (Determinant < 0 ? -Determinant : Determinant) ||
                    V >= (Determinant < 0 ? -Determinant : Determinant))
                    continue;

                SourceX = SourceRect->left + (LONG)(U * SourceWidth / (Determinant < 0 ? -Determinant : Determinant));
                SourceY = SourceRect->top + (LONG)(V * SourceHeight / (Determinant < 0 ? -Determinant : Determinant));
                if (SourceX < 0 || SourceY < 0 || SourceX >= Source->sizlBitmap.cx || SourceY >= Source->sizlBitmap.cy)
                    continue;
                if (Mask != NULL)
                {
                    LONG MaskX = MaskPoint->x + (SourceX - SourceRect->left);
                    LONG MaskY = MaskPoint->y + (SourceY - SourceRect->top);

                    if (MaskX < 0 || MaskY < 0 || MaskX >= Mask->sizlBitmap.cx || MaskY >= Mask->sizlBitmap.cy ||
                        W32kEngGetPixel(Mask, MaskX, MaskY) == 0)
                        continue;
                }
                W32kEngPutPixel(Target, X, Y, W32kEngTranslate(Xlate, W32kEngGetPixel(Source, SourceX, SourceY)));
            }
        }
    }
    Target->iUniq++;
    return TRUE;
}
