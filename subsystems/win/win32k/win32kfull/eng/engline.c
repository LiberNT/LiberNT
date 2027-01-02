/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GDI engine lines, paths and area fills
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "engfullp.h"

#define W32K_BEZIER_STEPS 16
#define W32K_FIX_ONE 16

ULONG
W32kApplyRop2(
    _In_ ULONG Rop2,
    _In_ ULONG Pen,
    _In_ ULONG Destination)
{
    ULONG Table = (Rop2 - 1) & 0x0F;
    ULONG Result = 0;
    ULONG Index;

    for (Index = 0; Index < 4; Index++)
    {
        if (Table & (1UL << Index))
            Result |= ((Index & 2) ? Pen : ~Pen) & ((Index & 1) ? Destination : ~Destination);
    }
    return Result;
}

VOID
W32kPlotRop2(
    _In_ SURFOBJ *Surface,
    _In_opt_ CLIPOBJ *Clip,
    _In_ LONG X,
    _In_ LONG Y,
    _In_ ULONG Color,
    _In_ ULONG Rop2)
{
    ULONG Bits;
    ULONG Mask;

    if (X < 0 || Y < 0 || X >= Surface->sizlBitmap.cx || Y >= Surface->sizlBitmap.cy)
        return;
    if (!W32kEngClipContains(Clip, X, Y))
        return;
    Bits = W32kEngBitsPerPixel(Surface->iBitmapFormat);
    Mask = Bits >= 32 ? MAXULONG : (1UL << Bits) - 1;
    W32kEngPutPixel(Surface, X, Y, W32kApplyRop2(Rop2, Color, W32kEngGetPixel(Surface, X, Y)) & Mask);
}

static
BOOLEAN
W32kLineStyleOn(
    _In_ const W32K_LINE_STYLE *Style)
{
    ULONGLONG Unit;
    ULONG Index = 0;

    ASSERT(Style->Count != 0 && Style->Count <= W32K_MAX_LINE_STYLE);
    ASSERT(Style->Total != 0);
    ASSERT(Style->Denominator != 0);

    Unit = (Style->Position / Style->Denominator) % Style->Total;
    while (Unit >= (ULONGLONG)Style->Lengths[Index % Style->Count])
    {
        Unit -= (ULONGLONG)Style->Lengths[Index % Style->Count];
        Index++;
    }
    ASSERT(Index < Style->Count * 2);
    return ((Index & 1) == 0) != Style->StartGap;
}

BOOL
W32kDrawLine(
    _In_ SURFOBJ *Surface,
    _In_opt_ CLIPOBJ *Clip,
    _In_ BRUSHOBJ *Brush,
    _In_opt_ const POINTL *BrushOrigin,
    _In_ LONG X1,
    _In_ LONG Y1,
    _In_ LONG X2,
    _In_ LONG Y2,
    _In_ ULONG Rop2,
    _Inout_opt_ PW32K_LINE_STYLE Style)
{
    LONGLONG Dx = (LONGLONG)X2 - X1, Dy = (LONGLONG)Y2 - Y1;
    LONGLONG Ax = Dx < 0 ? -Dx : Dx, Ay = Dy < 0 ? -Dy : Dy;
    LONG Sx = Dx < 0 ? -1 : 1, Sy = Dy < 0 ? -1 : 1;
    LONGLONG Error, Steps, Step, Major, Minor;
    LONG X = X1, Y = Y1;
    ULONG Advance = 0;
    BOOLEAN Steep, Biased;

    if (Surface == NULL || Surface->pvScan0 == NULL || W32kEngBitsPerPixel(Surface->iBitmapFormat) == 0)
        return FALSE;
    ASSERT(Brush != NULL);

    Steps = max(Ax, Ay);
    if (Style != NULL)
        Advance = W32kEngLineStyleAdvance(Style, Ax, Ay);
    Major = max(Ax, Ay);
    Minor = min(Ax, Ay);
    Steep = Ax <= Ay;
    /* A pixel exactly between two rows or columns goes on in half of the directions: up and down to the left, up to
     * the right when the line is flat */
    Biased = Dy > 0 ? (Dx <= 0 && Steep) : (Dx < 0 || !Steep);
    Error = 2 * Minor - Major;
    for (Step = 0; Step < Steps; Step++)
    {
        BOOLEAN Aside = Biased ? Error >= 0 : Error > 0;

        if ((Style == NULL || W32kLineStyleOn(Style)) && !W32kEngBrushTransparent(Brush, BrushOrigin, X, Y))
            W32kPlotRop2(Surface, Clip, X, Y, W32kEngBrushColor(Brush, BrushOrigin, X, Y), Rop2);
        if (Style != NULL)
            Style->Position += Advance;
        if (!Steep || Aside)
            X += Sx;
        if (Steep || Aside)
            Y += Sy;
        Error += 2 * Minor - (Aside ? 2 * Major : 0);
    }
    Surface->iUniq++;
    return TRUE;
}

ENGAPI
BOOL
APIENTRY
EngLineTo(
    _Inout_ SURFOBJ *Surface,
    _In_ CLIPOBJ *Clip,
    _In_ BRUSHOBJ *Brush,
    _In_ LONG X1,
    _In_ LONG Y1,
    _In_ LONG X2,
    _In_ LONG Y2,
    _In_opt_ RECTL *Bounds,
    _In_ MIX Mix)
{
    UNREFERENCED_PARAMETER(Bounds);

    if (Brush == NULL)
        return FALSE;
    return W32kDrawLine(Surface, Clip, Brush, NULL, X1, Y1, X2, Y2, Mix & 0xFF, NULL);
}

ENGAPI
BOOL
APIENTRY
EngPaint(
    _In_ SURFOBJ *Surface,
    _In_ CLIPOBJ *Clip,
    _In_ BRUSHOBJ *Brush,
    _In_ POINTL *BrushOrigin,
    _In_ __in_data_source(USER_MODE) MIX Mix)
{
    ULONG Foreground, Background;
    RECTL Bounds;

    if (Surface == NULL)
        return FALSE;

    if (Clip == NULL || Clip->iDComplexity == DC_TRIVIAL)
    {
        Bounds.left = 0;
        Bounds.top = 0;
        Bounds.right = Surface->sizlBitmap.cx;
        Bounds.bottom = Surface->sizlBitmap.cy;
    }
    else
    {
        Bounds = Clip->rclBounds;
    }

    Foreground = W32kEngRop2ToRop3(Mix & 0xFF);
    Background = W32kEngRop2ToRop3((Mix >> 8) & 0xFF);
    if (((Mix >> 8) & 0xFF) == 0)
        Background = Foreground;
    return EngBitBlt(Surface, NULL, NULL, Clip, NULL, &Bounds, NULL, NULL, Brush, BrushOrigin,
                     (ROP4)((Background << 8) | Foreground));
}

typedef struct _W32K_EDGE
{
    LONG X1;
    LONG Y1;
    LONG X2;
    LONG Y2;
    BOOLEAN FigureStart;
} W32K_EDGE, *PW32K_EDGE;

typedef struct _W32K_FLAT_PATH
{
    PW32K_EDGE Edges;
    ULONG Count;
    ULONG Capacity;
    BOOLEAN FigurePending;
} W32K_FLAT_PATH, *PW32K_FLAT_PATH;

static
BOOLEAN
W32kAddEdge(
    _Inout_ PW32K_FLAT_PATH Flat,
    _In_ const POINTFIX *From,
    _In_ const POINTFIX *To)
{
    if (Flat->Count == Flat->Capacity)
    {
        ULONG Capacity = Flat->Capacity ? Flat->Capacity * 2 : 64;
        PW32K_EDGE Edges;

        if (Capacity > MAXULONG / sizeof(W32K_EDGE))
            return FALSE;
        Edges = ExAllocatePoolWithTag(PagedPool, Capacity * sizeof(W32K_EDGE), W32K_TAG_DRAW);
        if (Edges == NULL)
            return FALSE;
        if (Flat->Edges != NULL)
        {
            RtlCopyMemory(Edges, Flat->Edges, Flat->Count * sizeof(W32K_EDGE));
            ExFreePoolWithTag(Flat->Edges, W32K_TAG_DRAW);
        }
        Flat->Edges = Edges;
        Flat->Capacity = Capacity;
    }

    Flat->Edges[Flat->Count].X1 = From->x;
    Flat->Edges[Flat->Count].Y1 = From->y;
    Flat->Edges[Flat->Count].X2 = To->x;
    Flat->Edges[Flat->Count].Y2 = To->y;
    Flat->Edges[Flat->Count].FigureStart = Flat->FigurePending;
    Flat->FigurePending = FALSE;
    Flat->Count++;
    return TRUE;
}

static
POINTFIX
W32kBezierPoint(
    _In_reads_(4) const POINTFIX *Control,
    _In_ LONG Step)
{
    LONGLONG T = Step, U = W32K_BEZIER_STEPS - Step, N = W32K_BEZIER_STEPS;
    LONGLONG Denominator = N * N * N;
    POINTFIX Point;

    Point.x = (FIX)((U * U * U * Control[0].x + 3 * U * U * T * Control[1].x + 3 * U * T * T * Control[2].x +
                     T * T * T * Control[3].x) / Denominator);
    Point.y = (FIX)((U * U * U * Control[0].y + 3 * U * U * T * Control[1].y + 3 * U * T * T * Control[2].y +
                     T * T * T * Control[3].y) / Denominator);
    return Point;
}

static
BOOLEAN
W32kFlattenPath(
    _In_ PATHOBJ *PathObj,
    _In_ BOOLEAN CloseAll,
    _Out_ PW32K_FLAT_PATH Flat)
{
    PATHDATA Data;
    POINTFIX First = {0, 0}, Current = {0, 0};
    BOOLEAN More, Open = FALSE;
    ULONG Index;

    RtlZeroMemory(Flat, sizeof(*Flat));
    PATHOBJ_vEnumStart(PathObj);
    do
    {
        More = PATHOBJ_bEnum(PathObj, &Data);
        if (Data.count == 0)
            continue;

        Index = 0;
        if (Data.flags & PD_BEGINSUBPATH)
        {
            First = Data.pptfx[0];
            Current = First;
            Open = TRUE;
            Flat->FigurePending = TRUE;
            Index = 1;
        }

        if (Data.flags & PD_BEZIERS)
        {
            for (; Index + 2 < Data.count; Index += 3)
            {
                POINTFIX Control[4];
                POINTFIX Previous = Current;
                LONG Step;

                Control[0] = Current;
                Control[1] = Data.pptfx[Index];
                Control[2] = Data.pptfx[Index + 1];
                Control[3] = Data.pptfx[Index + 2];
                for (Step = 1; Step <= W32K_BEZIER_STEPS; Step++)
                {
                    POINTFIX Next = Step == W32K_BEZIER_STEPS ? Control[3] : W32kBezierPoint(Control, Step);

                    if (!W32kAddEdge(Flat, &Previous, &Next))
                        return FALSE;
                    Previous = Next;
                }
                Current = Control[3];
            }
        }
        else
        {
            for (; Index < Data.count; Index++)
            {
                if (!W32kAddEdge(Flat, &Current, &Data.pptfx[Index]))
                    return FALSE;
                Current = Data.pptfx[Index];
            }
        }

        if (Open && (Data.flags & PD_ENDSUBPATH) && (CloseAll || (Data.flags & PD_CLOSEFIGURE)))
        {
            if ((Current.x != First.x || Current.y != First.y) && !W32kAddEdge(Flat, &Current, &First))
                return FALSE;
            Open = FALSE;
        }
    } while (More);

    if (Open && CloseAll && (Current.x != First.x || Current.y != First.y))
        return W32kAddEdge(Flat, &Current, &First);
    return TRUE;
}

static
VOID
W32kFreeFlatPath(
    _Inout_ PW32K_FLAT_PATH Flat)
{
    if (Flat->Edges != NULL)
        ExFreePoolWithTag(Flat->Edges, W32K_TAG_DRAW);
    RtlZeroMemory(Flat, sizeof(*Flat));
}

static
LONG
W32kFixToPixel(
    _In_ LONG Fix)
{
    return (Fix + W32K_FIX_ONE / 2) >> 4;
}

/* The middle of a pixel has whole coordinates: this is the first one at or after the position */
static
LONG
W32kFixToFirstPixel(
    _In_ LONGLONG Fix)
{
    return (LONG)((Fix + W32K_FIX_ONE - 1) >> 4);
}

/* The first pixel of a row that does not lie left of the edge */
static
LONG
W32kEdgeCrossing(
    _In_ const W32K_EDGE *Edge,
    _In_ LONG Row)
{
    BOOLEAN Down = Edge->Y2 > Edge->Y1;
    LONGLONG Left = Down ? Edge->X1 : Edge->X2, Right = Down ? Edge->X2 : Edge->X1;
    LONGLONG Top = Down ? Edge->Y1 : Edge->Y2, Bottom = Down ? Edge->Y2 : Edge->Y1;
    ULONGLONG Height = (ULONGLONG)(Bottom - Top), Depth = (ULONGLONG)(Row - Top);
    ULONGLONG Width = (ULONGLONG)(Right > Left ? Right - Left : Left - Right);
    ULONGLONG Part, Distance;

    ASSERT(Top < Bottom);
    ASSERT(Row >= Top && Row < Bottom);
    Part = Depth * (Width % Height);
    Distance = Depth * (Width / Height) + Part / Height;
    if (Right < Left)
        return W32kFixToFirstPixel(Left - (LONGLONG)Distance);
    return W32kFixToFirstPixel(Left + (LONGLONG)Distance + (Part % Height != 0));
}

typedef struct _W32K_CROSSING
{
    LONG X;
    LONG Winding;
} W32K_CROSSING;

static
VOID
W32kSortCrossings(
    _Inout_updates_(Count) W32K_CROSSING *Crossings,
    _In_ ULONG Count)
{
    ULONG Outer, Inner;

    for (Outer = 1; Outer < Count; Outer++)
    {
        W32K_CROSSING Key = Crossings[Outer];

        for (Inner = Outer; Inner > 0 && Crossings[Inner - 1].X > Key.X; Inner--)
            Crossings[Inner] = Crossings[Inner - 1];
        Crossings[Inner] = Key;
    }
}

static
VOID
W32kFillSpan(
    _In_ SURFOBJ *Surface,
    _In_opt_ CLIPOBJ *Clip,
    _In_ BRUSHOBJ *Brush,
    _In_opt_ POINTL *BrushOrigin,
    _In_ ULONG Rop3,
    _In_ RECTL *Span)
{
    if (Span->left < Span->right)
        EngBitBlt(Surface, NULL, NULL, Clip, NULL, Span, NULL, NULL, Brush, BrushOrigin, (ROP4)((Rop3 << 8) | Rop3));
}

#define W32K_NO_EDGE MAXULONG

/* An edge waits in the list of the first row it crosses and is active from there to its end */
static
BOOL
W32kFillFlatPath(
    _In_ SURFOBJ *Surface,
    _In_opt_ CLIPOBJ *Clip,
    _In_ BRUSHOBJ *Brush,
    _In_opt_ POINTL *BrushOrigin,
    _In_ MIX Mix,
    _In_ FLONG Options,
    _In_ const W32K_FLAT_PATH *Flat)
{
    W32K_CROSSING *Crossings;
    PULONG Next, Active, Waiting;
    LONG Top = MAXLONG, Bottom = MINLONG, Y;
    ULONG Index, Count, Kept, Edges = 0, Rop3;
    BOOLEAN Winding = (Options & FP_WINDINGMODE) != 0;
    RECTL Pending = { 0, 0, 0, 0 };

    if (Flat->Count == 0)
        return TRUE;

    for (Index = 0; Index < Flat->Count; Index++)
    {
        Top = min(Top, min(Flat->Edges[Index].Y1, Flat->Edges[Index].Y2));
        Bottom = max(Bottom, max(Flat->Edges[Index].Y1, Flat->Edges[Index].Y2));
    }
    Top = max(W32kFixToFirstPixel(Top), 0);
    Bottom = min(W32kFixToFirstPixel(Bottom), Surface->sizlBitmap.cy);
    if (Top >= Bottom)
        return TRUE;

    Crossings = ExAllocatePoolWithTag(PagedPool,
                                      (SIZE_T)Flat->Count * (sizeof(W32K_CROSSING) + 2 * sizeof(ULONG)) +
                                          (SIZE_T)(Bottom - Top) * sizeof(ULONG),
                                      W32K_TAG_DRAW);
    if (Crossings == NULL)
        return FALSE;
    Next = (PULONG)(Crossings + Flat->Count);
    Active = Next + Flat->Count;
    Waiting = Active + Flat->Count;
    for (Y = 0; Y < Bottom - Top; Y++)
        Waiting[Y] = W32K_NO_EDGE;
    for (Index = 0; Index < Flat->Count; Index++)
    {
        LONG First = max(W32kFixToFirstPixel(min(Flat->Edges[Index].Y1, Flat->Edges[Index].Y2)), Top);

        if (First >= Bottom || First * W32K_FIX_ONE >= max(Flat->Edges[Index].Y1, Flat->Edges[Index].Y2))
            continue;
        Next[Index] = Waiting[First - Top];
        Waiting[First - Top] = Index;
    }

    Rop3 = W32kEngRop2ToRop3(Mix & 0xFF);
    for (Y = Top; Y < Bottom; Y++)
    {
        LONG Center = Y * W32K_FIX_ONE;
        LONG Depth = 0;

        for (Index = Waiting[Y - Top]; Index != W32K_NO_EDGE; Index = Next[Index])
        {
            ASSERT(Edges < Flat->Count);
            Active[Edges++] = Index;
        }
        Count = 0;
        Kept = 0;
        for (Index = 0; Index < Edges; Index++)
        {
            const W32K_EDGE *Edge = &Flat->Edges[Active[Index]];

            if (Center >= max(Edge->Y1, Edge->Y2))
                continue;
            ASSERT(Center >= min(Edge->Y1, Edge->Y2));
            Active[Kept++] = Active[Index];
            Crossings[Count].X = W32kEdgeCrossing(Edge, Center);
            Crossings[Count].Winding = Edge->Y2 > Edge->Y1 ? 1 : -1;
            Count++;
        }
        Edges = Kept;
        W32kSortCrossings(Crossings, Count);

        for (Index = 0; Index + 1 < Count; Index++)
        {
            BOOLEAN Inside;
            LONG Left, Right;

            Depth += Crossings[Index].Winding;
            Inside = Winding ? (Depth != 0) : ((Index & 1) == 0);
            if (!Inside)
                continue;

            Left = max(Crossings[Index].X, 0);
            Right = min(Crossings[Index + 1].X, Surface->sizlBitmap.cx);
            if (Left >= Right)
                continue;
            if (Pending.left == Left && Pending.right == Right && Pending.bottom == Y)
            {
                Pending.bottom++;
                continue;
            }
            W32kFillSpan(Surface, Clip, Brush, BrushOrigin, Rop3, &Pending);
            Pending.left = Left;
            Pending.right = Right;
            Pending.top = Y;
            Pending.bottom = Y + 1;
        }
    }
    W32kFillSpan(Surface, Clip, Brush, BrushOrigin, Rop3, &Pending);

    ExFreePoolWithTag(Crossings, W32K_TAG_DRAW);
    return TRUE;
}

ENGAPI
BOOL
APIENTRY
EngFillPath(
    _Inout_ SURFOBJ *Surface,
    _In_ PATHOBJ *PathObj,
    _In_ CLIPOBJ *Clip,
    _In_ BRUSHOBJ *Brush,
    _In_ POINTL *BrushOrigin,
    _In_ MIX Mix,
    _In_ FLONG Options)
{
    W32K_FLAT_PATH Flat;
    BOOL Result;

    if (Surface == NULL || PathObj == NULL || Brush == NULL)
        return FALSE;
    if (!W32kFlattenPath(PathObj, TRUE, &Flat))
    {
        W32kFreeFlatPath(&Flat);
        return FALSE;
    }
    Result = W32kFillFlatPath(Surface, Clip, Brush, BrushOrigin, Mix, Options, &Flat);
    W32kFreeFlatPath(&Flat);
    return Result;
}

ENGAPI
BOOL
APIENTRY
EngStrokePath(
    _In_ SURFOBJ *Surface,
    _In_ PATHOBJ *PathObj,
    _In_ CLIPOBJ *Clip,
    _In_ XFORMOBJ *Transform,
    _In_ BRUSHOBJ *Brush,
    _In_ POINTL *BrushOrigin,
    _In_ LINEATTRS *LineAttributes,
    _In_ MIX Mix)
{
    W32K_LINE_STYLE Style;
    W32K_FLAT_PATH Flat;
    ULONGLONG Start = 0;
    ULONG Index;
    BOOLEAN Styled = FALSE;

    UNREFERENCED_PARAMETER(Transform);

    if (Surface == NULL || PathObj == NULL || Brush == NULL)
        return FALSE;
    if (LineAttributes != NULL && (LineAttributes->fl & LA_GEOMETRIC))
    {
        /* FIXME: geometric lines are drawn as solid one-pixel lines */
    }
    else if (LineAttributes != NULL)
    {
        Styled = W32kEngInitLineStyle(Surface, LineAttributes, &Style);
        if (Styled)
            Start = Style.Position;
    }

    if (!W32kFlattenPath(PathObj, FALSE, &Flat))
    {
        W32kFreeFlatPath(&Flat);
        return FALSE;
    }

    for (Index = 0; Index < Flat.Count; Index++)
    {
        const W32K_EDGE *Edge = &Flat.Edges[Index];

        /* FIXME: each figure restarts the style; whether Windows carries it from one figure to the next is not measured */
        if (Styled && Edge->FigureStart)
            Style.Position = Start;
        W32kDrawLine(Surface, Clip, Brush, BrushOrigin, W32kFixToPixel(Edge->X1), W32kFixToPixel(Edge->Y1),
                     W32kFixToPixel(Edge->X2), W32kFixToPixel(Edge->Y2), Mix & 0xFF, Styled ? &Style : NULL);
    }
    if (Styled)
        LineAttributes->elStyleState.l = W32kEngLineStyleState(&Style);
    W32kFreeFlatPath(&Flat);
    return TRUE;
}

ENGAPI
BOOL
APIENTRY
EngStrokeAndFillPath(
    _Inout_ SURFOBJ *Surface,
    _In_ PATHOBJ *PathObj,
    _In_ CLIPOBJ *Clip,
    _In_opt_ XFORMOBJ *Transform,
    _In_ BRUSHOBJ *StrokeBrush,
    _In_ LINEATTRS *LineAttributes,
    _In_ BRUSHOBJ *FillBrush,
    _In_ POINTL *BrushOrigin,
    _In_ __in_data_source(USER_MODE) MIX Mix,
    _In_ __in_data_source(USER_MODE) FLONG Options)
{
    if (FillBrush != NULL && !EngFillPath(Surface, PathObj, Clip, FillBrush, BrushOrigin, Mix, Options))
        return FALSE;
    if (StrokeBrush == NULL)
        return TRUE;
    return EngStrokePath(Surface, PathObj, Clip, Transform, StrokeBrush, BrushOrigin, LineAttributes, Mix);
}
