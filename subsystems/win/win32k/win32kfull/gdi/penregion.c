/*
 * The regions geometric pens cover
 *
 * Copyright 2011 Huw Davies
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "pathp.h"

typedef struct _W32K_PEN_FACE
{
    POINT Start;
    POINT End;
    LONG Dx;
    LONG Dy;
} W32K_PEN_FACE, *PW32K_PEN_FACE;

static
LONG
W32kPenRound(
    _In_ double Value)
{
    return (LONG)(Value > 0 ? Value + 0.5 : Value - 0.5);
}

static
LONG
W32kPenAbs(
    _In_ LONG Value)
{
    ASSERT(Value != MINLONG);
    return Value < 0 ? -Value : Value;
}

static
BOOLEAN
W32kPenVisible(
    _In_ const W32K_PEN_STROKE *Stroke,
    _In_ const RECT *Box)
{
    return Box->left < Stroke->Limit.right && Box->right > Stroke->Limit.left && Box->top < Stroke->Limit.bottom &&
           Box->bottom > Stroke->Limit.top;
}

static
VOID
W32kPenAddRect(
    _Inout_ PW32K_PEN_STROKE Stroke,
    _In_ const RECT *Rect)
{
    if (Rect->left >= Rect->right || Rect->top >= Rect->bottom || !W32kPenVisible(Stroke, Rect))
        return;
    if (!W32kRgnCombineRect(Stroke->Region, Stroke->Region, Rect, RGN_OR))
        Stroke->Failed = TRUE;
}

static
VOID
W32kPenAddPolygon(
    _Inout_ PW32K_PEN_STROKE Stroke,
    _In_reads_(Count) const POINT *Points,
    _In_ ULONG Count)
{
    W32K_RGN Polygon;
    RECT Box;
    ULONG Index;

    ASSERT(Count >= 3);
    Box.left = Box.right = Points[0].x;
    Box.top = Box.bottom = Points[0].y;
    for (Index = 1; Index < Count; Index++)
    {
        Box.left = min(Box.left, Points[Index].x);
        Box.right = max(Box.right, Points[Index].x);
        Box.top = min(Box.top, Points[Index].y);
        Box.bottom = max(Box.bottom, Points[Index].y);
    }
    if (!W32kPenVisible(Stroke, &Box))
        return;
    W32kRgnInitialize(&Polygon);
    if (!W32kRgnSetPolyPolygon(&Polygon, &Count, 1, Points, Count, ALTERNATE) ||
        !W32kRgnCombine(Stroke->Region, Stroke->Region, &Polygon, RGN_OR))
    {
        Stroke->Failed = TRUE;
    }
    W32kRgnFree(&Polygon);
}

static
VOID
W32kPenAddRound(
    _Inout_ PW32K_PEN_STROKE Stroke,
    _In_ const POINT *Point)
{
    RECT Box = Stroke->Round->Extents;

    Box.left += Point->x;
    Box.right += Point->x;
    Box.top += Point->y;
    Box.bottom += Point->y;
    if (Stroke->Round->Count == 0 || !W32kPenVisible(Stroke, &Box))
        return;
    W32kRgnOffset(Stroke->Round, Point->x, Point->y);
    if (!W32kRgnCombine(Stroke->Region, Stroke->Region, Stroke->Round, RGN_OR))
        Stroke->Failed = TRUE;
    W32kRgnOffset(Stroke->Round, -Point->x, -Point->y);
}

/* The outer edges of both segments meet in the tip of the miter, unless it lies further out than the miter limit */
static
BOOLEAN
W32kPenAddMiter(
    _Inout_ PW32K_PEN_STROKE Stroke,
    _In_ const POINT *Point,
    _In_ const W32K_PEN_FACE *First,
    _In_ const W32K_PEN_FACE *Second)
{
    LONGLONG Determinant = (LONGLONG)First->Dx * Second->Dy - (LONGLONG)First->Dy * Second->Dx;
    const W32K_PEN_FACE *Swap;
    double A, B, X, Y;
    POINT Points[5];

    if (Determinant == 0)
        return FALSE;
    if (Determinant < 0)
    {
        Swap = First;
        First = Second;
        Second = Swap;
        Determinant = -Determinant;
    }
    A = (double)((LONGLONG)Second->End.x * Second->Dy - (LONGLONG)Second->End.y * Second->Dx) / Determinant;
    B = (double)((LONGLONG)First->Start.x * First->Dy - (LONGLONG)First->Start.y * First->Dx) / Determinant;
    X = A * First->Dx - B * Second->Dx;
    Y = A * First->Dy - B * Second->Dy;
    if (((X - Point->x) * (X - Point->x) + (Y - Point->y) * (Y - Point->y)) * 4 >
        (double)Stroke->MiterLimit * Stroke->MiterLimit * Stroke->Width * Stroke->Width)
    {
        return FALSE;
    }
    Points[0] = Second->Start;
    Points[1] = First->Start;
    Points[2].x = W32kPenRound(X);
    Points[2].y = W32kPenRound(Y);
    Points[3] = Second->End;
    Points[4] = First->End;
    W32kPenAddPolygon(Stroke, Points, RTL_NUMBER_OF(Points));
    return TRUE;
}

static
VOID
W32kPenAddJoin(
    _Inout_ PW32K_PEN_STROKE Stroke,
    _In_ const POINT *Point,
    _In_ const W32K_PEN_FACE *First,
    _In_ const W32K_PEN_FACE *Second)
{
    POINT Points[4];

    if (Stroke->Join == PS_JOIN_ROUND)
    {
        W32kPenAddRound(Stroke, Point);
        return;
    }
    if (Stroke->Join == PS_JOIN_MITER && W32kPenAddMiter(Stroke, Point, First, Second))
        return;
    Points[0] = First->Start;
    Points[1] = Second->End;
    Points[2] = First->End;
    Points[3] = Second->Start;
    W32kPenAddPolygon(Stroke, Points, RTL_NUMBER_OF(Points));
}

static
BOOLEAN
W32kPenAddSegment(
    _Inout_ PW32K_PEN_STROKE Stroke,
    _In_ const POINT *From,
    _In_ const POINT *To,
    _In_ LONG Dx,
    _In_ LONG Dy,
    _In_ BOOLEAN CapFrom,
    _In_ BOOLEAN CapTo,
    _Out_ PW32K_PEN_FACE First,
    _Out_ PW32K_PEN_FACE Second)
{
    BOOLEAN SquareFrom = CapFrom && Stroke->EndCap == PS_ENDCAP_SQUARE;
    BOOLEAN SquareTo = CapTo && Stroke->EndCap == PS_ENDCAP_SQUARE;
    LONG Width = Stroke->Width;
    double Length, WidthX, WidthY;
    POINT Points[4], Wide, Narrow, Swap;
    RECT Rect;

    RtlZeroMemory(First, sizeof(*First));
    RtlZeroMemory(Second, sizeof(*Second));
    if (Dx == 0 && Dy == 0)
        return FALSE;
    First->Dx = Second->Dx = Dx;
    First->Dy = Second->Dy = Dy;
    if (Dy == 0)
    {
        Rect.left = min(From->x, To->x);
        Rect.right = max(From->x, To->x);
        Rect.top = From->y - Width / 2;
        Rect.bottom = Rect.top + Width;
        if ((SquareFrom && Dx > 0) || (SquareTo && Dx < 0))
            Rect.left -= Width / 2;
        if ((SquareTo && Dx > 0) || (SquareFrom && Dx < 0))
            Rect.right += Width / 2;
        W32kPenAddRect(Stroke, &Rect);
        First->Start.x = First->End.x = Dx > 0 ? Rect.left : Rect.right;
        First->Start.y = Second->End.y = Dx > 0 ? Rect.bottom : Rect.top;
        First->End.y = Second->Start.y = Dx > 0 ? Rect.top : Rect.bottom;
        Second->Start.x = Second->End.x = Dx > 0 ? Rect.right - 1 : Rect.left + 1;
        return TRUE;
    }
    if (Dx == 0)
    {
        Rect.top = min(From->y, To->y);
        Rect.bottom = max(From->y, To->y);
        Rect.left = From->x - Width / 2;
        Rect.right = Rect.left + Width;
        if ((SquareFrom && Dy > 0) || (SquareTo && Dy < 0))
            Rect.top -= Width / 2;
        if ((SquareTo && Dy > 0) || (SquareFrom && Dy < 0))
            Rect.bottom += Width / 2;
        W32kPenAddRect(Stroke, &Rect);
        First->Start.x = Second->End.x = Dy > 0 ? Rect.left : Rect.right;
        First->Start.y = First->End.y = Dy > 0 ? Rect.top : Rect.bottom;
        First->End.x = Second->Start.x = Dy > 0 ? Rect.right : Rect.left;
        Second->Start.y = Second->End.y = Dy > 0 ? Rect.bottom - 1 : Rect.top + 1;
        return TRUE;
    }

    Length = W32kSegmentLength(Dx, Dy);
    ASSERT(Length >= 1);
    WidthX = Width * (double)W32kPenAbs(Dy) / Length;
    WidthY = Width * (double)W32kPenAbs(Dx) / Length;
    Narrow.x = W32kPenRound(WidthX / 2);
    Narrow.y = W32kPenRound(WidthY / 2);
    Wide.x = W32kPenRound((WidthX + 1) / 2);
    Wide.y = W32kPenRound((WidthY + 1) / 2);
    if (Dx < 0)
    {
        Wide.y = -Wide.y;
        Narrow.y = -Narrow.y;
    }
    if (Dy < 0)
    {
        Swap = Narrow;
        Narrow = Wide;
        Wide = Swap;
        Wide.x = -Wide.x;
        Narrow.x = -Narrow.x;
    }
    Points[0].x = From->x - Narrow.x;
    Points[0].y = From->y + Narrow.y;
    Points[1].x = From->x + Wide.x;
    Points[1].y = From->y - Wide.y;
    Points[2].x = To->x + Wide.x;
    Points[2].y = To->y - Wide.y;
    Points[3].x = To->x - Narrow.x;
    Points[3].y = To->y + Narrow.y;
    if (SquareFrom)
    {
        Points[0].x -= Narrow.y;
        Points[1].x -= Narrow.y;
        Points[0].y -= Narrow.x;
        Points[1].y -= Narrow.x;
    }
    if (SquareTo)
    {
        Points[2].x += Wide.y;
        Points[3].x += Wide.y;
        Points[2].y += Wide.x;
        Points[3].y += Wide.x;
    }
    W32kPenAddPolygon(Stroke, Points, RTL_NUMBER_OF(Points));
    First->Start = Points[0];
    First->End = Points[1];
    Second->Start = Points[2];
    Second->End = Points[3];
    return TRUE;
}

/* The run of Count segments from segment Start on, which begins and ends at the given points of its outer segments */
static
VOID
W32kPenAddSegments(
    _Inout_ PW32K_PEN_STROKE Stroke,
    _In_reads_(PointCount) const POINT *Points,
    _In_ ULONG PointCount,
    _In_ BOOLEAN Close,
    _In_ ULONG Start,
    _In_ ULONG Count,
    _In_ const POINT *First,
    _In_ const POINT *Last)
{
    W32K_PEN_FACE Near, Far, Previous, Begin;
    const POINT *From = &Points[Start % PointCount];
    const POINT *To = &Points[(Start + 1) % PointCount];
    ULONG Index;

    ASSERT(PointCount >= 2);
    ASSERT(Count != 0);
    if (!Close && Stroke->EndCap == PS_ENDCAP_ROUND)
    {
        W32kPenAddRound(Stroke, First);
        W32kPenAddRound(Stroke, Last);
    }
    if (Count == 1)
    {
        W32kPenAddSegment(Stroke, First, Last, To->x - From->x, To->y - From->y, TRUE, TRUE, &Near, &Far);
        return;
    }
    W32kPenAddSegment(Stroke, First, To, To->x - From->x, To->y - From->y, !Close, FALSE, &Begin, &Previous);
    for (Index = 1; Index < Count - 1 && !Stroke->Failed; Index++)
    {
        From = &Points[(Start + Index) % PointCount];
        To = &Points[(Start + Index + 1) % PointCount];
        if (W32kPenAddSegment(Stroke, From, To, To->x - From->x, To->y - From->y, FALSE, FALSE, &Near, &Far))
        {
            W32kPenAddJoin(Stroke, From, &Previous, &Near);
            Previous = Far;
        }
    }
    From = &Points[(Start + Count - 1) % PointCount];
    To = &Points[(Start + Count) % PointCount];
    W32kPenAddSegment(Stroke, From, Last, To->x - From->x, To->y - From->y, FALSE, !Close, &Near, &Far);
    W32kPenAddJoin(Stroke, From, &Previous, &Near);
    if (Close)
        W32kPenAddJoin(Stroke, Last, &Far, &Begin);
}

typedef struct _W32K_PEN_DASH
{
    ULONG Index;
    ULONG Left;
    BOOLEAN On;
} W32K_PEN_DASH, *PW32K_PEN_DASH;

static
VOID
W32kPenSkipDash(
    _In_ const W32K_PEN_STROKE *Stroke,
    _Inout_ PW32K_PEN_DASH Dash,
    _In_ ULONG Skip)
{
    ASSERT(Stroke->DashTotal != 0);
    Skip %= Stroke->DashTotal;
    do
    {
        if (Dash->Left > Skip)
        {
            Dash->Left -= Skip;
            return;
        }
        Skip -= Dash->Left;
        Dash->Index = (Dash->Index + 1) % Stroke->DashCount;
        Dash->Left = Stroke->Dashes[Dash->Index];
        Dash->On = !Dash->On;
    } while (Skip != 0);
}

static
VOID
W32kPenAddDashes(
    _Inout_ PW32K_PEN_STROKE Stroke,
    _In_reads_(Count) const POINT *Points,
    _In_ ULONG Count,
    _In_ BOOLEAN Close)
{
    ULONG Segments = Close ? Count : Count - 1, Index, Start = 0, Initial = 0;
    POINT InitialEnd = { 0, 0 }, From = Points[0], To;
    W32K_PEN_DASH Dash = { 0, Stroke->Dashes[0], TRUE };
    BOOLEAN First = TRUE;
    ULONG Done = 0;

    for (Index = 0; Index < Segments && !Stroke->Failed;)
    {
        const POINT *A = &Points[Index];
        const POINT *B = &Points[(Index + 1) % Count];
        LONG Dx = B->x - A->x, Dy = B->y - A->y;
        double Length;

        if (Dx == 0 && Dy == 0)
        {
            Index++;
            continue;
        }
        Length = Dy == 0 ? W32kPenAbs(Dx) : Dx == 0 ? W32kPenAbs(Dy) : W32kSegmentLength(Dx, Dy);
        if (Length - Done < Dash.Left)
        {
            W32kPenSkipDash(Stroke, &Dash, Length > Done ? (ULONG)(Length - Done) : 0);
            Done = 0;
            Index++;
            continue;
        }
        Done += Dash.Left;
        if (Dy == 0)
        {
            Dx = Dx > 0 ? (LONG)Done : -(LONG)Done;
        }
        else if (Dx == 0)
        {
            Dy = Dy > 0 ? (LONG)Done : -(LONG)Done;
        }
        else
        {
            Dx = (LONG)((double)Dx * Done / Length);
            Dy = (LONG)((double)Dy * Done / Length);
        }
        To.x = A->x + Dx;
        To.y = A->y + Dy;
        if (Dash.On)
        {
            /* The first dash of a closed figure is drawn with the last one, which may run into it */
            if (First && Close)
            {
                Initial = Index - Start + 1;
                InitialEnd = To;
            }
            else
            {
                W32kPenAddSegments(Stroke, Points, Count, FALSE, Start, Index - Start + 1, &From, &To);
            }
        }
        First = FALSE;
        W32kPenSkipDash(Stroke, &Dash, Dash.Left);
        From = To;
        Start = Index;
    }

    if (Dash.On)
    {
        if (Initial != 0)
            W32kPenAddSegments(Stroke, Points, Count, FALSE, Start, Count - Start + Initial, &From, &InitialEnd);
        else if (Close)
            W32kPenAddSegments(Stroke, Points, Count, FALSE, Start, Count - Start, &From, &Points[0]);
        else
            W32kPenAddSegments(Stroke, Points, Count, FALSE, Start, Count - Start - 1, &From, &Points[Count - 1]);
    }
    else if (Initial != 0)
    {
        W32kPenAddSegments(Stroke, Points, Count, FALSE, 0, Initial, &Points[0], &InitialEnd);
    }
}

/* Adds the pixels a wide pen covers along every figure of a flattened path */
BOOLEAN
W32kPenStrokeRegion(
    _Inout_ PW32K_PEN_STROKE Stroke,
    _In_ const W32K_GDI_PATH *Flat)
{
    const POINT *Points;
    ULONG Start, End, Count;
    BOOLEAN Close;

    ASSERT(Stroke->Width > 1);
    ASSERT(Stroke->Round != NULL);
    ASSERT(Stroke->DashCount == 0 || Stroke->DashTotal != 0);
    for (Start = 0; Start < Flat->Count && !Stroke->Failed; Start = End)
    {
        for (End = Start + 1; End < Flat->Count && Flat->Flags[End] != PT_MOVETO; End++)
            NOTHING;
        Points = &Flat->Points[Start];
        Count = End - Start;
        if (Count < 2)
            continue;
        Close = (Flat->Flags[End - 1] & PT_CLOSEFIGURE) != 0;
        while (Count > 2 && Points[0].x == Points[1].x && Points[0].y == Points[1].y)
        {
            Points++;
            Count--;
        }
        while (Count > 2 && Points[Count - 1].x == Points[Count - 2].x && Points[Count - 1].y == Points[Count - 2].y)
            Count--;
        if (Stroke->DashCount != 0)
            W32kPenAddDashes(Stroke, Points, Count, Close);
        else if (Close)
            W32kPenAddSegments(Stroke, Points, Count, TRUE, 0, Count, &Points[0], &Points[0]);
        else
            W32kPenAddSegments(Stroke, Points, Count, FALSE, 0, Count - 1, &Points[0], &Points[Count - 1]);
    }
    return !Stroke->Failed;
}
