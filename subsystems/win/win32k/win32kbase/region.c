/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Regions: banded rectangle lists and the NtGdi region services
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "w32kbasep.h"
#include <wingdi.h>
#include <pseh/pseh2.h>

/*
 * A region is a list of rectangles sorted by top, then left. Rectangles of
 * one band share their top and bottom, do not touch and are sorted by left;
 * bands do not overlap, and two bands that touch vertically never have the
 * same horizontal intervals.
 */

#define W32K_TAG_REGION 'rK3W'
#define W32K_RGN_MAX_RECTS (MAXULONG / sizeof(RECT) / 4)

static ULONG_PTR W32kRegionLock;

typedef struct _W32K_RGN_BUILDER
{
    PRECT Rects;
    ULONG Count;
    ULONG Capacity;
    ULONG BandStart;
    ULONG BandCount;
    BOOLEAN Failed;
} W32K_RGN_BUILDER, *PW32K_RGN_BUILDER;

VOID
NTAPI
W32kLockRegions(VOID)
{
    KeEnterCriticalRegion();
    ExAcquirePushLockExclusiveEx(&W32kRegionLock, 0);
}

VOID
NTAPI
W32kUnlockRegions(VOID)
{
    ExReleasePushLockExclusiveEx(&W32kRegionLock, 0);
    KeLeaveCriticalRegion();
}

const RECT *
NTAPI
W32kRgnRects(
    _In_ const W32K_RGN *Rgn)
{
    ASSERT(Rgn != NULL);
    return Rgn->Rects != NULL ? Rgn->Rects : &Rgn->Inline;
}

VOID
NTAPI
W32kRgnInitialize(
    _Out_ PW32K_RGN Rgn)
{
    RtlZeroMemory(Rgn, sizeof(*Rgn));
}

VOID
NTAPI
W32kRgnFree(
    _Inout_ PW32K_RGN Rgn)
{
    if (Rgn->Rects != NULL)
        ExFreePoolWithTag(Rgn->Rects, W32K_TAG_REGION);
    W32kRgnInitialize(Rgn);
}

static
VOID
W32kRgnComputeExtents(
    _Inout_ PW32K_RGN Rgn)
{
    const RECT *Rects = W32kRgnRects(Rgn);
    ULONG Index;

    if (Rgn->Count == 0)
    {
        RtlZeroMemory(&Rgn->Extents, sizeof(Rgn->Extents));
        return;
    }

    Rgn->Extents.top = Rects[0].top;
    Rgn->Extents.bottom = Rects[Rgn->Count - 1].bottom;
    Rgn->Extents.left = Rects[0].left;
    Rgn->Extents.right = Rects[0].right;
    for (Index = 1; Index < Rgn->Count; Index++)
    {
        if (Rects[Index].left < Rgn->Extents.left)
            Rgn->Extents.left = Rects[Index].left;
        if (Rects[Index].right > Rgn->Extents.right)
            Rgn->Extents.right = Rects[Index].right;
    }
}

#if DBG
static
BOOLEAN
W32kRgnIsCanonical(
    _In_ const W32K_RGN *Rgn)
{
    const RECT *Rects = W32kRgnRects(Rgn);
    ULONG Index;

    for (Index = 0; Index < Rgn->Count; Index++)
    {
        if (Rects[Index].left >= Rects[Index].right || Rects[Index].top >= Rects[Index].bottom)
            return FALSE;
        if (Index == 0)
            continue;
        if (Rects[Index].top == Rects[Index - 1].top)
        {
            if (Rects[Index].bottom != Rects[Index - 1].bottom || Rects[Index].left <= Rects[Index - 1].right)
                return FALSE;
        }
        else if (Rects[Index].top < Rects[Index - 1].bottom)
        {
            return FALSE;
        }
    }
    return TRUE;
}
#endif

VOID
NTAPI
W32kRgnSetRect(
    _Inout_ PW32K_RGN Rgn,
    _In_ LONG Left,
    _In_ LONG Top,
    _In_ LONG Right,
    _In_ LONG Bottom)
{
    LONG Swap;

    W32kRgnFree(Rgn);
    if (Left > Right)
    {
        Swap = Left;
        Left = Right;
        Right = Swap;
    }
    if (Top > Bottom)
    {
        Swap = Top;
        Top = Bottom;
        Bottom = Swap;
    }
    if (Left == Right || Top == Bottom)
        return;

    Rgn->Count = 1;
    Rgn->Inline.left = Left;
    Rgn->Inline.top = Top;
    Rgn->Inline.right = Right;
    Rgn->Inline.bottom = Bottom;
    Rgn->Extents = Rgn->Inline;
}

static
VOID
W32kRgnTakeBuilder(
    _Inout_ PW32K_RGN Rgn,
    _Inout_ PW32K_RGN_BUILDER Builder)
{
    ASSERT(!Builder->Failed);

    W32kRgnFree(Rgn);
    if (Builder->Count == 1)
    {
        Rgn->Inline = Builder->Rects[0];
        ExFreePoolWithTag(Builder->Rects, W32K_TAG_REGION);
    }
    else if (Builder->Count > 1)
    {
        Rgn->Rects = Builder->Rects;
    }
    else if (Builder->Rects != NULL)
    {
        ExFreePoolWithTag(Builder->Rects, W32K_TAG_REGION);
    }
    Rgn->Count = Builder->Count;
    Rgn->Capacity = Builder->Capacity;
    Builder->Rects = NULL;
    Builder->Count = 0;
    Builder->Capacity = 0;
    W32kRgnComputeExtents(Rgn);
    ASSERT(W32kRgnIsCanonical(Rgn));
}

BOOLEAN
NTAPI
W32kRgnCopy(
    _Inout_ PW32K_RGN Dst,
    _In_ const W32K_RGN *Src)
{
    PRECT Rects = NULL;

    if (Dst == Src)
        return TRUE;

    if (Src->Count > 1)
    {
        Rects = ExAllocatePoolUninitialized(PagedPool, Src->Count * sizeof(RECT), W32K_TAG_REGION);
        if (Rects == NULL)
            return FALSE;
        RtlCopyMemory(Rects, Src->Rects, Src->Count * sizeof(RECT));
    }

    W32kRgnFree(Dst);
    Dst->Count = Src->Count;
    Dst->Capacity = Src->Count;
    Dst->Extents = Src->Extents;
    Dst->Inline = Src->Inline;
    Dst->Rects = Rects;
    return TRUE;
}

static
BOOLEAN
W32kBuilderReserve(
    _Inout_ PW32K_RGN_BUILDER Builder,
    _In_ ULONG Extra)
{
    ULONG Needed;
    ULONG Capacity;
    PRECT Rects;

    if (Builder->Failed)
        return FALSE;
    if (Extra > W32K_RGN_MAX_RECTS - Builder->Count)
    {
        Builder->Failed = TRUE;
        return FALSE;
    }
    Needed = Builder->Count + Extra;
    if (Needed <= Builder->Capacity)
        return TRUE;

    Capacity = Builder->Capacity < 8 ? 8 : Builder->Capacity;
    while (Capacity < Needed)
        Capacity = (Capacity > W32K_RGN_MAX_RECTS / 2) ? W32K_RGN_MAX_RECTS : Capacity * 2;

    Rects = ExAllocatePoolUninitialized(PagedPool, Capacity * sizeof(RECT), W32K_TAG_REGION);
    if (Rects == NULL)
    {
        Builder->Failed = TRUE;
        return FALSE;
    }
    if (Builder->Rects != NULL)
    {
        RtlCopyMemory(Rects, Builder->Rects, Builder->Count * sizeof(RECT));
        ExFreePoolWithTag(Builder->Rects, W32K_TAG_REGION);
    }
    Builder->Rects = Rects;
    Builder->Capacity = Capacity;
    return TRUE;
}

static
VOID
W32kBuilderAbandon(
    _Inout_ PW32K_RGN_BUILDER Builder)
{
    if (Builder->Rects != NULL)
        ExFreePoolWithTag(Builder->Rects, W32K_TAG_REGION);
    Builder->Rects = NULL;
    Builder->Count = 0;
    Builder->Capacity = 0;
}

/* Commits the band just appended after the committed rectangles, merging it into the previous band when it continues it */
static
VOID
W32kBuilderCommitBand(
    _Inout_ PW32K_RGN_BUILDER Builder,
    _In_ ULONG Count)
{
    PRECT Previous;
    PRECT Band;
    ULONG Index;

    if (Count == 0)
        return;

    Band = &Builder->Rects[Builder->Count];
    if (Builder->BandCount == Count)
    {
        Previous = &Builder->Rects[Builder->BandStart];
        if (Previous[0].bottom == Band[0].top)
        {
            for (Index = 0; Index < Count; Index++)
            {
                if (Previous[Index].left != Band[Index].left || Previous[Index].right != Band[Index].right)
                    break;
            }
            if (Index == Count)
            {
                for (Index = 0; Index < Count; Index++)
                    Previous[Index].bottom = Band[0].bottom;
                return;
            }
        }
    }

    Builder->BandStart = Builder->Count;
    Builder->BandCount = Count;
    Builder->Count += Count;
}

static
BOOLEAN
W32kRgnOpKeeps(
    _In_ INT Mode,
    _In_ BOOLEAN InA,
    _In_ BOOLEAN InB)
{
    switch (Mode)
    {
    case RGN_AND:
        return InA && InB;
    case RGN_OR:
        return InA || InB;
    case RGN_XOR:
        return InA != InB;
    case RGN_DIFF:
        return InA && !InB;
    default:
        ASSERT(FALSE);
        return FALSE;
    }
}

/* Appends the intervals of one band of the result; the caller commits them */
static
ULONG
W32kRgnCombineBand(
    _Inout_ PW32K_RGN_BUILDER Builder,
    _In_reads_(CountA) const RECT *A,
    _In_ ULONG CountA,
    _In_reads_(CountB) const RECT *B,
    _In_ ULONG CountB,
    _In_ INT Mode,
    _In_ LONG Top,
    _In_ LONG Bottom)
{
    ULONG EdgeA = 0;
    ULONG EdgeB = 0;
    ULONG Emitted = 0;
    BOOLEAN InA = FALSE;
    BOOLEAN InB = FALSE;
    BOOLEAN Inside = FALSE;
    BOOLEAN Now;
    LONG Start = 0;
    LONG XA;
    LONG XB;
    LONG X;
    PRECT Out;

    ASSERT(Top < Bottom);

    if (!W32kBuilderReserve(Builder, CountA + CountB))
        return 0;
    Out = &Builder->Rects[Builder->Count];

    while (EdgeA < CountA * 2 || EdgeB < CountB * 2)
    {
        XA = (EdgeA < CountA * 2) ? ((EdgeA & 1) ? A[EdgeA / 2].right : A[EdgeA / 2].left) : MAXLONG;
        XB = (EdgeB < CountB * 2) ? ((EdgeB & 1) ? B[EdgeB / 2].right : B[EdgeB / 2].left) : MAXLONG;
        X = XA < XB ? XA : XB;
        if (EdgeA < CountA * 2 && XA == X)
        {
            InA = !(EdgeA & 1);
            EdgeA++;
        }
        if (EdgeB < CountB * 2 && XB == X)
        {
            InB = !(EdgeB & 1);
            EdgeB++;
        }

        Now = W32kRgnOpKeeps(Mode, InA, InB);
        if (Now && !Inside)
        {
            Start = X;
        }
        else if (!Now && Inside)
        {
            ASSERT(Start < X);
            ASSERT(Emitted < CountA + CountB);
            Out[Emitted].left = Start;
            Out[Emitted].right = X;
            Out[Emitted].top = Top;
            Out[Emitted].bottom = Bottom;
            Emitted++;
        }
        Inside = Now;
    }
    ASSERT(!Inside);
    return Emitted;
}

static
ULONG
W32kRgnBandEnd(
    _In_ const RECT *Rects,
    _In_ ULONG Count,
    _In_ ULONG Start)
{
    ULONG End = Start + 1;

    while (End < Count && Rects[End].top == Rects[Start].top)
        End++;
    return End;
}

BOOLEAN
NTAPI
W32kRgnCombine(
    _Inout_ PW32K_RGN Dst,
    _In_ const W32K_RGN *A,
    _In_ const W32K_RGN *B,
    _In_ INT Mode)
{
    W32K_RGN_BUILDER Builder;
    const RECT *RectsA = W32kRgnRects(A);
    const RECT *RectsB = W32kRgnRects(B);
    ULONG BandA = 0;
    ULONG BandB = 0;
    ULONG EndA;
    ULONG EndB;
    BOOLEAN InA;
    BOOLEAN InB;
    LONG Y;
    LONG Next;

    if (Mode == RGN_COPY)
        return W32kRgnCopy(Dst, A);
    if (Mode < RGN_AND || Mode > RGN_DIFF)
        return FALSE;

    RtlZeroMemory(&Builder, sizeof(Builder));

    if (A->Count == 0 && B->Count == 0)
    {
        W32kRgnTakeBuilder(Dst, &Builder);
        return TRUE;
    }
    if (A->Count == 0)
        Y = RectsB[0].top;
    else if (B->Count == 0)
        Y = RectsA[0].top;
    else
        Y = RectsA[0].top < RectsB[0].top ? RectsA[0].top : RectsB[0].top;

    for (;;)
    {
        while (BandA < A->Count && RectsA[BandA].bottom <= Y)
            BandA = W32kRgnBandEnd(RectsA, A->Count, BandA);
        while (BandB < B->Count && RectsB[BandB].bottom <= Y)
            BandB = W32kRgnBandEnd(RectsB, B->Count, BandB);
        if (BandA >= A->Count && BandB >= B->Count)
            break;

        InA = BandA < A->Count && RectsA[BandA].top <= Y;
        InB = BandB < B->Count && RectsB[BandB].top <= Y;
        Next = MAXLONG;
        if (BandA < A->Count)
            Next = InA ? RectsA[BandA].bottom : RectsA[BandA].top;
        if (BandB < B->Count)
        {
            if (InB && RectsB[BandB].bottom < Next)
                Next = RectsB[BandB].bottom;
            else if (!InB && RectsB[BandB].top < Next)
                Next = RectsB[BandB].top;
        }
        ASSERT(Next > Y);

        if (InA || InB)
        {
            EndA = InA ? W32kRgnBandEnd(RectsA, A->Count, BandA) : BandA;
            EndB = InB ? W32kRgnBandEnd(RectsB, B->Count, BandB) : BandB;
            W32kBuilderCommitBand(&Builder,
                                  W32kRgnCombineBand(&Builder, &RectsA[BandA], EndA - BandA, &RectsB[BandB],
                                                     EndB - BandB, Mode, Y, Next));
            if (Builder.Failed)
            {
                W32kBuilderAbandon(&Builder);
                return FALSE;
            }
        }
        Y = Next;
    }

    W32kRgnTakeBuilder(Dst, &Builder);
    return TRUE;
}

BOOLEAN
NTAPI
W32kRgnCombineRect(
    _Inout_ PW32K_RGN Dst,
    _In_ const W32K_RGN *A,
    _In_ LPCRECT Rect,
    _In_ INT Mode)
{
    W32K_RGN RectRgn;
    BOOLEAN Result;

    W32kRgnInitialize(&RectRgn);
    W32kRgnSetRect(&RectRgn, Rect->left, Rect->top, Rect->right, Rect->bottom);
    Result = W32kRgnCombine(Dst, A, &RectRgn, Mode);
    W32kRgnFree(&RectRgn);
    return Result;
}

VOID
NTAPI
W32kRgnOffset(
    _Inout_ PW32K_RGN Rgn,
    _In_ LONG X,
    _In_ LONG Y)
{
    PRECT Rects = Rgn->Rects != NULL ? Rgn->Rects : &Rgn->Inline;
    ULONG Index;

    if (Rgn->Count == 0)
        return;
    for (Index = 0; Index < Rgn->Count; Index++)
    {
        Rects[Index].left += X;
        Rects[Index].right += X;
        Rects[Index].top += Y;
        Rects[Index].bottom += Y;
    }
    Rgn->Extents.left += X;
    Rgn->Extents.right += X;
    Rgn->Extents.top += Y;
    Rgn->Extents.bottom += Y;
}

VOID
NTAPI
W32kRgnMirror(
    _Inout_ PW32K_RGN Rgn,
    _In_ LONG Width)
{
    PRECT Rects = Rgn->Rects != NULL ? Rgn->Rects : &Rgn->Inline;
    ULONG Start, End, Index;
    RECT Swap;
    LONG Left;

    if (Rgn->Count == 0)
        return;
    ASSERT(Rgn->Rects != NULL || Rgn->Count == 1);
    ASSERT(W32kRgnIsCanonical(Rgn));
    for (Index = 0; Index < Rgn->Count; Index++)
    {
        Left = Rects[Index].left;
        Rects[Index].left = Width - Rects[Index].right;
        Rects[Index].right = Width - Left;
    }
    for (Start = 0; Start < Rgn->Count; Start = End)
    {
        for (End = Start + 1; End < Rgn->Count && Rects[End].top == Rects[Start].top; End++)
            NOTHING;
        for (Index = 0; Index < (End - Start) / 2; Index++)
        {
            Swap = Rects[Start + Index];
            Rects[Start + Index] = Rects[End - 1 - Index];
            Rects[End - 1 - Index] = Swap;
        }
    }
    Left = Rgn->Extents.left;
    Rgn->Extents.left = Width - Rgn->Extents.right;
    Rgn->Extents.right = Width - Left;
    ASSERT(W32kRgnIsCanonical(Rgn));
}

INT
NTAPI
W32kRgnComplexity(
    _In_ const W32K_RGN *Rgn)
{
    if (Rgn->Count == 0)
        return NULLREGION;
    return Rgn->Count == 1 ? SIMPLEREGION : COMPLEXREGION;
}

BOOLEAN
NTAPI
W32kRgnPtIn(
    _In_ const W32K_RGN *Rgn,
    _In_ LONG X,
    _In_ LONG Y)
{
    const RECT *Rects = W32kRgnRects(Rgn);
    ULONG Index;

    if (Rgn->Count == 0 || X < Rgn->Extents.left || X >= Rgn->Extents.right || Y < Rgn->Extents.top ||
        Y >= Rgn->Extents.bottom)
        return FALSE;
    for (Index = 0; Index < Rgn->Count; Index++)
    {
        if (Rects[Index].top > Y)
            break;
        if (Y < Rects[Index].bottom && X >= Rects[Index].left && X < Rects[Index].right)
            return TRUE;
    }
    return FALSE;
}

BOOLEAN
NTAPI
W32kRgnRectIn(
    _In_ const W32K_RGN *Rgn,
    _In_ LPCRECT Rect)
{
    const RECT *Rects = W32kRgnRects(Rgn);
    RECT Normal = *Rect;
    LONG Swap;
    ULONG Index;

    if (Normal.left > Normal.right)
    {
        Swap = Normal.left;
        Normal.left = Normal.right;
        Normal.right = Swap;
    }
    if (Normal.top > Normal.bottom)
    {
        Swap = Normal.top;
        Normal.top = Normal.bottom;
        Normal.bottom = Swap;
    }
    for (Index = 0; Index < Rgn->Count; Index++)
    {
        if (Rects[Index].top >= Normal.bottom)
            break;
        if (Rects[Index].bottom > Normal.top && Rects[Index].right > Normal.left && Rects[Index].left < Normal.right)
            return TRUE;
    }
    return FALSE;
}

BOOLEAN
NTAPI
W32kRgnEqual(
    _In_ const W32K_RGN *A,
    _In_ const W32K_RGN *B)
{
    if (A->Count != B->Count)
        return FALSE;
    return RtlCompareMemory(W32kRgnRects(A), W32kRgnRects(B), A->Count * sizeof(RECT)) == A->Count * sizeof(RECT);
}

BOOLEAN
NTAPI
W32kRgnSetRects(
    _Inout_ PW32K_RGN Rgn,
    _In_reads_(Count) const RECT *Rects,
    _In_ ULONG Count)
{
    W32K_RGN Result;
    ULONG Index;

    W32kRgnInitialize(&Result);
    for (Index = 0; Index < Count; Index++)
    {
        if (Rects[Index].left >= Rects[Index].right || Rects[Index].top >= Rects[Index].bottom)
            continue;
        if (!W32kRgnCombineRect(&Result, &Result, &Rects[Index], RGN_OR))
        {
            W32kRgnFree(&Result);
            return FALSE;
        }
    }
    W32kRgnFree(Rgn);
    *Rgn = Result;
    return TRUE;
}

typedef struct _W32K_POLY_EDGE
{
    LONG Top;
    LONG Bottom;
    LONG X;
    LONG Y;
    LONGLONG Dx;
    LONGLONG Dy;
    LONG Direction;
} W32K_POLY_EDGE, *PW32K_POLY_EDGE;

typedef struct _W32K_POLY_CROSSING
{
    LONG X;
    LONG Direction;
} W32K_POLY_CROSSING, *PW32K_POLY_CROSSING;

static
VOID
W32kSortPolyEdges(
    _Inout_updates_(Count) PW32K_POLY_EDGE Edges,
    _In_ ULONG Count)
{
    W32K_POLY_EDGE Key;
    ULONG Gap;
    ULONG Outer;
    ULONG Inner;

    for (Gap = Count / 2; Gap > 0; Gap /= 2)
    {
        for (Outer = Gap; Outer < Count; Outer++)
        {
            Key = Edges[Outer];
            for (Inner = Outer; Inner >= Gap && Edges[Inner - Gap].Top > Key.Top; Inner -= Gap)
                Edges[Inner] = Edges[Inner - Gap];
            Edges[Inner] = Key;
        }
    }
}

/* The first pixel column at or right of the edge on scanline Y */
static
LONG
W32kPolyEdgeColumn(
    _In_ const W32K_POLY_EDGE *Edge,
    _In_ LONG Y)
{
    LONGLONG Rows = (LONGLONG)Y - Edge->Y;
    LONGLONG Numerator;
    LONGLONG Step;
    LONGLONG Column;
    double Exact;

    ASSERT(Edge->Dy > 0);
    ASSERT(Rows >= 0 && Rows < Edge->Dy);
    if (Rows <= MAXLONG && Edge->Dx <= MAXLONG && Edge->Dx >= -(LONGLONG)MAXLONG)
    {
        Numerator = Rows * Edge->Dx;
        Step = Numerator / Edge->Dy;
        if (Numerator % Edge->Dy != 0 && Numerator > 0)
            Step++;
    }
    else
    {
        Exact = (double)Rows * (double)Edge->Dx / (double)Edge->Dy;
        Step = (LONGLONG)Exact;
        if ((double)Step < Exact)
            Step++;
    }
    Column = (LONGLONG)Edge->X + Step;
    if (Column > MAXLONG)
        return MAXLONG;
    if (Column < -(LONGLONG)MAXLONG - 1)
        return MINLONG;
    return (LONG)Column;
}

static
BOOLEAN
W32kPolyEmitBand(
    _Inout_ PW32K_RGN_BUILDER Builder,
    _Inout_updates_(Count) PW32K_POLY_CROSSING Crossings,
    _In_ ULONG Count,
    _In_ INT Mode,
    _In_ LONG Top,
    _In_ LONG Bottom)
{
    W32K_POLY_CROSSING Key;
    ULONG Outer;
    ULONG Inner;
    ULONG Emitted = 0;
    LONG Winding = 0;
    LONG Left = 0;
    LONG Right;
    BOOLEAN Inside;
    PRECT Band;

    for (Outer = 1; Outer < Count; Outer++)
    {
        Key = Crossings[Outer];
        for (Inner = Outer; Inner > 0 && Crossings[Inner - 1].X > Key.X; Inner--)
            Crossings[Inner] = Crossings[Inner - 1];
        Crossings[Inner] = Key;
    }
    if (!W32kBuilderReserve(Builder, Count / 2 + 1))
        return FALSE;
    Band = &Builder->Rects[Builder->Count];
    for (Outer = 0; Outer < Count; Outer++)
    {
        Inside = Mode == WINDING ? Winding != 0 : (Outer & 1) != 0;
        Winding += Crossings[Outer].Direction;
        if (!Inside)
        {
            Left = Crossings[Outer].X;
            continue;
        }
        if (Mode == WINDING && Winding != 0)
            continue;
        Right = Crossings[Outer].X;
        if (Left >= Right)
            continue;
        if (Emitted != 0 && Left <= Band[Emitted - 1].right)
        {
            Band[Emitted - 1].right = max(Band[Emitted - 1].right, Right);
            continue;
        }
        ASSERT(Emitted < Count / 2 + 1);
        Band[Emitted].left = Left;
        Band[Emitted].right = Right;
        Band[Emitted].top = Top;
        Band[Emitted].bottom = Bottom;
        Emitted++;
    }
    W32kBuilderCommitBand(Builder, Emitted);
    return TRUE;
}

/* Scan converts polygons the way the edges cover the top-left corners of the pixels: left edges in, right and bottom edges out */
BOOLEAN
NTAPI
W32kRgnSetPolyPolygon(
    _Inout_ PW32K_RGN Rgn,
    _In_reads_(Polygons) const ULONG *Counts,
    _In_ ULONG Polygons,
    _In_ const POINT *Points,
    _In_ ULONG PointCount,
    _In_ INT Mode)
{
    W32K_RGN_BUILDER Builder;
    PW32K_POLY_CROSSING Crossings;
    PW32K_POLY_EDGE Edges;
    PULONG Active;
    ULONG EdgeCount = 0;
    ULONG ActiveCount = 0;
    ULONG Next = 0;
    ULONG Polygon;
    ULONG Start = 0;
    ULONG Index;
    ULONG Kept;
    LONG Bottom = MINLONG;
    LONG Event;
    LONG Y;
    BOOLEAN Vertical;
    const POINT *From;
    const POINT *To;

    ASSERT(Mode == ALTERNATE || Mode == WINDING);
    if (PointCount > MAXULONG / sizeof(W32K_POLY_EDGE))
        return FALSE;
    Edges = ExAllocatePoolUninitialized(PagedPool, max(PointCount, 1) * sizeof(W32K_POLY_EDGE), W32K_TAG_REGION);
    if (Edges == NULL)
        return FALSE;
    for (Polygon = 0; Polygon < Polygons; Polygon++)
    {
        ASSERT(Counts[Polygon] <= PointCount - Start);
        for (Index = 0; Counts[Polygon] >= 2 && Index < Counts[Polygon]; Index++)
        {
            From = &Points[Start + Index];
            To = &Points[Start + (Index + 1) % Counts[Polygon]];
            if (From->y == To->y)
                continue;
            if (From->y > To->y)
            {
                const POINT *Swap = From;

                From = To;
                To = Swap;
                Edges[EdgeCount].Direction = -1;
            }
            else
            {
                Edges[EdgeCount].Direction = 1;
            }
            Edges[EdgeCount].Top = From->y;
            Edges[EdgeCount].Bottom = To->y;
            Edges[EdgeCount].X = From->x;
            Edges[EdgeCount].Y = From->y;
            Edges[EdgeCount].Dx = (LONGLONG)To->x - From->x;
            Edges[EdgeCount].Dy = (LONGLONG)To->y - From->y;
            Bottom = max(Bottom, To->y);
            EdgeCount++;
        }
        Start += Counts[Polygon];
    }
    W32kRgnFree(Rgn);
    if (EdgeCount == 0)
    {
        ExFreePoolWithTag(Edges, W32K_TAG_REGION);
        return TRUE;
    }
    W32kSortPolyEdges(Edges, EdgeCount);

    Active = ExAllocatePoolUninitialized(PagedPool, EdgeCount * (sizeof(ULONG) + sizeof(W32K_POLY_CROSSING)),
                                         W32K_TAG_REGION);
    if (Active == NULL)
    {
        ExFreePoolWithTag(Edges, W32K_TAG_REGION);
        return FALSE;
    }
    Crossings = (PW32K_POLY_CROSSING)(Active + EdgeCount);
    RtlZeroMemory(&Builder, sizeof(Builder));
    Y = Edges[0].Top;
    while (Y < Bottom && !Builder.Failed)
    {
        while (Next < EdgeCount && Edges[Next].Top <= Y)
            Active[ActiveCount++] = Next++;
        for (Index = Kept = 0; Index < ActiveCount; Index++)
        {
            if (Edges[Active[Index]].Bottom > Y)
                Active[Kept++] = Active[Index];
        }
        ActiveCount = Kept;
        if (ActiveCount == 0)
        {
            if (Next == EdgeCount)
                break;
            Y = Edges[Next].Top;
            continue;
        }

        Event = Next < EdgeCount ? Edges[Next].Top : Bottom;
        Vertical = TRUE;
        for (Index = 0; Index < ActiveCount; Index++)
        {
            const W32K_POLY_EDGE *Edge = &Edges[Active[Index]];

            Crossings[Index].X = W32kPolyEdgeColumn(Edge, Y);
            Crossings[Index].Direction = Edge->Direction;
            Event = min(Event, Edge->Bottom);
            if (Edge->Dx != 0)
                Vertical = FALSE;
        }
        ASSERT(Event > Y);
        if (!Vertical)
            Event = Y + 1;
        if (!W32kPolyEmitBand(&Builder, Crossings, ActiveCount, Mode, Y, Event))
            break;
        Y = Event;
    }
    ExFreePoolWithTag(Active, W32K_TAG_REGION);
    ExFreePoolWithTag(Edges, W32K_TAG_REGION);
    if (Builder.Failed)
    {
        W32kBuilderAbandon(&Builder);
        return FALSE;
    }
    W32kRgnTakeBuilder(Rgn, &Builder);
    return TRUE;
}

/* Region GDI objects */

static
VOID
NTAPI
W32kRegionCleanup(
    _Inout_ PW32K_GDI_OBJECT Object)
{
    PW32K_REGION Region = CONTAINING_RECORD(Object, W32K_REGION, Header);

    W32kRgnFree(&Region->Rgn);
}

VOID
W32kInitializeRegions(VOID)
{
    W32kRegisterGdiCleanup(W32kGdiTypeRegion, W32kRegionCleanup);
}

PW32K_REGION
NTAPI
W32kCreateRegion(
    _Out_ HRGN *Handle)
{
    PW32K_REGION Region;

    Region = W32kCreateGdiObject(W32kGdiTypeRegion, sizeof(W32K_REGION), 0, (PHANDLE)Handle);
    if (Region != NULL)
        W32kRgnInitialize(&Region->Rgn);
    return Region;
}

PW32K_REGION
NTAPI
W32kReferenceRegion(
    _In_opt_ HRGN Handle)
{
    PW32K_GDI_OBJECT Object = W32kReferenceGdiHandle(Handle, W32kGdiTypeRegion);

    return Object != NULL ? CONTAINING_RECORD(Object, W32K_REGION, Header) : NULL;
}

#define W32K_RGN_MIN_COORDINATE (-0x8000000)
#define W32K_RGN_MAX_COORDINATE 0x7FFFFFF

/* Region coordinates are 28-bit device coordinates */
static
BOOLEAN
W32kRgnCoordinateValid64(
    _In_ LONGLONG Coordinate)
{
    return Coordinate >= W32K_RGN_MIN_COORDINATE && Coordinate <= W32K_RGN_MAX_COORDINATE;
}

static
BOOLEAN
W32kRgnCoordinateValid(
    _In_ LONG Coordinate)
{
    return W32kRgnCoordinateValid64(Coordinate);
}

static
HRGN
W32kCreateRectRegionHandle(
    _In_ LONG Left,
    _In_ LONG Top,
    _In_ LONG Right,
    _In_ LONG Bottom)
{
    PW32K_REGION Region;
    HRGN Handle;

    Region = W32kCreateRegion(&Handle);
    if (Region == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    W32kRgnSetRect(&Region->Rgn, Left, Top, Right, Bottom);
    W32kDereferenceGdiObject(Region);
    return Handle;
}

HRGN
NTAPI
NtGdiCreateRectRgn(
    _In_ INT Left,
    _In_ INT Top,
    _In_ INT Right,
    _In_ INT Bottom)
{
    PAGED_CODE();

    if (!W32kRgnCoordinateValid(Left) || !W32kRgnCoordinateValid(Top) ||
        !W32kRgnCoordinateValid(Right) || !W32kRgnCoordinateValid(Bottom))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    return W32kCreateRectRegionHandle(Left, Top, Right, Bottom);
}

BOOL
NTAPI
NtGdiSetRectRgn(
    _In_ HRGN Handle,
    _In_ INT Left,
    _In_ INT Top,
    _In_ INT Right,
    _In_ INT Bottom)
{
    PW32K_REGION Region;

    PAGED_CODE();

    Region = W32kReferenceRegion(Handle);
    if (Region == NULL)
        return FALSE;
    W32kLockRegions();
    W32kRgnSetRect(&Region->Rgn, Left, Top, Right, Bottom);
    W32kUnlockRegions();
    W32kDereferenceGdiObject(Region);
    return TRUE;
}

INT
NTAPI
NtGdiCombineRgn(
    _In_ HRGN Destination,
    _In_ HRGN Source1,
    _In_opt_ HRGN Source2,
    _In_ INT Mode)
{
    PW32K_REGION Dst;
    PW32K_REGION A;
    PW32K_REGION B = NULL;
    INT Result = ERROR;

    PAGED_CODE();

    if (Mode < RGN_AND || Mode > RGN_COPY)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return ERROR;
    }
    Dst = W32kReferenceRegion(Destination);
    if (Dst == NULL)
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return ERROR;
    }
    A = W32kReferenceRegion(Source1);
    if (A != NULL && Mode != RGN_COPY)
        B = W32kReferenceRegion(Source2);
    if (A == NULL || (Mode != RGN_COPY && B == NULL))
        W32kSetLastError(ERROR_INVALID_HANDLE);

    if (A != NULL && (Mode == RGN_COPY || B != NULL))
    {
        W32kLockRegions();
        if (W32kRgnCombine(&Dst->Rgn, &A->Rgn, B != NULL ? &B->Rgn : &A->Rgn, Mode))
            Result = W32kRgnComplexity(&Dst->Rgn);
        W32kUnlockRegions();
    }

    if (B != NULL)
        W32kDereferenceGdiObject(B);
    if (A != NULL)
        W32kDereferenceGdiObject(A);
    W32kDereferenceGdiObject(Dst);
    return Result;
}

INT
NTAPI
NtGdiOffsetRgn(
    _In_ HRGN Handle,
    _In_ INT X,
    _In_ INT Y)
{
    PW32K_REGION Region;
    INT Result;

    PAGED_CODE();

    Region = W32kReferenceRegion(Handle);
    if (Region == NULL)
        return ERROR;
    W32kLockRegions();
    Result = W32kRgnComplexity(&Region->Rgn);
    if (Result != NULLREGION)
    {
        const RECT *Extents = &Region->Rgn.Extents;

        if (W32kRgnCoordinateValid64((LONGLONG)Extents->left + X) &&
            W32kRgnCoordinateValid64((LONGLONG)Extents->right + X) &&
            W32kRgnCoordinateValid64((LONGLONG)Extents->top + Y) &&
            W32kRgnCoordinateValid64((LONGLONG)Extents->bottom + Y))
        {
            W32kRgnOffset(&Region->Rgn, X, Y);
        }
        else
        {
            Result = ERROR;
        }
    }
    W32kUnlockRegions();
    W32kDereferenceGdiObject(Region);
    return Result;
}

INT
NTAPI
NtGdiGetRgnBox(
    _In_ HRGN Handle,
    _Out_ LPRECT Rect)
{
    PW32K_REGION Region;
    RECT Box;
    INT Result;

    PAGED_CODE();

    Region = W32kReferenceRegion(Handle);
    if (Region == NULL)
        return ERROR;
    W32kLockRegions();
    Box = Region->Rgn.Extents;
    Result = W32kRgnComplexity(&Region->Rgn);
    W32kUnlockRegions();
    W32kDereferenceGdiObject(Region);

    _SEH2_TRY
    {
        ProbeForWrite(Rect, sizeof(*Rect), sizeof(ULONG));
        *Rect = Box;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Result = ERROR;
    }
    _SEH2_END;
    return Result;
}

BOOL
NTAPI
NtGdiPtInRegion(
    _In_ HRGN Handle,
    _In_ INT X,
    _In_ INT Y)
{
    PW32K_REGION Region;
    BOOL Result;

    PAGED_CODE();

    Region = W32kReferenceRegion(Handle);
    if (Region == NULL)
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    W32kLockRegions();
    Result = W32kRgnPtIn(&Region->Rgn, X, Y);
    W32kUnlockRegions();
    W32kDereferenceGdiObject(Region);
    return Result;
}

BOOL
NTAPI
NtGdiRectInRegion(
    _In_ HRGN Handle,
    _In_ LPRECT Rect)
{
    PW32K_REGION Region;
    RECT Local;
    BOOL Result;

    PAGED_CODE();

    _SEH2_TRY
    {
        ProbeForRead(Rect, sizeof(*Rect), sizeof(ULONG));
        Local = *Rect;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;

    Region = W32kReferenceRegion(Handle);
    if (Region == NULL)
        return FALSE;
    W32kLockRegions();
    Result = W32kRgnRectIn(&Region->Rgn, &Local);
    W32kUnlockRegions();
    W32kDereferenceGdiObject(Region);
    return Result;
}

BOOL
NTAPI
NtGdiEqualRgn(
    _In_ HRGN Handle1,
    _In_ HRGN Handle2)
{
    PW32K_REGION A;
    PW32K_REGION B;
    BOOL Result = FALSE;

    PAGED_CODE();

    A = W32kReferenceRegion(Handle1);
    if (A == NULL)
        return ERROR;
    B = W32kReferenceRegion(Handle2);
    if (B != NULL)
    {
        W32kLockRegions();
        Result = W32kRgnEqual(&A->Rgn, &B->Rgn);
        W32kUnlockRegions();
        W32kDereferenceGdiObject(B);
    }
    else
    {
        Result = ERROR;
    }
    W32kDereferenceGdiObject(A);
    return Result;
}

DWORD
NTAPI
NtGdiGetRegionData(
    _In_ HRGN Handle,
    _In_ DWORD Count,
    _Out_writes_bytes_opt_(Count) LPRGNDATA Data)
{
    RGNDATAHEADER Header;
    PW32K_REGION Region;
    PRECT Rects = NULL;
    ULONG RectBytes;
    ULONG Size;

    PAGED_CODE();

    Region = W32kReferenceRegion(Handle);
    if (Region == NULL)
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return 0;
    }

    W32kLockRegions();
    RectBytes = Region->Rgn.Count * sizeof(RECT);
    Size = FIELD_OFFSET(RGNDATA, Buffer) + RectBytes;
    if (Data != NULL && Count >= Size)
    {
        Header.dwSize = sizeof(RGNDATAHEADER);
        Header.iType = RDH_RECTANGLES;
        Header.nCount = Region->Rgn.Count;
        Header.nRgnSize = RectBytes;
        Header.rcBound = Region->Rgn.Extents;
        if (RectBytes != 0)
        {
            Rects = ExAllocatePoolUninitialized(PagedPool, RectBytes, W32K_TAG_REGION);
            if (Rects != NULL)
                RtlCopyMemory(Rects, W32kRgnRects(&Region->Rgn), RectBytes);
        }
    }
    W32kUnlockRegions();
    W32kDereferenceGdiObject(Region);

    if (Data == NULL)
        return Size;
    if (Count < Size)
        return 0;
    if (RectBytes != 0 && Rects == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }

    _SEH2_TRY
    {
        ProbeForWrite(Data, Size, sizeof(ULONG));
        Data->rdh = Header;
        if (RectBytes != 0)
            RtlCopyMemory(Data->Buffer, Rects, RectBytes);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Size = 0;
    }
    _SEH2_END;

    if (Rects != NULL)
        ExFreePoolWithTag(Rects, W32K_TAG_REGION);
    return Size;
}

#define W32K_RGN_XFORM_LIMIT 134217728.0

static
LONGLONG
W32kRgnFloor(
    _In_ double Value)
{
    LONGLONG Result = (LONGLONG)Value;

    if ((double)Result > Value)
        Result--;
    return Result;
}

/* A transformed coordinate is rounded to a sixteenth of a pixel and then to the pixel, as a world transform rounds */
static
BOOLEAN
W32kRgnXformCoordinate(
    _In_ double Value,
    _Out_ PLONG Coordinate)
{
    LONGLONG Fix;

    if (!(Value > -W32K_RGN_XFORM_LIMIT && Value < W32K_RGN_XFORM_LIMIT))
        return FALSE;
    Fix = W32kRgnFloor(Value * 16.0 + 0.5);
    *Coordinate = (LONG)W32kRgnFloor(((double)Fix + 8.0) / 16.0);
    return W32kRgnCoordinateValid(*Coordinate);
}

static
BOOLEAN
W32kRgnXformPoint(
    _In_ const XFORM *Xform,
    _In_ LONG X,
    _In_ LONG Y,
    _Out_ PPOINT Point)
{
    return W32kRgnXformCoordinate((double)X * Xform->eM11 + (double)Y * Xform->eM21 + Xform->eDx, &Point->x) &&
           W32kRgnXformCoordinate((double)X * Xform->eM12 + (double)Y * Xform->eM22 + Xform->eDy, &Point->y);
}

/* Each rectangle becomes the polygon of its transformed corners; the polygons of disjoint rectangles never overlap */
static
NTSTATUS
W32kRgnSetTransformedRects(
    _Inout_ PW32K_RGN Rgn,
    _In_ const XFORM *Xform,
    _In_reads_(Count) const RECT *Rects,
    _In_ ULONG Count)
{
    PPOINT Points;
    PULONG Counts;
    ULONG Polygons = 0;
    ULONG Index;
    NTSTATUS Status = STATUS_SUCCESS;

    if (Count > W32K_RGN_MAX_RECTS)
        return STATUS_NO_MEMORY;
    Points = ExAllocatePoolUninitialized(PagedPool, (SIZE_T)max(Count, 1) * 4 * sizeof(POINT), W32K_TAG_REGION);
    Counts = ExAllocatePoolUninitialized(PagedPool, (SIZE_T)max(Count, 1) * sizeof(ULONG), W32K_TAG_REGION);
    if (Points == NULL || Counts == NULL)
        Status = STATUS_NO_MEMORY;
    for (Index = 0; NT_SUCCESS(Status) && Index < Count; Index++)
    {
        const RECT *Rect = &Rects[Index];
        PPOINT Corners = &Points[(SIZE_T)Polygons * 4];

        if (Rect->left >= Rect->right || Rect->top >= Rect->bottom)
            continue;
        if (!W32kRgnXformPoint(Xform, Rect->left, Rect->top, &Corners[0]) ||
            !W32kRgnXformPoint(Xform, Rect->right, Rect->top, &Corners[1]) ||
            !W32kRgnXformPoint(Xform, Rect->right, Rect->bottom, &Corners[2]) ||
            !W32kRgnXformPoint(Xform, Rect->left, Rect->bottom, &Corners[3]))
        {
            Status = STATUS_INVALID_PARAMETER;
            break;
        }
        Counts[Polygons++] = 4;
    }
    ASSERT(Polygons <= Count);
    if (NT_SUCCESS(Status) && !W32kRgnSetPolyPolygon(Rgn, Counts, Polygons, Points, Polygons * 4, WINDING))
        Status = STATUS_NO_MEMORY;
    if (Counts != NULL)
        ExFreePoolWithTag(Counts, W32K_TAG_REGION);
    if (Points != NULL)
        ExFreePoolWithTag(Points, W32K_TAG_REGION);
    return Status;
}

BOOLEAN
NTAPI
W32kRgnTransform(
    _Inout_ PW32K_RGN Rgn,
    _In_ const W32K_RGN *Source,
    _In_ const XFORM *Xform)
{
    W32K_RGN Result;

    ASSERT(Rgn != Source);
    W32kRgnInitialize(&Result);
    if (!NT_SUCCESS(W32kRgnSetTransformedRects(&Result, Xform, W32kRgnRects(Source), Source->Count)))
    {
        W32kRgnFree(&Result);
        return FALSE;
    }
    W32kRgnFree(Rgn);
    *Rgn = Result;
    return TRUE;
}

HRGN
NTAPI
NtGdiExtCreateRegion(
    _In_opt_ LPXFORM Transform,
    _In_ DWORD Count,
    _In_reads_bytes_(Count) LPRGNDATA Data)
{
    RGNDATAHEADER Header;
    PW32K_REGION Region;
    PRECT Rects = NULL;
    ULONG RectBytes = 0;
    XFORM Xform;
    W32K_RGN Rgn;
    HRGN Handle;
    NTSTATUS Status;

    PAGED_CODE();

    if (Data == NULL || Count < sizeof(RGNDATAHEADER))
        return NULL;

    _SEH2_TRY
    {
        if (Transform != NULL)
        {
            ProbeForRead(Transform, sizeof(XFORM), sizeof(ULONG));
            Xform = *Transform;
        }
        ProbeForRead(Data, Count, sizeof(ULONG));
        Header = Data->rdh;
        if (Header.dwSize >= sizeof(RGNDATAHEADER) && Header.nCount != 0 &&
            Header.nCount <= (Count - FIELD_OFFSET(RGNDATA, Buffer)) / sizeof(RECT))
        {
            RectBytes = Header.nCount * sizeof(RECT);
            Rects = ExAllocatePoolUninitialized(PagedPool, RectBytes, W32K_TAG_REGION);
            if (Rects != NULL)
                RtlCopyMemory(Rects, Data->Buffer, RectBytes);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        if (Rects != NULL)
            ExFreePoolWithTag(Rects, W32K_TAG_REGION);
        _SEH2_YIELD(return NULL);
    }
    _SEH2_END;

    if (Header.dwSize < sizeof(RGNDATAHEADER))
        return NULL;
    if (Header.nCount != 0 && RectBytes == 0)
        return NULL;
    if (RectBytes != 0 && Rects == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    W32kRgnInitialize(&Rgn);
    if (Transform != NULL)
        Status = W32kRgnSetTransformedRects(&Rgn, &Xform, Rects, Header.nCount);
    else
        Status = W32kRgnSetRects(&Rgn, Rects, Header.nCount) ? STATUS_SUCCESS : STATUS_NO_MEMORY;
    if (Rects != NULL)
        ExFreePoolWithTag(Rects, W32K_TAG_REGION);
    if (!NT_SUCCESS(Status))
    {
        W32kRgnFree(&Rgn);
        /* FIXME: the error of a transform that leaves the coordinate range is not measured */
        W32kSetLastError(Status == STATUS_NO_MEMORY ? ERROR_NOT_ENOUGH_MEMORY : ERROR_INVALID_PARAMETER);
        return NULL;
    }

    Region = W32kCreateRegion(&Handle);
    if (Region == NULL)
    {
        W32kRgnFree(&Rgn);
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    W32kLockRegions();
    W32kRgnFree(&Region->Rgn);
    Region->Rgn = Rgn;
    W32kUnlockRegions();
    W32kDereferenceGdiObject(Region);
    return Handle;
}

#define W32K_MAX_ELLIPSE 0x7FFF

/* One corner arc, walked in steps that keep the chords close to it: value, first difference and the second differences at both ends of the step, in 1/4096 pixel */
typedef struct _W32K_ARC_AXIS
{
    LONGLONG Value;
    LONGLONG Step;
    LONGLONG Bend;
    LONGLONG NextBend;
} W32K_ARC_AXIS, *PW32K_ARC_AXIS;

#define W32K_ARC_PIXEL 4096
#define W32K_ARC_BEND (4 * W32K_ARC_PIXEL)
/* The corner starts a quarter pixel outside of the box, and its arc is a Bezier curve with this handle, in 1/65536 */
#define W32K_ARC_OUTSET (W32K_ARC_PIXEL / 4)
#define W32K_ARC_HANDLE 36831

static
VOID
W32kArcInit(
    _Out_ PW32K_ARC_AXIS Axis,
    _In_ LONGLONG P0,
    _In_ LONGLONG P1,
    _In_ LONGLONG P2,
    _In_ LONGLONG P3,
    _In_ LONGLONG Outset)
{
    Axis->Value = P0 - Outset;
    Axis->Step = P3 - P0;
    Axis->Bend = 6 * (P0 - 2 * P1 + P2);
    Axis->NextBend = 6 * (P1 - 2 * P2 + P3);
}

static
BOOLEAN
W32kArcIsBent(
    _In_ const W32K_ARC_AXIS *Axis)
{
    return Axis->Bend > W32K_ARC_BEND || Axis->Bend < -W32K_ARC_BEND || Axis->NextBend > W32K_ARC_BEND ||
           Axis->NextBend < -W32K_ARC_BEND;
}

static
VOID
W32kArcHalve(
    _Inout_ PW32K_ARC_AXIS Axis)
{
    Axis->NextBend = (Axis->Bend + Axis->NextBend) / 8;
    Axis->Bend /= 4;
    Axis->Step = (Axis->Step - Axis->NextBend) / 2;
}

static
VOID
W32kArcDouble(
    _Inout_ PW32K_ARC_AXIS Axis)
{
    Axis->Step = 2 * Axis->Step + Axis->NextBend;
    Axis->NextBend = 4 * (2 * Axis->NextBend - Axis->Bend);
    Axis->Bend *= 4;
}

static
VOID
W32kArcAdvance(
    _Inout_ PW32K_ARC_AXIS Axis)
{
    LONGLONG Bend = Axis->NextBend;

    Axis->Value += Axis->Step;
    Axis->Step += Bend;
    Axis->NextBend = 2 * Bend - Axis->Bend;
    Axis->Bend = Bend;
}

/* Walks one corner arc: Inset[Row] is the first whole pixel that row Row has inside of it */
static
VOID
W32kArcInsets(
    _In_ W32K_ARC_AXIS X,
    _In_ W32K_ARC_AXIS Y,
    _In_ LONG Rows,
    _Out_writes_(Rows) PLONG Inset)
{
    LONGLONG Left;
    LONGLONG Top;
    LONGLONG Edge;
    W32K_ARC_AXIS WideX;
    W32K_ARC_AXIS WideY;
    ULONG Steps = 1;
    LONG Row = 0;

    while (Steps != 0 && Row < Rows)
    {
        if (W32kArcIsBent(&X) || W32kArcIsBent(&Y))
        {
            ASSERT(Steps < 0x80000000);
            W32kArcHalve(&X);
            W32kArcHalve(&Y);
            Steps *= 2;
            continue;
        }
        while (!(Steps & 1))
        {
            WideX = X;
            WideY = Y;
            W32kArcDouble(&WideX);
            W32kArcDouble(&WideY);
            if (W32kArcIsBent(&WideX) || W32kArcIsBent(&WideY))
                break;
            X = WideX;
            Y = WideY;
            Steps /= 2;
        }
        Left = X.Value;
        Top = Y.Value;
        W32kArcAdvance(&X);
        W32kArcAdvance(&Y);
        Steps--;
        for (; Row < Rows && (LONGLONG)Row * W32K_ARC_PIXEL < Y.Value; Row++)
        {
            ASSERT(Y.Value > Top);
            Edge = Left + (X.Value - Left) * ((LONGLONG)Row * W32K_ARC_PIXEL - Top) / (Y.Value - Top);
            Inset[Row] = Edge > 0 ? (LONG)((Edge + W32K_ARC_PIXEL - 1) / W32K_ARC_PIXEL) : 0;
        }
    }
    for (; Row < Rows; Row++)
        Inset[Row] = 0;
}

/* The rows of the upper left corner of an ellipse of Width by Height pixels: Inset[Row] is how far row Row starts in
 * from the box. FIXME: uneven corners and round ones of 12, 24, 31, 35 and 38 pixels can have rows that differ from Windows by a pixel */
static
VOID
W32kEllipseInsets(
    _In_ LONG Width,
    _In_ LONG Height,
    _In_ LONG Rows,
    _Out_writes_(Rows) PLONG Inset)
{
    LONGLONG RadiusX = (LONGLONG)Width * (W32K_ARC_PIXEL / 2) - W32K_ARC_PIXEL / 8;
    LONGLONG RadiusY = (LONGLONG)Height * (W32K_ARC_PIXEL / 2) - W32K_ARC_PIXEL / 8;
    W32K_ARC_AXIS X, Y;

    ASSERT(Width > 0 && Width <= W32K_MAX_ELLIPSE);
    ASSERT(Height > 0 && Height <= W32K_MAX_ELLIPSE);
    W32kArcInit(&X, RadiusX, RadiusX - RadiusX * W32K_ARC_HANDLE / 65536, 0, 0, W32K_ARC_OUTSET);
    W32kArcInit(&Y, 0, 0, RadiusY - RadiusY * W32K_ARC_HANDLE / 65536, RadiusY, W32K_ARC_OUTSET);
    W32kArcInsets(X, Y, Rows, Inset);
}

/* The disc a round pen of Width device pixels leaves around a point: the pixels whose centers its outline encloses.
 * FIXME: discs of 6, 29 and 37 pixels have a row that differs from Windows by a pixel */
#define W32K_PEN_DISC_HANDLE 35940
#define W32K_PEN_DISC_INSET (3 * W32K_ARC_PIXEL / 64)
#define W32K_PEN_DISC_SHIFT (W32K_ARC_PIXEL / 32)

BOOLEAN
NTAPI
W32kRgnSetPenDisc(
    _Inout_ PW32K_RGN Rgn,
    _In_ LONG Width)
{
    W32K_ARC_AXIS X, Y;
    LONGLONG Radius, Handle, Outset;
    LONG Half = (Width - 1) / 2, Row;
    PLONG Insets;
    PRECT Rects;
    BOOLEAN Result;

    ASSERT(Width > 1);
    ASSERT(Width <= W32K_MAX_ELLIPSE);
    Rects = ExAllocatePoolZero(PagedPool, (2 * (SIZE_T)Half + 1) * sizeof(RECT) + ((SIZE_T)Half + 1) * sizeof(LONG),
                               W32K_TAG_REGION);
    if (Rects == NULL)
        return FALSE;
    Insets = (PLONG)&Rects[2 * Half + 1];
    Radius = (LONGLONG)Width * (W32K_ARC_PIXEL / 2) - W32K_PEN_DISC_INSET;
    Handle = Radius - Radius * W32K_PEN_DISC_HANDLE / 65536;
    Outset = Radius - (LONGLONG)Half * W32K_ARC_PIXEL;
    W32kArcInit(&X, Radius, Handle, 0, 0, Outset);
    W32kArcInit(&Y, 0, 0, Handle, Radius, Outset - W32K_PEN_DISC_SHIFT);
    W32kArcInsets(X, Y, Half + 1, Insets);
    for (Row = 0; Row <= 2 * Half; Row++)
    {
        LONG Inset = Insets[min(Row, 2 * Half - Row)];

        ASSERT(Inset >= 0);
        ASSERT(Inset <= Half);
        Rects[Row].left = Inset - Half;
        Rects[Row].right = Half + 1 - Inset;
        Rects[Row].top = Row - Half;
        Rects[Row].bottom = Row - Half + 1;
    }
    Result = W32kRgnSetRects(Rgn, Rects, 2 * (ULONG)Half + 1);
    ExFreePoolWithTag(Rects, W32K_TAG_REGION);
    return Result;
}

static
HRGN
W32kCreateRoundRegion(
    _In_ LONG Left,
    _In_ LONG Top,
    _In_ LONG Right,
    _In_ LONG Bottom,
    _In_ LONG EllipseWidth,
    _In_ LONG EllipseHeight)
{
    W32K_RGN_BUILDER Builder;
    PW32K_REGION Region;
    PLONG Insets;
    LONG Swap;
    LONG Row;
    LONG Rows;
    LONG Inset;
    HRGN Handle;

    if (Left > Right)
    {
        Swap = Left;
        Left = Right;
        Right = Swap;
    }
    if (Top > Bottom)
    {
        Swap = Top;
        Top = Bottom;
        Bottom = Swap;
    }
    /* The last row and column of the box are not part of the region; an empty box has one before its start */
    Right--;
    Bottom--;
    if (EllipseWidth < 0)
        EllipseWidth = -EllipseWidth;
    if (EllipseHeight < 0)
        EllipseHeight = -EllipseHeight;
    if (EllipseWidth > Right - Left)
        EllipseWidth = Right - Left;
    if (EllipseHeight > Bottom - Top)
        EllipseHeight = Bottom - Top;
    if (EllipseWidth < 1 || EllipseHeight < 1 || Right <= Left || Bottom <= Top)
        return W32kCreateRectRegionHandle(Left, Top, Right, Bottom);
    if (EllipseWidth > W32K_MAX_ELLIPSE || EllipseHeight > W32K_MAX_ELLIPSE)
    {
        /* FIXME: corners larger than 32767 pixels are refused instead of drawn */
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    Insets = ExAllocatePoolZero(PagedPool, (EllipseHeight / 2 + 1) * sizeof(LONG), W32K_TAG_REGION);
    if (Insets == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    W32kEllipseInsets(EllipseWidth, EllipseHeight, EllipseHeight / 2 + 1, Insets);

    RtlZeroMemory(&Builder, sizeof(Builder));
    Rows = Bottom - Top;
    for (Row = 0; Row < Rows && !Builder.Failed; Row++)
    {
        if (Row <= EllipseHeight / 2 && Row <= Rows - 1 - Row)
            Inset = Insets[Row];
        else if (Rows - 1 - Row <= EllipseHeight / 2)
            Inset = Insets[Rows - 1 - Row];
        else
            Inset = 0;
        if (Left + Inset >= Right - Inset)
            continue;
        if (!W32kBuilderReserve(&Builder, 1))
            break;
        Builder.Rects[Builder.Count].left = Left + Inset;
        Builder.Rects[Builder.Count].right = Right - Inset;
        Builder.Rects[Builder.Count].top = Top + Row;
        Builder.Rects[Builder.Count].bottom = Top + Row + 1;
        W32kBuilderCommitBand(&Builder, 1);
    }
    ExFreePoolWithTag(Insets, W32K_TAG_REGION);
    if (Builder.Failed)
    {
        W32kBuilderAbandon(&Builder);
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    Region = W32kCreateRegion(&Handle);
    if (Region == NULL)
    {
        W32kBuilderAbandon(&Builder);
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    W32kLockRegions();
    W32kRgnTakeBuilder(&Region->Rgn, &Builder);
    W32kUnlockRegions();
    W32kDereferenceGdiObject(Region);
    return Handle;
}

HRGN
NTAPI
NtGdiCreateRoundRectRgn(
    _In_ INT Left,
    _In_ INT Top,
    _In_ INT Right,
    _In_ INT Bottom,
    _In_ INT EllipseWidth,
    _In_ INT EllipseHeight)
{
    PAGED_CODE();
    return W32kCreateRoundRegion(Left, Top, Right, Bottom, EllipseWidth, EllipseHeight);
}

HRGN
NTAPI
NtGdiCreateEllipticRgn(
    _In_ INT Left,
    _In_ INT Top,
    _In_ INT Right,
    _In_ INT Bottom)
{
    PAGED_CODE();
    return W32kCreateRoundRegion(Left, Top, Right, Bottom, Right > Left ? Right - Left : Left - Right,
                                 Bottom > Top ? Bottom - Top : Top - Bottom);
}

BOOL
NTAPI
NtGdiDeleteObjectApp(
    _In_ HANDLE Object)
{
    ULONG Type;

    PAGED_CODE();

    /* A GDI handle has 32 significant bits */
    Object = (HANDLE)(ULONG_PTR)(ULONG)(ULONG_PTR)Object;
    if ((ULONG_PTR)Object & W32K_GDI_HANDLE_STOCK)
        return TRUE;
    Type = W32K_GDI_HANDLE_TYPE(Object);
    if (!W32kIsGdiType(Type))
        return FALSE;
    if (Type == W32kGdiTypeDc && W32kFullCallbacks.DeleteDc != NULL)
        return W32kFullCallbacks.DeleteDc((HDC)Object);
    /* TODO: objects selected into a DC need their own delete paths */
    return W32kDeleteGdiHandle(Object, (W32K_GDI_TYPE)Type);
}
