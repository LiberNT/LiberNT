/*
 * Graphics paths (BeginPath, EndPath etc.)
 *
 * Copyright 1997, 1998 Martin Boehme
 *                 1999 Huw D M Davies
 * Copyright 2005 Dmitry Timoshkov
 * Copyright 2011 Alexandre Julliard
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

typedef struct _W32K_FLOAT_POINT
{
    double x;
    double y;
} W32K_FLOAT_POINT, *PW32K_FLOAT_POINT;

#define W32K_BEZIER_SHIFT 4
#define W32K_BEZIER_UP(x) ((LONG)((ULONG)(x) << W32K_BEZIER_SHIFT))
#define W32K_BEZIER_PIXEL W32K_BEZIER_UP(1)
#define W32K_BEZIER_DOWN(x) (((x) + (1 << (W32K_BEZIER_SHIFT - 1))) >> W32K_BEZIER_SHIFT)
#define W32K_BEZIER_DEPTH 8
#define W32K_BEZIER_INITIAL 150

VOID
W32kPathContext(
    _In_ PW32K_DC Dc,
    _Out_ PW32K_PATH_CONTEXT Context)
{
    XFORM Page;

    ASSERT(Dc->Lock != 0);
    RtlZeroMemory(Context, sizeof(*Context));
    W32kDcReadAttr(Dc, &Context->Attr);
    Context->World = Dc->World;
    W32kXformPageToDevice(&Context->Attr, &Page);
    W32kXformCombine(&Context->Device, &Dc->World, &Page);
}

VOID
W32kPathLogicalToDevice(
    _In_ const W32K_PATH_CONTEXT *Context,
    _Inout_updates_(Count) PPOINT Points,
    _In_ ULONG Count)
{
    W32kDcLogicalToDevice(&Context->Attr, &Context->World, Points, Count);
}

static
VOID
W32kPathLogicalToDeviceFloat(
    _In_ const W32K_PATH_CONTEXT *Context,
    _Inout_updates_(Count) PW32K_FLOAT_POINT Points,
    _In_ ULONG Count)
{
    const XFORM *Xform = &Context->Device;
    double x, y;
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        x = Points[Index].x;
        y = Points[Index].y;
        Points[Index].x = x * Xform->eM11 + y * Xform->eM21 + Xform->eDx;
        Points[Index].y = x * Xform->eM12 + y * Xform->eM22 + Xform->eDy;
    }
}

PW32K_GDI_PATH
W32kAllocGdiPath(
    _In_ ULONG Count)
{
    PW32K_GDI_PATH Path;

    if (Count > W32K_PATH_MAX_POINTS)
        return NULL;
    Path = ExAllocatePoolZero(PagedPool, sizeof(*Path), W32K_TAG_PATH);
    if (Path == NULL)
        return NULL;
    Count = max(W32K_PATH_INITIAL, Count);
    if (Count > W32K_PATH_INITIAL)
    {
        Path->Points = ExAllocatePoolUninitialized(PagedPool, Count * (sizeof(POINT) + sizeof(BYTE)), W32K_TAG_PATH);
        if (Path->Points == NULL)
        {
            ExFreePoolWithTag(Path, W32K_TAG_PATH);
            return NULL;
        }
        Path->Flags = (PBYTE)(Path->Points + Count);
    }
    else
    {
        Path->Points = Path->PointsBuffer;
        Path->Flags = Path->FlagsBuffer;
    }
    Path->Allocated = Count;
    Path->NewStroke = TRUE;
    return Path;
}

VOID
W32kFreeGdiPath(
    _In_opt_ PW32K_GDI_PATH Path)
{
    if (Path == NULL)
        return;
    if (Path->Points != Path->PointsBuffer)
        ExFreePoolWithTag(Path->Points, W32K_TAG_PATH);
    ExFreePoolWithTag(Path, W32K_TAG_PATH);
}

PW32K_GDI_PATH
W32kCopyGdiPath(
    _In_ const W32K_GDI_PATH *Source)
{
    PW32K_GDI_PATH Path = W32kAllocGdiPath(Source->Count);

    if (Path == NULL)
        return NULL;
    Path->Count = Source->Count;
    Path->NewStroke = Source->NewStroke;
    Path->Position = Source->Position;
    RtlCopyMemory(Path->Points, Source->Points, Source->Count * sizeof(POINT));
    RtlCopyMemory(Path->Flags, Source->Flags, Source->Count * sizeof(BYTE));
    return Path;
}

static
BOOLEAN
W32kPathReserve(
    _Inout_ PW32K_GDI_PATH Path,
    _In_ ULONG Count)
{
    PPOINT Points;
    ULONG Allocated;

    if (Count <= Path->Allocated)
        return TRUE;
    if (Count > W32K_PATH_MAX_POINTS)
        return FALSE;
    Allocated = max(min(Path->Allocated * 2, W32K_PATH_MAX_POINTS), Count);
    Points = ExAllocatePoolUninitialized(PagedPool, Allocated * (sizeof(POINT) + sizeof(BYTE)), W32K_TAG_PATH);
    if (Points == NULL)
        return FALSE;
    RtlCopyMemory(Points, Path->Points, Path->Count * sizeof(POINT));
    RtlCopyMemory(Points + Allocated, Path->Flags, Path->Count * sizeof(BYTE));
    if (Path->Points != Path->PointsBuffer)
        ExFreePoolWithTag(Path->Points, W32K_TAG_PATH);
    Path->Points = Points;
    Path->Flags = (PBYTE)(Points + Allocated);
    Path->Allocated = Allocated;
    return TRUE;
}

static
BOOLEAN
W32kPathAddEntry(
    _Inout_ PW32K_GDI_PATH Path,
    _In_ const POINT *Point,
    _In_ BYTE Flags)
{
    if (!W32kPathReserve(Path, Path->Count + 1))
        return FALSE;
    Path->Points[Path->Count] = *Point;
    Path->Flags[Path->Count] = Flags;
    Path->Count++;
    return TRUE;
}

/* Adds points already in device coordinates and returns the first type byte so the caller can fix it up */
static
PBYTE
W32kPathAddPoints(
    _Inout_ PW32K_GDI_PATH Path,
    _In_reads_(Count) const POINT *Points,
    _In_ ULONG Count,
    _In_ BYTE Type)
{
    PBYTE Types;

    if (Count > W32K_PATH_MAX_POINTS - Path->Count || !W32kPathReserve(Path, Path->Count + Count))
        return NULL;
    Types = &Path->Flags[Path->Count];
    RtlCopyMemory(&Path->Points[Path->Count], Points, Count * sizeof(POINT));
    RtlFillMemory(Types, Count, Type);
    Path->Count += Count;
    return Types;
}

static
PBYTE
W32kPathAddLogicalPoints(
    _In_ const W32K_PATH_CONTEXT *Context,
    _Inout_ PW32K_GDI_PATH Path,
    _In_reads_(Count) const POINT *Points,
    _In_ ULONG Count,
    _In_ BYTE Type)
{
    PBYTE Types = W32kPathAddPoints(Path, Points, Count, Type);

    if (Types != NULL)
        W32kPathLogicalToDevice(Context, &Path->Points[Path->Count - Count], Count);
    return Types;
}

static
VOID
W32kReversePoints(
    _Inout_updates_(Count) PPOINT Points,
    _In_ ULONG Count)
{
    POINT Swap;
    ULONG Index;

    for (Index = 0; Index < Count / 2; Index++)
    {
        Swap = Points[Index];
        Points[Index] = Points[Count - Index - 1];
        Points[Count - Index - 1] = Swap;
    }
}

static
BOOLEAN
W32kPathStartStroke(
    _Inout_ PW32K_GDI_PATH Path)
{
    if (!Path->NewStroke && Path->Count != 0 && !(Path->Flags[Path->Count - 1] & PT_CLOSEFIGURE) &&
        Path->Points[Path->Count - 1].x == Path->Position.x && Path->Points[Path->Count - 1].y == Path->Position.y)
    {
        return TRUE;
    }
    Path->NewStroke = FALSE;
    return W32kPathAddPoints(Path, &Path->Position, 1, PT_MOVETO) != NULL;
}

static
VOID
W32kPathUpdatePosition(
    _Inout_ PW32K_GDI_PATH Path)
{
    ASSERT(Path->Count != 0);
    Path->Position = Path->Points[Path->Count - 1];
}

BOOLEAN
W32kPathAddPolygon(
    _Inout_ PW32K_GDI_PATH Path,
    _In_reads_(Count) const POINT *Points,
    _In_ ULONG Count)
{
    ULONG Index;

    ASSERT(Count != 0);
    for (Index = 0; Index < Count; Index++)
    {
        if (!W32kPathAddEntry(Path, &Points[Index], Index == 0 ? PT_MOVETO : PT_LINETO))
            return FALSE;
    }
    W32kPathCloseFigure(Path);
    return TRUE;
}

static
POINT
W32kPathOutlinePoint(
    _In_ LONG X,
    _In_ LONG Y,
    _In_ const POINTFX *Point)
{
    POINT Result;

    Result.x = X + Point->x.value + (Point->x.fract >= 0x8000 ? 1 : 0);
    Result.y = Y - (Point->y.value + (Point->y.fract >= 0x8000 ? 1 : 0));
    return Result;
}

BOOLEAN
W32kPathAddOutline(
    _Inout_ PW32K_GDI_PATH Path,
    _In_ LONG X,
    _In_ LONG Y,
    _In_reads_bytes_(Size) const VOID *Outline,
    _In_ ULONG Size)
{
    const TTPOLYGONHEADER *Header = Outline;
    const TTPOLYCURVE *Curve;
    const UCHAR *End = (const UCHAR *)Outline + Size, *Last;
    POINT Point, First;
    BYTE Type;
    ULONG Index;

    while ((const UCHAR *)Header < End)
    {
        if ((SIZE_T)(End - (const UCHAR *)Header) < sizeof(*Header) || Header->dwType != TT_POLYGON_TYPE ||
            Header->cb < sizeof(*Header) || Header->cb > (SIZE_T)(End - (const UCHAR *)Header))
        {
            return FALSE;
        }
        Last = (const UCHAR *)Header + Header->cb;
        First = Point = W32kPathOutlinePoint(X, Y, &Header->pfxStart);
        if (!W32kPathAddEntry(Path, &Point, PT_MOVETO))
            return FALSE;
        for (Curve = (const TTPOLYCURVE *)(Header + 1); (const UCHAR *)Curve < Last;
             Curve = (const TTPOLYCURVE *)&Curve->apfx[Curve->cpfx])
        {
            if ((SIZE_T)(Last - (const UCHAR *)Curve) < FIELD_OFFSET(TTPOLYCURVE, apfx) ||
                Curve->cpfx > (SIZE_T)(Last - (const UCHAR *)Curve->apfx) / sizeof(POINTFX))
            {
                return FALSE;
            }
            if (Curve->wType == TT_PRIM_LINE)
                Type = PT_LINETO;
            else if (Curve->wType == TT_PRIM_CSPLINE && Curve->cpfx % 3 == 0)
                Type = PT_BEZIERTO;
            else
                return FALSE;
            for (Index = 0; Index < Curve->cpfx; Index++)
            {
                Point = W32kPathOutlinePoint(X, Y, &Curve->apfx[Index]);
                if (!W32kPathAddEntry(Path, &Point, Type))
                    return FALSE;
            }
        }
        /* A contour returns to its first point */
        if ((Point.x != First.x || Point.y != First.y) && !W32kPathAddEntry(Path, &First, PT_LINETO))
            return FALSE;
        W32kPathCloseFigure(Path);
        Header = (const TTPOLYGONHEADER *)Last;
    }
    return TRUE;
}

VOID
W32kPathCloseFigure(
    _Inout_ PW32K_GDI_PATH Path)
{
    if (Path->Count != 0)
        Path->Flags[Path->Count - 1] |= PT_CLOSEFIGURE;
}

static
BOOLEAN
W32kPathAddLogicalStroke(
    _In_ const W32K_PATH_CONTEXT *Context,
    _Inout_ PW32K_GDI_PATH Path,
    _In_reads_(Count) const POINT *Points,
    _In_ ULONG Count,
    _In_ BYTE Type)
{
    if (!W32kPathStartStroke(Path))
        return FALSE;
    if (W32kPathAddLogicalPoints(Context, Path, Points, Count, Type) == NULL)
        return FALSE;
    W32kPathUpdatePosition(Path);
    return TRUE;
}

BOOLEAN
W32kGdiPathToRgn(
    _In_ const W32K_GDI_PATH *Flat,
    _In_ INT Mode,
    _Inout_ PW32K_RGN Rgn)
{
    PULONG Counts;
    ULONG Polygons = 0;
    ULONG Start = 0;
    ULONG Index;
    BOOLEAN Result;

    if (Flat->Count == 0)
    {
        W32kRgnFree(Rgn);
        return TRUE;
    }
    ASSERT(Flat->Flags[0] == PT_MOVETO);
    Counts = ExAllocatePoolUninitialized(PagedPool, Flat->Count * sizeof(ULONG), W32K_TAG_PATH);
    if (Counts == NULL)
        return FALSE;
    for (Index = 1; Index < Flat->Count; Index++)
    {
        if (Flat->Flags[Index] != PT_MOVETO)
            continue;
        Counts[Polygons++] = Index - Start;
        Start = Index;
    }
    Counts[Polygons++] = Index - Start;
    ASSERT(Polygons <= Flat->Count);
    Result = W32kRgnSetPolyPolygon(Rgn, Counts, Polygons, Flat->Points, Flat->Count, Mode);
    ExFreePoolWithTag(Counts, W32K_TAG_PATH);
    return Result;
}

static
BOOLEAN
W32kPathCheckCorners(
    _In_ const W32K_PATH_CONTEXT *Context,
    _Out_writes_(2) POINT Corners[2],
    _In_ INT X1,
    _In_ INT Y1,
    _In_ INT X2,
    _In_ INT Y2)
{
    LONG Swap;

    Corners[0].x = X1;
    Corners[0].y = Y1;
    Corners[1].x = X2;
    Corners[1].y = Y2;
    if (Context->MirrorEdges)
    {
        Corners[0].x--;
        Corners[1].x--;
    }
    W32kPathLogicalToDevice(Context, Corners, 2);
    if (Corners[0].x > Corners[1].x)
    {
        Swap = Corners[0].x;
        Corners[0].x = Corners[1].x;
        Corners[1].x = Swap;
    }
    if (Corners[0].y > Corners[1].y)
    {
        Swap = Corners[0].y;
        Corners[0].y = Corners[1].y;
        Corners[1].y = Swap;
    }
    if (Context->InsideFrame > 1)
    {
        Corners[0].x += Context->InsideFrame / 2;
        Corners[0].y += Context->InsideFrame / 2;
        Corners[1].x -= (Context->InsideFrame - 1) / 2;
        Corners[1].y -= (Context->InsideFrame - 1) / 2;
    }
    if (Context->Attr.GraphicsMode == GM_COMPATIBLE)
    {
        if (Corners[0].x >= Corners[1].x || Corners[0].y >= Corners[1].y)
            return FALSE;
        Corners[1].x--;
        Corners[1].y--;
    }
    return TRUE;
}

/* Calculates the line segments that approximate a run of Bezier curves, recursively halving each curve until a straight line is close enough */
static
BOOLEAN
W32kBezierCheck(
    _In_reads_(4) const POINT *Points)
{
    LONG dx = Points[3].x - Points[0].x;
    LONG dy = Points[3].y - Points[0].y;

    if (labs(dy) <= labs(dx))
    {
        if (Points[1].x < Points[0].x ? Points[1].x < Points[3].x : Points[1].x > Points[3].x)
            return FALSE;
        if (Points[2].x < Points[0].x ? Points[2].x < Points[3].x : Points[2].x > Points[3].x)
            return FALSE;
        dx = W32K_BEZIER_DOWN(dx);
        if (dx == 0)
            return TRUE;
        return labs(Points[1].y - Points[0].y - (dy / dx) * W32K_BEZIER_DOWN(Points[1].x - Points[0].x)) <= W32K_BEZIER_PIXEL &&
               labs(Points[2].y - Points[0].y - (dy / dx) * W32K_BEZIER_DOWN(Points[2].x - Points[0].x)) <= W32K_BEZIER_PIXEL;
    }
    if (Points[1].y < Points[0].y ? Points[1].y < Points[3].y : Points[1].y > Points[3].y)
        return FALSE;
    if (Points[2].y < Points[0].y ? Points[2].y < Points[3].y : Points[2].y > Points[3].y)
        return FALSE;
    dy = W32K_BEZIER_DOWN(dy);
    if (dy == 0)
        return TRUE;
    return labs(Points[1].x - Points[0].x - (dx / dy) * W32K_BEZIER_DOWN(Points[1].y - Points[0].y)) <= W32K_BEZIER_PIXEL &&
           labs(Points[2].x - Points[0].x - (dx / dy) * W32K_BEZIER_DOWN(Points[2].y - Points[0].y)) <= W32K_BEZIER_PIXEL;
}

#define W32K_BEZIER_MIDDLE(Mid, P1, P2) \
    do { (Mid).x = ((P1).x + (P2).x + 1) / 2; (Mid).y = ((P1).y + (P2).y + 1) / 2; } while (0)

typedef struct _W32K_BEZIER_OUTPUT
{
    PPOINT Points;
    ULONG Count;
    ULONG Allocated;
    BOOLEAN Failed;
} W32K_BEZIER_OUTPUT, *PW32K_BEZIER_OUTPUT;

static
BOOLEAN
W32kBezierAppend(
    _Inout_ PW32K_BEZIER_OUTPUT Output,
    _In_ LONG X,
    _In_ LONG Y)
{
    PPOINT Points;
    ULONG Allocated;

    if (Output->Failed)
        return FALSE;
    if (Output->Count == Output->Allocated)
    {
        if (Output->Allocated > W32K_PATH_MAX_POINTS / 2)
        {
            Output->Failed = TRUE;
            return FALSE;
        }
        Allocated = Output->Allocated * 2;
        Points = ExAllocatePoolUninitialized(PagedPool, Allocated * sizeof(POINT), W32K_TAG_PATH);
        if (Points == NULL)
        {
            Output->Failed = TRUE;
            return FALSE;
        }
        RtlCopyMemory(Points, Output->Points, Output->Count * sizeof(POINT));
        ExFreePoolWithTag(Output->Points, W32K_TAG_PATH);
        Output->Points = Points;
        Output->Allocated = Allocated;
    }
    Output->Points[Output->Count].x = X;
    Output->Points[Output->Count].y = Y;
    Output->Count++;
    return TRUE;
}

static
VOID
W32kInternalBezier(
    _Inout_updates_(4) PPOINT Points,
    _Inout_ PW32K_BEZIER_OUTPUT Output,
    _In_ INT Level)
{
    POINT Second[4];

    if (Output->Failed)
        return;
    if (Level == 0 || W32kBezierCheck(Points))
    {
        if (Output->Count == 0)
            W32kBezierAppend(Output, W32K_BEZIER_DOWN(Points[0].x), W32K_BEZIER_DOWN(Points[0].y));
        W32kBezierAppend(Output, W32K_BEZIER_DOWN(Points[3].x), W32K_BEZIER_DOWN(Points[3].y));
        return;
    }
    Second[3] = Points[3];
    W32K_BEZIER_MIDDLE(Second[2], Points[2], Points[3]);
    W32K_BEZIER_MIDDLE(Second[0], Points[1], Points[2]);
    W32K_BEZIER_MIDDLE(Second[1], Second[0], Second[2]);
    W32K_BEZIER_MIDDLE(Points[1], Points[0], Points[1]);
    W32K_BEZIER_MIDDLE(Points[2], Points[1], Second[0]);
    W32K_BEZIER_MIDDLE(Points[3], Points[2], Second[1]);
    Second[0] = Points[3];
    W32kInternalBezier(Points, Output, Level - 1);
    W32kInternalBezier(Second, Output, Level - 1);
}

PPOINT
W32kBezierPoints(
    _In_reads_(Count) const POINT *Points,
    _In_ ULONG Count,
    _Out_ PULONG Produced)
{
    W32K_BEZIER_OUTPUT Output;
    POINT Curve[4];
    ULONG Bezier;
    ULONG Index;

    *Produced = 0;
    if (Count == 1 || (Count - 1) % 3 != 0)
        return NULL;
    Output.Points = ExAllocatePoolUninitialized(PagedPool, W32K_BEZIER_INITIAL * sizeof(POINT), W32K_TAG_PATH);
    if (Output.Points == NULL)
        return NULL;
    Output.Count = 0;
    Output.Allocated = W32K_BEZIER_INITIAL;
    Output.Failed = FALSE;
    for (Bezier = 0; Bezier < (Count - 1) / 3 && !Output.Failed; Bezier++)
    {
        for (Index = 0; Index < 4; Index++)
        {
            Curve[Index].x = W32K_BEZIER_UP(Points[Bezier * 3 + Index].x);
            Curve[Index].y = W32K_BEZIER_UP(Points[Bezier * 3 + Index].y);
        }
        W32kInternalBezier(Curve, &Output, W32K_BEZIER_DEPTH);
    }
    if (Output.Failed)
    {
        ExFreePoolWithTag(Output.Points, W32K_TAG_PATH);
        return NULL;
    }
    *Produced = Output.Count;
    return Output.Points;
}

static
BOOLEAN
W32kPathAddFlatBezier(
    _Inout_ PW32K_GDI_PATH Path,
    _In_reads_(4) const POINT *Points,
    _In_ BOOLEAN Closed)
{
    PPOINT Flat;
    ULONG Count;
    BOOLEAN Result;

    Flat = W32kBezierPoints(Points, 4, &Count);
    if (Flat == NULL)
        return FALSE;
    Result = W32kPathAddPoints(Path, Flat + 1, Count - 1, PT_LINETO) != NULL;
    if (Result && Closed)
        W32kPathCloseFigure(Path);
    ExFreePoolWithTag(Flat, W32K_TAG_PATH);
    return Result;
}

PW32K_GDI_PATH
W32kFlattenGdiPath(
    _In_ const W32K_GDI_PATH *Path)
{
    PW32K_GDI_PATH Flat;
    ULONG Index;

    Flat = W32kAllocGdiPath(Path->Count);
    if (Flat == NULL)
        return NULL;
    for (Index = 0; Index < Path->Count; Index++)
    {
        switch (Path->Flags[Index] & ~PT_CLOSEFIGURE)
        {
            case PT_MOVETO:
            case PT_LINETO:
                if (!W32kPathAddEntry(Flat, &Path->Points[Index], Path->Flags[Index]))
                {
                    W32kFreeGdiPath(Flat);
                    return NULL;
                }
                break;
            case PT_BEZIERTO:
                ASSERT(Index > 0 && Index + 2 < Path->Count);
                if (Index == 0 || Index + 2 >= Path->Count ||
                    !W32kPathAddFlatBezier(Flat, &Path->Points[Index - 1], (Path->Flags[Index + 2] & PT_CLOSEFIGURE) != 0))
                {
                    W32kFreeGdiPath(Flat);
                    return NULL;
                }
                Index += 2;
                break;
            default:
                ASSERT(FALSE);
                break;
        }
    }
    return Flat;
}

static
VOID
W32kScaleNormalizedPoint(
    _In_reads_(2) const W32K_FLOAT_POINT Corners[2],
    _In_ double X,
    _In_ double Y,
    _Out_ PPOINT Point)
{
    Point->x = W32kRound(Corners[0].x + (Corners[1].x - Corners[0].x) * 0.5 * (X + 1.0));
    Point->y = W32kRound(Corners[0].y + (Corners[1].y - Corners[0].y) * 0.5 * (Y + 1.0));
}

static
VOID
W32kNormalizePoint(
    _In_reads_(2) const W32K_FLOAT_POINT Corners[2],
    _In_ const W32K_FLOAT_POINT *Point,
    _Out_ double *X,
    _Out_ double *Y)
{
    double Width = Corners[1].x - Corners[0].x, Height = Corners[1].y - Corners[0].y;

    /* A mapping can leave the ellipse without an extent along an axis */
    *X = (Width != 0) ? (Point->x - Corners[0].x) / Width * 2.0 - 1.0 : 0;
    *Y = (Height != 0) ? (Point->y - Corners[0].y) / Height * 2.0 - 1.0 : 0;
}

/* Appends the Bezier spline of at most a quarter of an ellipse; with no start type the first control point is the current point */
static
BOOLEAN
W32kPathArcPart(
    _Inout_ PW32K_GDI_PATH Path,
    _In_reads_(2) const W32K_FLOAT_POINT Corners[2],
    _In_ double AngleStart,
    _In_ double AngleEnd,
    _In_ BYTE StartType)
{
    double HalfAngle, a;
    double XNorm[4], YNorm[4];
    POINT Points[4];
    PBYTE Types;
    ULONG Index, Start;

    ASSERT(fabs(AngleEnd - AngleStart) <= M_PI_2 + 1e-9);
    HalfAngle = (AngleEnd - AngleStart) / 2.0;
    if (fabs(HalfAngle) > 1e-8)
    {
        a = 4.0 / 3.0 * (1 - cos(HalfAngle)) / sin(HalfAngle);
        XNorm[0] = cos(AngleStart);
        YNorm[0] = sin(AngleStart);
        XNorm[1] = XNorm[0] - a * YNorm[0];
        YNorm[1] = YNorm[0] + a * XNorm[0];
        XNorm[3] = cos(AngleEnd);
        YNorm[3] = sin(AngleEnd);
        XNorm[2] = XNorm[3] + a * YNorm[3];
        YNorm[2] = YNorm[3] - a * XNorm[3];
    }
    else
    {
        for (Index = 0; Index < 4; Index++)
        {
            XNorm[Index] = cos(AngleStart);
            YNorm[Index] = sin(AngleStart);
        }
    }

    Start = StartType == 0 ? 1 : 0;
    for (Index = Start; Index < 4; Index++)
        W32kScaleNormalizedPoint(Corners, XNorm[Index], YNorm[Index], &Points[Index]);
    Types = W32kPathAddPoints(Path, Points + Start, 4 - Start, PT_BEZIERTO);
    if (Types == NULL)
        return FALSE;
    if (Start == 0)
        Types[0] = StartType;
    return TRUE;
}

BOOLEAN
W32kPathMoveTo(
    _In_ const W32K_PATH_CONTEXT *Context,
    _Inout_ PW32K_GDI_PATH Path,
    _In_ INT X,
    _In_ INT Y)
{
    Path->NewStroke = TRUE;
    Path->Position.x = X;
    Path->Position.y = Y;
    W32kPathLogicalToDevice(Context, &Path->Position, 1);
    return TRUE;
}

BOOLEAN
W32kPathLineTo(
    _In_ const W32K_PATH_CONTEXT *Context,
    _Inout_ PW32K_GDI_PATH Path,
    _In_ INT X,
    _In_ INT Y)
{
    POINT Point;

    Point.x = X;
    Point.y = Y;
    return W32kPathAddLogicalStroke(Context, Path, &Point, 1, PT_LINETO);
}

BOOLEAN
W32kPathRectangle(
    _In_ const W32K_PATH_CONTEXT *Context,
    _Inout_ PW32K_GDI_PATH Path,
    _In_ INT Left,
    _In_ INT Top,
    _In_ INT Right,
    _In_ INT Bottom)
{
    POINT Corners[2], Points[4];
    PBYTE Types;

    if (!W32kPathCheckCorners(Context, Corners, Left, Top, Right, Bottom))
        return TRUE;
    Points[0].x = Corners[1].x;
    Points[0].y = Corners[0].y;
    Points[1] = Corners[0];
    Points[2].x = Corners[0].x;
    Points[2].y = Corners[1].y;
    Points[3] = Corners[1];
    if (Context->Attr.ArcDirection == AD_CLOCKWISE)
        W32kReversePoints(Points, 4);
    Types = W32kPathAddPoints(Path, Points, 4, PT_LINETO);
    if (Types == NULL)
        return FALSE;
    Types[0] = PT_MOVETO;
    W32kPathCloseFigure(Path);
    return TRUE;
}

BOOLEAN
W32kPathRoundRect(
    _In_ const W32K_PATH_CONTEXT *Context,
    _Inout_ PW32K_GDI_PATH Path,
    _In_ INT Left,
    _In_ INT Top,
    _In_ INT Right,
    _In_ INT Bottom,
    _In_ INT EllipseWidth,
    _In_ INT EllipseHeight)
{
    const double Factor = 0.55428475;
    POINT Corners[2], Ellipse[2], Points[16];
    double Width, Height;
    PBYTE Types;

    if (EllipseWidth == 0 || EllipseHeight == 0)
        return W32kPathRectangle(Context, Path, Left, Top, Right, Bottom);
    if (!W32kPathCheckCorners(Context, Corners, Left, Top, Right, Bottom))
        return TRUE;

    Ellipse[0].x = Ellipse[0].y = 0;
    Ellipse[1].x = EllipseWidth;
    Ellipse[1].y = EllipseHeight;
    W32kPathLogicalToDevice(Context, Ellipse, 2);
    EllipseWidth = min(labs(Ellipse[1].x - Ellipse[0].x), Corners[1].x - Corners[0].x);
    EllipseHeight = min(labs(Ellipse[1].y - Ellipse[0].y), Corners[1].y - Corners[0].y);
    Width = EllipseWidth / 2.0;
    Height = EllipseHeight / 2.0;

    Points[0].x = Corners[1].x;
    Points[0].y = Corners[0].y + W32kRound(Height);
    Points[1].x = Corners[1].x;
    Points[1].y = Corners[0].y + W32kRound(Height * (1 - Factor));
    Points[2].x = Corners[1].x - W32kRound(Width * (1 - Factor));
    Points[2].y = Corners[0].y;
    Points[3].x = Corners[1].x - W32kRound(Width);
    Points[3].y = Corners[0].y;
    Points[4].x = Corners[0].x + W32kRound(Width);
    Points[4].y = Corners[0].y;
    Points[5].x = Corners[0].x + W32kRound(Width * (1 - Factor));
    Points[5].y = Corners[0].y;
    Points[6].x = Corners[0].x;
    Points[6].y = Corners[0].y + W32kRound(Height * (1 - Factor));
    Points[7].x = Corners[0].x;
    Points[7].y = Corners[0].y + W32kRound(Height);
    Points[8].x = Corners[0].x;
    Points[8].y = Corners[1].y - W32kRound(Height);
    Points[9].x = Corners[0].x;
    Points[9].y = Corners[1].y - W32kRound(Height * (1 - Factor));
    Points[10].x = Corners[0].x + W32kRound(Width * (1 - Factor));
    Points[10].y = Corners[1].y;
    Points[11].x = Corners[0].x + W32kRound(Width);
    Points[11].y = Corners[1].y;
    Points[12].x = Corners[1].x - W32kRound(Width);
    Points[12].y = Corners[1].y;
    Points[13].x = Corners[1].x - W32kRound(Width * (1 - Factor));
    Points[13].y = Corners[1].y;
    Points[14].x = Corners[1].x;
    Points[14].y = Corners[1].y - W32kRound(Height * (1 - Factor));
    Points[15].x = Corners[1].x;
    Points[15].y = Corners[1].y - W32kRound(Height);

    if (Context->Attr.ArcDirection == AD_CLOCKWISE)
        W32kReversePoints(Points, 16);
    Types = W32kPathAddPoints(Path, Points, 16, PT_BEZIERTO);
    if (Types == NULL)
        return FALSE;
    Types[0] = PT_MOVETO;
    Types[4] = Types[8] = Types[12] = PT_LINETO;
    W32kPathCloseFigure(Path);
    return TRUE;
}

BOOLEAN
W32kPathEllipse(
    _In_ const W32K_PATH_CONTEXT *Context,
    _Inout_ PW32K_GDI_PATH Path,
    _In_ INT Left,
    _In_ INT Top,
    _In_ INT Right,
    _In_ INT Bottom)
{
    const double Factor = 0.55428475;
    POINT Corners[2], Points[13];
    double Width, Height;
    PBYTE Types;

    if (!W32kPathCheckCorners(Context, Corners, Left, Top, Right, Bottom))
        return TRUE;
    Width = (Corners[1].x - Corners[0].x) / 2.0;
    Height = (Corners[1].y - Corners[0].y) / 2.0;

    Points[0].x = Corners[1].x;
    Points[0].y = Corners[0].y + W32kRound(Height);
    Points[1].x = Corners[1].x;
    Points[1].y = Corners[0].y + W32kRound(Height * (1 - Factor));
    Points[2].x = Corners[1].x - W32kRound(Width * (1 - Factor));
    Points[2].y = Corners[0].y;
    Points[3].x = Corners[0].x + W32kRound(Width);
    Points[3].y = Corners[0].y;
    Points[4].x = Corners[0].x + W32kRound(Width * (1 - Factor));
    Points[4].y = Corners[0].y;
    Points[5].x = Corners[0].x;
    Points[5].y = Corners[0].y + W32kRound(Height * (1 - Factor));
    Points[6].x = Corners[0].x;
    Points[6].y = Corners[0].y + W32kRound(Height);
    Points[7].x = Corners[0].x;
    Points[7].y = Corners[1].y - W32kRound(Height * (1 - Factor));
    Points[8].x = Corners[0].x + W32kRound(Width * (1 - Factor));
    Points[8].y = Corners[1].y;
    Points[9].x = Corners[0].x + W32kRound(Width);
    Points[9].y = Corners[1].y;
    Points[10].x = Corners[1].x - W32kRound(Width * (1 - Factor));
    Points[10].y = Corners[1].y;
    Points[11].x = Corners[1].x;
    Points[11].y = Corners[1].y - W32kRound(Height * (1 - Factor));
    Points[12].x = Corners[1].x;
    Points[12].y = Corners[1].y - W32kRound(Height);

    if (Context->Attr.ArcDirection == AD_CLOCKWISE)
        W32kReversePoints(Points, 13);
    Types = W32kPathAddPoints(Path, Points, 13, PT_BEZIERTO);
    if (Types == NULL)
        return FALSE;
    Types[0] = PT_MOVETO;
    W32kPathCloseFigure(Path);
    return TRUE;
}

/*
 * Adds up to five Bezier splines for the arc. Lines is 1 for a chord, 2 for a
 * pie, and -1 for an arcto, which first joins the current position to the
 * start of the arc.
 */
BOOLEAN
W32kPathArc(
    _In_ const W32K_PATH_CONTEXT *Context,
    _Inout_ PW32K_GDI_PATH Path,
    _In_ INT X1,
    _In_ INT Y1,
    _In_ INT X2,
    _In_ INT Y2,
    _In_ INT XStart,
    _In_ INT YStart,
    _In_ INT XEnd,
    _In_ INT YEnd,
    _In_ INT Direction,
    _In_ INT Lines)
{
    double AngleStart, AngleEnd, AngleStartQuadrant, AngleEndQuadrant = 0.0;
    double x, y, Swap;
    W32K_FLOAT_POINT Corners[2], PointStart, PointEnd;
    POINT Centre;
    BOOLEAN Start, End;
    LONG Inset;

    if (X1 == X2 || Y1 == Y2)
        return TRUE;

    Corners[0].x = X1;
    Corners[0].y = Y1;
    Corners[1].x = X2;
    Corners[1].y = Y2;
    PointStart.x = XStart;
    PointStart.y = YStart;
    PointEnd.x = XEnd;
    PointEnd.y = YEnd;
    W32kPathLogicalToDeviceFloat(Context, Corners, 2);
    W32kPathLogicalToDeviceFloat(Context, &PointStart, 1);
    W32kPathLogicalToDeviceFloat(Context, &PointEnd, 1);

    if (Corners[0].x > Corners[1].x)
    {
        Swap = Corners[0].x;
        Corners[0].x = Corners[1].x;
        Corners[1].x = Swap;
    }
    if (Corners[0].y > Corners[1].y)
    {
        Swap = Corners[0].y;
        Corners[0].y = Corners[1].y;
        Corners[1].y = Swap;
    }

    W32kNormalizePoint(Corners, &PointStart, &x, &y);
    AngleStart = atan2(y, x);
    W32kNormalizePoint(Corners, &PointEnd, &x, &y);
    AngleEnd = atan2(y, x);

    if (Direction == AD_CLOCKWISE)
    {
        if (AngleEnd <= AngleStart)
            AngleEnd += 2 * M_PI;
        ASSERT(AngleEnd >= AngleStart);
    }
    else
    {
        if (AngleEnd >= AngleStart)
            AngleEnd -= 2 * M_PI;
        ASSERT(AngleEnd <= AngleStart);
    }

    if (Context->InsideFrame > 1)
    {
        Inset = Context->InsideFrame;
        Corners[0].x += Inset / 2;
        Corners[0].y += Inset / 2;
        Corners[1].x -= (Inset - 1) / 2;
        Corners[1].y -= (Inset - 1) / 2;
    }
    if (Context->Attr.GraphicsMode == GM_COMPATIBLE)
    {
        Corners[1].x--;
        Corners[1].y--;
    }

    if (Lines == -1 && !W32kPathStartStroke(Path))
        return FALSE;

    Start = TRUE;
    End = FALSE;
    do
    {
        if (Start)
        {
            AngleStartQuadrant = AngleStart;
            if (Direction == AD_CLOCKWISE)
                AngleEndQuadrant = (floor(AngleStart / M_PI_2) + 1.0) * M_PI_2;
            else
                AngleEndQuadrant = (ceil(AngleStart / M_PI_2) - 1.0) * M_PI_2;
        }
        else
        {
            AngleStartQuadrant = AngleEndQuadrant;
            if (Direction == AD_CLOCKWISE)
                AngleEndQuadrant += M_PI_2;
            else
                AngleEndQuadrant -= M_PI_2;
        }

        if ((Direction == AD_CLOCKWISE && AngleEnd < AngleEndQuadrant) ||
            (Direction == AD_COUNTERCLOCKWISE && AngleEnd > AngleEndQuadrant))
        {
            AngleEndQuadrant = AngleEnd;
            End = TRUE;
        }

        if (!W32kPathArcPart(Path, Corners, AngleStartQuadrant, AngleEndQuadrant,
                             Start ? (Lines == -1 ? PT_LINETO : PT_MOVETO) : 0))
        {
            return FALSE;
        }
        Start = FALSE;
    } while (!End);

    switch (Lines)
    {
        case -1:
            W32kPathUpdatePosition(Path);
            break;
        case 1:
            W32kPathCloseFigure(Path);
            break;
        case 2:
            Centre.x = (LONG)((Corners[0].x + Corners[1].x) / 2);
            Centre.y = (LONG)((Corners[0].y + Corners[1].y) / 2);
            if (!W32kPathAddEntry(Path, &Centre, PT_LINETO | PT_CLOSEFIGURE))
                return FALSE;
            break;
        default:
            break;
    }
    return TRUE;
}

/* A mapping that mirrors one axis turns the other way around in device space */
BOOLEAN
W32kPathIsMirrored(
    _In_ const W32K_PATH_CONTEXT *Context)
{
    const XFORM *Xform = &Context->Device;

    return (double)Xform->eM11 * Xform->eM22 - (double)Xform->eM12 * Xform->eM21 < 0;
}

BOOLEAN
W32kPathAngleArc(
    _In_ const W32K_PATH_CONTEXT *Context,
    _Inout_ PW32K_GDI_PATH Path,
    _In_ INT X,
    _In_ INT Y,
    _In_ ULONG Radius,
    _In_ FLOAT StartAngle,
    _In_ FLOAT SweepAngle)
{
    INT X1 = W32kRound(X + cos(StartAngle * M_PI / 180) * Radius);
    INT Y1 = W32kRound(Y - sin(StartAngle * M_PI / 180) * Radius);
    INT X2 = W32kRound(X + cos((StartAngle + SweepAngle) * M_PI / 180) * Radius);
    INT Y2 = W32kRound(Y - sin((StartAngle + SweepAngle) * M_PI / 180) * Radius);

    return W32kPathArc(Context, Path, X - (INT)Radius, Y - (INT)Radius, X + (INT)Radius, Y + (INT)Radius, X1, Y1, X2,
                       Y2, (SweepAngle >= 0) != W32kPathIsMirrored(Context) ? AD_COUNTERCLOCKWISE : AD_CLOCKWISE, -1);
}

BOOLEAN
W32kPathPolyBezierTo(
    _In_ const W32K_PATH_CONTEXT *Context,
    _Inout_ PW32K_GDI_PATH Path,
    _In_reads_(Count) const POINT *Points,
    _In_ ULONG Count)
{
    return W32kPathAddLogicalStroke(Context, Path, Points, Count, PT_BEZIERTO);
}

BOOLEAN
W32kPathPolyBezier(
    _In_ const W32K_PATH_CONTEXT *Context,
    _Inout_ PW32K_GDI_PATH Path,
    _In_reads_(Count) const POINT *Points,
    _In_ ULONG Count)
{
    PBYTE Types = W32kPathAddLogicalPoints(Context, Path, Points, Count, PT_BEZIERTO);

    if (Types == NULL)
        return FALSE;
    Types[0] = PT_MOVETO;
    return TRUE;
}

BOOLEAN
W32kPathPolyDraw(
    _In_ const W32K_PATH_CONTEXT *Context,
    _Inout_ PW32K_GDI_PATH Path,
    _In_reads_(Count) const POINT *Points,
    _In_reads_(Count) const BYTE *Types,
    _In_ ULONG Count)
{
    POINT Original;
    ULONG Index, LastMove = 0;

    for (Index = 0; Index < Path->Count; Index++)
    {
        if (Path->Flags[Index] == PT_MOVETO)
            LastMove = Index;
    }
    Original = Path->Position;

    for (Index = 0; Index < Count; Index++)
    {
        switch (Types[Index])
        {
            case PT_MOVETO:
                Path->NewStroke = TRUE;
                Path->Position = Points[Index];
                W32kPathLogicalToDevice(Context, &Path->Position, 1);
                LastMove = Path->Count;
                break;
            case PT_LINETO:
            case PT_LINETO | PT_CLOSEFIGURE:
                if (!W32kPathAddLogicalStroke(Context, Path, &Points[Index], 1, PT_LINETO))
                    return FALSE;
                break;
            case PT_BEZIERTO:
                if (Index + 2 < Count && Types[Index + 1] == PT_BEZIERTO &&
                    (Types[Index + 2] & ~PT_CLOSEFIGURE) == PT_BEZIERTO)
                {
                    if (!W32kPathAddLogicalStroke(Context, Path, &Points[Index], 3, PT_BEZIERTO))
                        return FALSE;
                    Index += 2;
                    break;
                }
                Path->Position = Original;
                return FALSE;
            default:
                Path->Position = Original;
                return FALSE;
        }

        if (Types[Index] & PT_CLOSEFIGURE)
        {
            W32kPathCloseFigure(Path);
            if (LastMove < Path->Count)
                Path->Position = Path->Points[LastMove];
        }
    }
    return TRUE;
}

BOOLEAN
W32kPathPolylineTo(
    _In_ const W32K_PATH_CONTEXT *Context,
    _Inout_ PW32K_GDI_PATH Path,
    _In_reads_(Count) const POINT *Points,
    _In_ ULONG Count)
{
    if (Count < 1)
        return FALSE;
    return W32kPathAddLogicalStroke(Context, Path, Points, Count, PT_LINETO);
}

BOOLEAN
W32kPathPolyPolygon(
    _In_ const W32K_PATH_CONTEXT *Context,
    _Inout_ PW32K_GDI_PATH Path,
    _In_ const POINT *Points,
    _In_reads_(Polygons) const ULONG *Counts,
    _In_ ULONG Polygons)
{
    ULONG Polygon, Count = 0;
    PBYTE Types;

    if (Polygons == 0)
        return FALSE;
    for (Polygon = 0; Polygon < Polygons; Polygon++)
    {
        if (Counts[Polygon] < 2 || Counts[Polygon] > W32K_PATH_MAX_POINTS - Count)
            return FALSE;
        Count += Counts[Polygon];
    }
    Types = W32kPathAddLogicalPoints(Context, Path, Points, Count, PT_LINETO);
    if (Types == NULL)
        return FALSE;
    for (Polygon = 0; Polygon < Polygons; Types += Counts[Polygon++])
    {
        Types[0] = PT_MOVETO;
        Types[Counts[Polygon] - 1] = PT_LINETO | PT_CLOSEFIGURE;
    }
    return TRUE;
}

BOOLEAN
W32kPathPolyPolyline(
    _In_ const W32K_PATH_CONTEXT *Context,
    _Inout_ PW32K_GDI_PATH Path,
    _In_ const POINT *Points,
    _In_reads_(Polylines) const ULONG *Counts,
    _In_ ULONG Polylines)
{
    ULONG Polyline, Count = 0;
    PBYTE Types;

    if (Polylines == 0)
        return FALSE;
    for (Polyline = 0; Polyline < Polylines; Polyline++)
    {
        if (Counts[Polyline] < 2 || Counts[Polyline] > W32K_PATH_MAX_POINTS - Count)
            return FALSE;
        Count += Counts[Polyline];
    }
    Types = W32kPathAddLogicalPoints(Context, Path, Points, Count, PT_LINETO);
    if (Types == NULL)
        return FALSE;
    for (Polyline = 0; Polyline < Polylines; Types += Counts[Polyline++])
        Types[0] = PT_MOVETO;
    return TRUE;
}

static
LONG
W32kRoundAway(
    _In_ double Value)
{
    return (LONG)(Value > 0 ? Value + 0.5 : Value - 0.5);
}

static
BOOLEAN
W32kWidenStroke(
    _In_ const W32K_GDI_PATH *Stroke,
    _Inout_ PW32K_GDI_PATH Up,
    _Inout_ PW32K_GDI_PATH Down,
    _In_ ULONG EndCap,
    _In_ ULONG Joint,
    _In_ LONG WidthIn,
    _In_ LONG WidthOut,
    _In_ FLOAT MiterLimit)
{
    BOOLEAN Closed = (Stroke->Flags[Stroke->Count - 1] & PT_CLOSEFIGURE) != 0;
    BOOLEAN Ok = TRUE;
    ULONG j;

    for (j = 0; j < Stroke->Count && Ok; j++)
    {
        POINT pt;

        if (!Closed && (j == 0 || j == Stroke->Count - 1))
        {
            double xo, yo, xa, ya, theta;
            W32K_FLOAT_POINT Corners[2];

            if (j == 0)
            {
                xo = Stroke->Points[j].x;
                yo = Stroke->Points[j].y;
                xa = Stroke->Points[1].x;
                ya = Stroke->Points[1].y;
            }
            else
            {
                xa = Stroke->Points[j - 1].x;
                ya = Stroke->Points[j - 1].y;
                xo = Stroke->Points[j].x;
                yo = Stroke->Points[j].y;
            }
            theta = atan2(ya - yo, xa - xo);
            switch (EndCap)
            {
                case PS_ENDCAP_SQUARE:
                    pt.x = (LONG)xo + W32kRoundAway(sqrt(2) * WidthOut * cos(M_PI_4 + theta));
                    pt.y = (LONG)yo + W32kRoundAway(sqrt(2) * WidthOut * sin(M_PI_4 + theta));
                    Ok = Ok && W32kPathAddEntry(Up, &pt, j == 0 ? PT_MOVETO : PT_LINETO);
                    pt.x = (LONG)xo + W32kRoundAway(sqrt(2) * WidthIn * cos(-M_PI_4 + theta));
                    pt.y = (LONG)yo + W32kRoundAway(sqrt(2) * WidthIn * sin(-M_PI_4 + theta));
                    Ok = Ok && W32kPathAddEntry(Up, &pt, PT_LINETO);
                    break;
                case PS_ENDCAP_FLAT:
                    pt.x = (LONG)xo + W32kRoundAway(WidthOut * cos(theta + M_PI_2));
                    pt.y = (LONG)yo + W32kRoundAway(WidthOut * sin(theta + M_PI_2));
                    Ok = Ok && W32kPathAddEntry(Up, &pt, j == 0 ? PT_MOVETO : PT_LINETO);
                    pt.x = (LONG)xo - W32kRoundAway(WidthIn * cos(theta + M_PI_2));
                    pt.y = (LONG)yo - W32kRoundAway(WidthIn * sin(theta + M_PI_2));
                    Ok = Ok && W32kPathAddEntry(Up, &pt, PT_LINETO);
                    break;
                case PS_ENDCAP_ROUND:
                default:
                    Corners[0].x = xo - WidthIn;
                    Corners[0].y = yo - WidthIn;
                    Corners[1].x = xo + WidthOut;
                    Corners[1].y = yo + WidthOut;
                    Ok = Ok && W32kPathArcPart(Up, Corners, theta + M_PI_2, theta + 3 * M_PI_4, j == 0 ? PT_MOVETO : 0);
                    Ok = Ok && W32kPathArcPart(Up, Corners, theta + 3 * M_PI_4, theta + M_PI, 0);
                    Ok = Ok && W32kPathArcPart(Up, Corners, theta + M_PI, theta + 5 * M_PI_4, 0);
                    Ok = Ok && W32kPathArcPart(Up, Corners, theta + 5 * M_PI_4, theta + 3 * M_PI_2, 0);
                    break;
            }
        }
        else
        {
            ULONG Previous, Next;
            double xa, ya, xb, yb, xo, yo;
            double alpha, theta, MiterWidth;
            ULONG Join = Joint;
            PW32K_GDI_PATH Inside, Outside;

            if (j > 0 && j < Stroke->Count - 1)
            {
                Previous = j - 1;
                Next = j + 1;
            }
            else if (j == 0)
            {
                Previous = Stroke->Count - 1;
                Next = j + 1;
            }
            else
            {
                Previous = j - 1;
                Next = 0;
            }
            xo = Stroke->Points[j].x;
            yo = Stroke->Points[j].y;
            xa = Stroke->Points[Previous].x;
            ya = Stroke->Points[Previous].y;
            xb = Stroke->Points[Next].x;
            yb = Stroke->Points[Next].y;
            theta = atan2(yo - ya, xo - xa);
            alpha = atan2(yb - yo, xb - xo) - theta;
            if (alpha > 0)
                alpha -= M_PI;
            else
                alpha += M_PI;
            if (Join == PS_JOIN_MITER && MiterLimit < fabs(1 / sin(alpha / 2)))
                Join = PS_JOIN_BEVEL;
            if (alpha > 0)
            {
                Inside = Up;
                Outside = Down;
            }
            else if (alpha < 0)
            {
                Inside = Down;
                Outside = Up;
            }
            else
            {
                continue;
            }

            if (alpha > 0)
            {
                pt.x = (LONG)xo - W32kRoundAway(WidthIn * cos(theta + M_PI_2));
                pt.y = (LONG)yo - W32kRoundAway(WidthIn * sin(theta + M_PI_2));
            }
            else
            {
                pt.x = (LONG)xo + W32kRoundAway(WidthIn * cos(theta + M_PI_2));
                pt.y = (LONG)yo + W32kRoundAway(WidthIn * sin(theta + M_PI_2));
            }
            Ok = Ok && W32kPathAddEntry(Inside, &pt, PT_LINETO);
            if (alpha > 0)
            {
                pt.x = (LONG)xo + W32kRoundAway(WidthIn * cos(M_PI_2 + alpha + theta));
                pt.y = (LONG)yo + W32kRoundAway(WidthIn * sin(M_PI_2 + alpha + theta));
            }
            else
            {
                pt.x = (LONG)xo - W32kRoundAway(WidthIn * cos(M_PI_2 + alpha + theta));
                pt.y = (LONG)yo - W32kRoundAway(WidthIn * sin(M_PI_2 + alpha + theta));
            }
            Ok = Ok && W32kPathAddEntry(Inside, &pt, PT_LINETO);

            switch (Join)
            {
                case PS_JOIN_MITER:
                    MiterWidth = fabs(WidthOut / cos(M_PI_2 - fabs(alpha) / 2));
                    pt.x = (LONG)xo + W32kRoundAway(MiterWidth * cos(theta + alpha / 2));
                    pt.y = (LONG)yo + W32kRoundAway(MiterWidth * sin(theta + alpha / 2));
                    Ok = Ok && W32kPathAddEntry(Outside, &pt, PT_LINETO);
                    break;
                case PS_JOIN_BEVEL:
                    if (alpha > 0)
                    {
                        pt.x = (LONG)xo + W32kRoundAway(WidthOut * cos(theta + M_PI_2));
                        pt.y = (LONG)yo + W32kRoundAway(WidthOut * sin(theta + M_PI_2));
                    }
                    else
                    {
                        pt.x = (LONG)xo - W32kRoundAway(WidthOut * cos(theta + M_PI_2));
                        pt.y = (LONG)yo - W32kRoundAway(WidthOut * sin(theta + M_PI_2));
                    }
                    Ok = Ok && W32kPathAddEntry(Outside, &pt, PT_LINETO);
                    if (alpha > 0)
                    {
                        pt.x = (LONG)xo - W32kRoundAway(WidthOut * cos(M_PI_2 + alpha + theta));
                        pt.y = (LONG)yo - W32kRoundAway(WidthOut * sin(M_PI_2 + alpha + theta));
                    }
                    else
                    {
                        pt.x = (LONG)xo + W32kRoundAway(WidthOut * cos(M_PI_2 + alpha + theta));
                        pt.y = (LONG)yo + W32kRoundAway(WidthOut * sin(M_PI_2 + alpha + theta));
                    }
                    Ok = Ok && W32kPathAddEntry(Outside, &pt, PT_LINETO);
                    break;
                case PS_JOIN_ROUND:
                default:
                    if (alpha > 0)
                    {
                        pt.x = (LONG)xo + W32kRoundAway(WidthOut * cos(theta + M_PI_2));
                        pt.y = (LONG)yo + W32kRoundAway(WidthOut * sin(theta + M_PI_2));
                    }
                    else
                    {
                        pt.x = (LONG)xo - W32kRoundAway(WidthOut * cos(theta + M_PI_2));
                        pt.y = (LONG)yo - W32kRoundAway(WidthOut * sin(theta + M_PI_2));
                    }
                    Ok = Ok && W32kPathAddEntry(Outside, &pt, PT_BEZIERTO);
                    pt.x = (LONG)xo + W32kRoundAway(WidthOut * cos(theta + alpha / 2));
                    pt.y = (LONG)yo + W32kRoundAway(WidthOut * sin(theta + alpha / 2));
                    Ok = Ok && W32kPathAddEntry(Outside, &pt, PT_BEZIERTO);
                    if (alpha > 0)
                    {
                        pt.x = (LONG)xo - W32kRoundAway(WidthOut * cos(M_PI_2 + alpha + theta));
                        pt.y = (LONG)yo - W32kRoundAway(WidthOut * sin(M_PI_2 + alpha + theta));
                    }
                    else
                    {
                        pt.x = (LONG)xo + W32kRoundAway(WidthOut * cos(M_PI_2 + alpha + theta));
                        pt.y = (LONG)yo + W32kRoundAway(WidthOut * sin(M_PI_2 + alpha + theta));
                    }
                    Ok = Ok && W32kPathAddEntry(Outside, &pt, PT_BEZIERTO);
                    break;
            }
        }
    }
    return Ok;
}

/* Turns every stroke of the path into the outline of the area a geometric pen of that style and width paints */
PW32K_GDI_PATH
W32kWidenGdiPath(
    _In_ const W32K_GDI_PATH *Path,
    _In_ ULONG PenStyle,
    _In_ ULONG PenWidth,
    _In_ FLOAT MiterLimit)
{
    ULONG EndCap = PenStyle & PS_ENDCAP_MASK;
    ULONG Joint = PenStyle & PS_JOIN_MASK;
    PW32K_GDI_PATH Flat, Widened, Stroke = NULL, Up, Down;
    LONG WidthIn, WidthOut;
    ULONG Index, Start;
    PBYTE Types;
    BOOLEAN Ok = TRUE;

    Flat = W32kFlattenGdiPath(Path);
    if (Flat == NULL)
        return NULL;
    WidthIn = (LONG)(PenWidth / 2);
    WidthOut = (LONG)(PenWidth / 2);
    if ((ULONG)(WidthIn + WidthOut) < PenWidth)
        WidthOut++;

    for (Index = 0; Index < Flat->Count; Index++)
    {
        if ((Index == 0 || (Flat->Flags[Index - 1] & PT_CLOSEFIGURE)) && Flat->Flags[Index] != PT_MOVETO)
        {
            W32kFreeGdiPath(Flat);
            return NULL;
        }
    }

    Widened = W32kAllocGdiPath(Flat->Count);
    if (Widened == NULL)
    {
        W32kFreeGdiPath(Flat);
        return NULL;
    }
    for (Start = 0; Start < Flat->Count && Ok; Start = Index)
    {
        for (Index = Start + 1; Index < Flat->Count && Flat->Flags[Index] != PT_MOVETO; Index++)
            NOTHING;
        if (Index - Start < 2)
            continue;
        Stroke = W32kAllocGdiPath(Index - Start);
        Up = W32kAllocGdiPath(Index - Start);
        Down = W32kAllocGdiPath(Index - Start);
        Ok = Stroke != NULL && Up != NULL && Down != NULL;
        if (Ok)
        {
            Ok = W32kPathAddPoints(Stroke, &Flat->Points[Start], Index - Start, PT_LINETO) != NULL;
            if (Ok)
            {
                RtlCopyMemory(Stroke->Flags, &Flat->Flags[Start], Index - Start);
                Ok = W32kWidenStroke(Stroke, Up, Down, EndCap, Joint, WidthIn, WidthOut, MiterLimit);
            }
        }
        if (Ok && Up->Count != 0)
        {
            Types = W32kPathAddPoints(Widened, Up->Points, Up->Count, PT_LINETO);
            Ok = Types != NULL;
            if (Ok)
                Types[0] = PT_MOVETO;
        }
        if (Ok && Down->Count != 0)
        {
            W32kReversePoints(Down->Points, Down->Count);
            Types = W32kPathAddPoints(Widened, Down->Points, Down->Count, PT_LINETO);
            Ok = Types != NULL;
            if (Ok && (Stroke->Flags[Stroke->Count - 1] & PT_CLOSEFIGURE))
                Types[0] = PT_MOVETO;
        }
        W32kFreeGdiPath(Stroke);
        W32kFreeGdiPath(Up);
        W32kFreeGdiPath(Down);
    }
    W32kFreeGdiPath(Flat);
    if (!Ok)
    {
        W32kFreeGdiPath(Widened);
        return NULL;
    }
    return Widened;
}

typedef struct _W32K_DASH_STATE
{
    const double *Dashes;
    ULONG Count;
    ULONG Index;
    double Left;
    BOOLEAN On;
} W32K_DASH_STATE, *PW32K_DASH_STATE;

static
VOID
W32kDashReset(
    _Inout_ PW32K_DASH_STATE State)
{
    State->Index = 0;
    State->Left = State->Dashes[0];
    State->On = TRUE;
}

static
VOID
W32kDashNext(
    _Inout_ PW32K_DASH_STATE State)
{
    ASSERT(State->Index < State->Count);
    State->Index = State->Index + 1 < State->Count ? State->Index + 1 : 0;
    State->Left = State->Dashes[State->Index];
    State->On = !State->On;
}

static
BOOLEAN
W32kDashLineTo(
    _Inout_ PW32K_GDI_PATH Dashed,
    _In_ const POINT *Point)
{
    const POINT *Last;

    ASSERT(Dashed->Count != 0);
    Last = &Dashed->Points[Dashed->Count - 1];
    if (Last->x == Point->x && Last->y == Point->y)
        return TRUE;
    return W32kPathAddEntry(Dashed, Point, PT_LINETO);
}

/* A dash of no length is kept as a dot for the caps of a wide pen, and dropped for a one-pixel pen */
static
BOOLEAN
W32kDashEndRun(
    _Inout_ PW32K_GDI_PATH Dashed,
    _In_ const POINT *Point,
    _In_ BOOLEAN Wide)
{
    ULONG Last;

    ASSERT(Dashed->Count != 0);
    Last = Dashed->Count - 1;
    if (Dashed->Flags[Last] != PT_MOVETO || Dashed->Points[Last].x != Point->x || Dashed->Points[Last].y != Point->y)
        return W32kDashLineTo(Dashed, Point);
    if (!Wide)
    {
        Dashed->Count = Last;
        return TRUE;
    }
    return W32kPathAddEntry(Dashed, Point, PT_LINETO);
}

/* Moves the first run of a closed figure behind its last run, so the dash that crosses the start of the figure is one stroke */
static
BOOLEAN
W32kDashMergeFirstRun(
    _Inout_ PW32K_GDI_PATH Dashed,
    _In_ ULONG First,
    _In_ ULONG FirstCount)
{
    ULONG Index;
    POINT Point;

    ASSERT(FirstCount != 0);
    ASSERT(First + FirstCount <= Dashed->Count);
    ASSERT(Dashed->Flags[First] == PT_MOVETO);
    for (Index = 1; Index < FirstCount; Index++)
    {
        Point = Dashed->Points[First + Index];
        if (!W32kDashLineTo(Dashed, &Point))
            return FALSE;
    }
    RtlMoveMemory(&Dashed->Points[First], &Dashed->Points[First + FirstCount],
                  (Dashed->Count - First - FirstCount) * sizeof(POINT));
    RtlMoveMemory(&Dashed->Flags[First], &Dashed->Flags[First + FirstCount],
                  (Dashed->Count - First - FirstCount) * sizeof(BYTE));
    Dashed->Count -= FirstCount;
    ASSERT(Dashed->Flags[First] == PT_MOVETO);
    return TRUE;
}

static
BOOLEAN
W32kDashFigure(
    _In_ const W32K_GDI_PATH *Flat,
    _In_ ULONG Start,
    _In_ ULONG End,
    _Inout_ PW32K_DASH_STATE State,
    _In_ BOOLEAN Wide,
    _Inout_ PW32K_GDI_PATH Dashed)
{
    BOOLEAN Closed = (Flat->Flags[End - 1] & PT_CLOSEFIGURE) != 0;
    ULONG Segments = Closed ? End - Start : End - Start - 1;
    ULONG Figure = Dashed->Count;
    ULONG FirstCount = 0;
    BOOLEAN Boundary = FALSE;
    ULONG Index;

    ASSERT(End - Start >= 2);
    ASSERT(Flat->Flags[Start] == PT_MOVETO);
    W32kDashReset(State);
    if (!W32kPathAddEntry(Dashed, &Flat->Points[Start], PT_MOVETO))
        return FALSE;
    for (Index = 0; Index < Segments; Index++)
    {
        const POINT *A = &Flat->Points[Start + Index];
        const POINT *B = &Flat->Points[Start + Index + 1 < End ? Start + Index + 1 : Start];
        double Dx = (double)B->x - A->x;
        double Dy = (double)B->y - A->y;
        double Length = Wide ? W32kSegmentLength(Dx, Dy) : max(fabs(Dx), fabs(Dy));
        double Done = 0;
        POINT Point;

        if (Length == 0)
            continue;
        while (State->Left < Length - Done)
        {
            Done += State->Left;
            Point.x = A->x + W32kRound(Dx * Done / Length);
            Point.y = A->y + W32kRound(Dy * Done / Length);
            if (State->On && !W32kDashEndRun(Dashed, &Point, Wide))
                return FALSE;
            ASSERT(Dashed->Count >= Figure);
            if (!Boundary)
                FirstCount = Dashed->Count - Figure;
            Boundary = TRUE;
            W32kDashNext(State);
            if (State->On && !W32kPathAddEntry(Dashed, &Point, PT_MOVETO))
                return FALSE;
        }
        State->Left -= Length - Done;
        if (State->On && !W32kDashLineTo(Dashed, B))
            return FALSE;
    }
    if (Closed && !Boundary)
    {
        Dashed->Count = Figure;
        for (Index = Start; Index < End; Index++)
        {
            if (!W32kPathAddEntry(Dashed, &Flat->Points[Index], Flat->Flags[Index]))
                return FALSE;
        }
        return TRUE;
    }
    if (Dashed->Count > Figure && Dashed->Flags[Dashed->Count - 1] == PT_MOVETO)
        Dashed->Count--;
    else if (Closed && State->On && FirstCount != 0)
        return W32kDashMergeFirstRun(Dashed, Figure, FirstCount);
    return TRUE;
}

/*
 * Cuts every figure of a flattened path into the dashes of a geometric pen, the pattern starting over with each
 * figure: a one-pixel pen counts pixels along the major axis, a wide pen measures along the line
 */
PW32K_GDI_PATH
W32kDashGdiPath(
    _In_ const W32K_GDI_PATH *Flat,
    _In_reads_(Count) const double *Dashes,
    _In_ ULONG Count,
    _In_ BOOLEAN Wide)
{
    W32K_DASH_STATE State;
    PW32K_GDI_PATH Dashed;
    ULONG Start, End;
    double Total = 0;
    ULONG Index;

    ASSERT(Count != 0);
    for (Index = 0; Index < Count; Index++)
    {
        ASSERT(Dashes[Index] >= 0);
        Total += Dashes[Index];
    }
    ASSERT(Total >= 1);
    Dashed = W32kAllocGdiPath(Flat->Count);
    if (Dashed == NULL)
        return NULL;
    State.Dashes = Dashes;
    State.Count = Count;
    for (Start = 0; Start < Flat->Count; Start = End)
    {
        for (End = Start + 1; End < Flat->Count && Flat->Flags[End] != PT_MOVETO; End++)
            NOTHING;
        if (End - Start < 2 || Flat->Flags[Start] != PT_MOVETO)
            continue;
        if (!W32kDashFigure(Flat, Start, End, &State, Wide, Dashed))
        {
            W32kFreeGdiPath(Dashed);
            return NULL;
        }
    }
    return Dashed;
}

static
PW32K_GDI_PATH
W32kWidenDashedGdiPath(
    _In_ const W32K_GDI_PATH *Path,
    _In_reads_(Count) const double *Dashes,
    _In_ ULONG Count,
    _In_ const W32K_PEN_INFO *Pen,
    _In_ FLOAT MiterLimit)
{
    PW32K_GDI_PATH Flat, Dashed, Widened;

    Flat = W32kFlattenGdiPath(Path);
    if (Flat == NULL)
        return NULL;
    Dashed = W32kDashGdiPath(Flat, Dashes, Count, Pen->Wide);
    W32kFreeGdiPath(Flat);
    if (Dashed == NULL)
        return NULL;
    Widened = W32kWidenGdiPath(Dashed, Pen->Style, Pen->Width, MiterLimit);
    W32kFreeGdiPath(Dashed);
    return Widened;
}

/* The DC path services */

static
PW32K_DC
W32kLockPathDc(
    _In_ HDC Handle)
{
    return W32kLockDc(Handle);
}

BOOL
APIENTRY
NtGdiBeginPath(
    _In_ HDC Handle)
{
    W32K_PATH_CONTEXT Context;
    PW32K_GDI_PATH Path;
    PW32K_DC Dc;

    Dc = W32kLockPathDc(Handle);
    if (Dc == NULL)
        return FALSE;
    if (Dc->PathOpen)
    {
        W32kUnlockDc(Dc);
        return TRUE;
    }
    Path = W32kAllocGdiPath(0);
    if (Path == NULL)
    {
        W32kUnlockDc(Dc);
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    W32kPathContext(Dc, &Context);
    Path->Position = Context.Attr.CurrentPosition;
    W32kPathLogicalToDevice(&Context, &Path->Position, 1);
    W32kFreeGdiPath(Dc->Path);
    Dc->Path = Path;
    Dc->PathOpen = TRUE;
    W32kUnlockDc(Dc);
    return TRUE;
}

BOOL
APIENTRY
NtGdiEndPath(
    _In_ HDC Handle)
{
    PW32K_DC Dc;
    BOOL Result = TRUE;

    Dc = W32kLockPathDc(Handle);
    if (Dc == NULL)
        return FALSE;
    if (!Dc->PathOpen)
    {
        W32kSetLastError(ERROR_CAN_NOT_COMPLETE);
        Result = FALSE;
    }
    else
    {
        ASSERT(Dc->Path != NULL);
        Dc->PathOpen = FALSE;
    }
    W32kUnlockDc(Dc);
    return Result;
}

BOOL
APIENTRY
NtGdiAbortPath(
    _In_ HDC Handle)
{
    PW32K_GDI_PATH Path;
    PW32K_DC Dc;

    Dc = W32kLockPathDc(Handle);
    if (Dc == NULL)
        return FALSE;
    Path = Dc->Path;
    Dc->Path = NULL;
    Dc->PathOpen = FALSE;
    W32kUnlockDc(Dc);
    W32kFreeGdiPath(Path);
    return TRUE;
}

BOOL
APIENTRY
NtGdiCloseFigure(
    _In_ HDC Handle)
{
    PW32K_DC Dc;
    BOOL Result = TRUE;

    Dc = W32kLockPathDc(Handle);
    if (Dc == NULL)
        return FALSE;
    if (!Dc->PathOpen)
    {
        W32kSetLastError(ERROR_CAN_NOT_COMPLETE);
        Result = FALSE;
    }
    else
    {
        W32kPathCloseFigure(Dc->Path);
    }
    W32kUnlockDc(Dc);
    return Result;
}

/* Takes the closed path of the DC away from it; it then has none */
static
PW32K_GDI_PATH
W32kTakeClosedPath(
    _Inout_ PW32K_DC Dc)
{
    PW32K_GDI_PATH Path;

    if (Dc->Path == NULL || Dc->PathOpen)
    {
        W32kSetLastError(ERROR_CAN_NOT_COMPLETE);
        return NULL;
    }
    Path = Dc->Path;
    Dc->Path = NULL;
    return Path;
}

INT
APIENTRY
NtGdiGetPath(
    _In_ HDC Handle,
    _Out_writes_opt_(Size) LPPOINT Points,
    _Out_writes_opt_(Size) LPBYTE Types,
    _In_ INT Size)
{
    W32K_PATH_CONTEXT Context;
    PPOINT CopiedPoints = NULL;
    PBYTE CopiedTypes;
    ULONG Count;
    PW32K_DC Dc;
    INT Result = -1;

    Dc = W32kLockPathDc(Handle);
    if (Dc == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return -1;
    }
    if (Dc->Path == NULL || Dc->PathOpen)
    {
        W32kUnlockDc(Dc);
        W32kSetLastError(ERROR_CAN_NOT_COMPLETE);
        return -1;
    }
    Count = Dc->Path->Count;
    if (Size == 0)
    {
        W32kUnlockDc(Dc);
        return (INT)Count;
    }
    if (Size < 0 || (ULONG)Size < Count)
    {
        W32kUnlockDc(Dc);
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return -1;
    }
    if (Count != 0)
    {
        CopiedPoints = ExAllocatePoolUninitialized(PagedPool, Count * (sizeof(POINT) + sizeof(BYTE)), W32K_TAG_PATH);
        if (CopiedPoints == NULL)
        {
            W32kUnlockDc(Dc);
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return -1;
        }
        RtlCopyMemory(CopiedPoints, Dc->Path->Points, Count * sizeof(POINT));
        RtlCopyMemory(CopiedPoints + Count, Dc->Path->Flags, Count * sizeof(BYTE));
    }
    W32kPathContext(Dc, &Context);
    W32kUnlockDc(Dc);
    if (Count == 0)
        return 0;
    CopiedTypes = (PBYTE)(CopiedPoints + Count);
    if (!W32kDcDeviceToLogical(&Context.Attr, &Context.World, CopiedPoints, Count))
    {
        ExFreePoolWithTag(CopiedPoints, W32K_TAG_PATH);
        W32kSetLastError(ERROR_CAN_NOT_COMPLETE);
        return -1;
    }
    _SEH2_TRY
    {
        ProbeForWrite(Points, Count * sizeof(POINT), sizeof(ULONG));
        ProbeForWrite(Types, Count, sizeof(BYTE));
        RtlCopyMemory(Points, CopiedPoints, Count * sizeof(POINT));
        RtlCopyMemory(Types, CopiedTypes, Count);
        Result = (INT)Count;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Result = -1;
    }
    _SEH2_END;
    ExFreePoolWithTag(CopiedPoints, W32K_TAG_PATH);
    return Result;
}

static
HRGN
W32kPathRegionHandle(
    _In_ const W32K_GDI_PATH *Path,
    _In_ INT Mode)
{
    PW32K_GDI_PATH Flat;
    PW32K_REGION Region;
    W32K_RGN Rgn;
    HRGN Handle;

    if (Path->Count == 0)
        return NULL;
    Flat = W32kFlattenGdiPath(Path);
    if (Flat == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    W32kRgnInitialize(&Rgn);
    if (!W32kGdiPathToRgn(Flat, Mode, &Rgn))
    {
        W32kFreeGdiPath(Flat);
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    W32kFreeGdiPath(Flat);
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

HRGN
APIENTRY
NtGdiPathToRegion(
    _In_ HDC Handle)
{
    W32K_DC_ATTR Attr;
    PW32K_GDI_PATH Path;
    PW32K_DC Dc;
    HRGN Region;

    Dc = W32kLockDcQuiet(Handle);
    if (Dc == NULL)
    {
        if (W32K_GDI_HANDLE_TYPE(Handle) == W32kGdiTypeDc)
            W32kSetLastError(ERROR_INVALID_PARAMETER);
        else if (W32K_GDI_HANDLE_TYPE(Handle) != W32kGdiTypeMetaDc)
            W32kSetLastError(ERROR_INVALID_HANDLE);
        return NULL;
    }
    Path = W32kTakeClosedPath(Dc);
    W32kDcReadAttr(Dc, &Attr);
    W32kUnlockDc(Dc);
    if (Path == NULL)
        return NULL;
    Region = W32kPathRegionHandle(Path, Attr.PolyFillMode == WINDING ? WINDING : ALTERNATE);
    W32kFreeGdiPath(Path);
    return Region;
}

BOOL
APIENTRY
NtGdiSelectClipPath(
    _In_ HDC Handle,
    _In_ INT Mode)
{
    HRGN Region;
    BOOL Result;

    Region = NtGdiPathToRegion(Handle);
    if (Region == NULL)
        return FALSE;
    Result = NtGdiExtSelectClipRgn(Handle, Region, Mode) != ERROR;
    NtGdiDeleteObjectApp(Region);
    return Result;
}

BOOL
APIENTRY
NtGdiFlattenPath(
    _In_ HDC Handle)
{
    PW32K_GDI_PATH Flat;
    PW32K_DC Dc;
    BOOL Result = FALSE;

    Dc = W32kLockPathDc(Handle);
    if (Dc == NULL)
        return FALSE;
    if (Dc->Path == NULL || Dc->PathOpen)
    {
        W32kSetLastError(ERROR_CAN_NOT_COMPLETE);
    }
    else
    {
        Flat = W32kFlattenGdiPath(Dc->Path);
        if (Flat != NULL)
        {
            W32kFreeGdiPath(Dc->Path);
            Dc->Path = Flat;
            Result = TRUE;
        }
    }
    W32kUnlockDc(Dc);
    return Result;
}

BOOL
APIENTRY
NtGdiWidenPath(
    _In_ HDC Handle)
{
    W32K_PATH_CONTEXT Context;
    double Dashes[W32K_PEN_STYLE_MAX];
    W32K_PEN_INFO Pen;
    PW32K_GDI_PATH Widened;
    PW32K_DC Dc;
    FLOAT Miter;
    ULONG Count;
    BOOL Result = FALSE;

    Dc = W32kLockPathDc(Handle);
    if (Dc == NULL)
        return FALSE;
    W32kPathContext(Dc, &Context);
    W32kPenInfo(Dc, &Context, &Pen);
    if (Dc->Path == NULL || Dc->PathOpen || (Dc->Pen->Extended && Pen.Type == PS_COSMETIC))
    {
        W32kSetLastError(ERROR_CAN_NOT_COMPLETE);
    }
    else
    {
        RtlCopyMemory(&Miter, &Context.Attr.MiterLimit, sizeof(Miter));
        Count = Dc->Pen->Extended && Pen.Type == PS_GEOMETRIC ? W32kGeometricDashes(&Context, &Pen, Dashes) : 0;
        if (Count != 0)
            Widened = W32kWidenDashedGdiPath(Dc->Path, Dashes, Count, &Pen, Miter);
        else
            Widened = W32kWidenGdiPath(Dc->Path, Pen.Style, Pen.Width, Miter);
        if (Widened != NULL)
        {
            W32kFreeGdiPath(Dc->Path);
            Dc->Path = Widened;
            Result = TRUE;
        }
    }
    W32kUnlockDc(Dc);
    return Result;
}

static
BOOL
W32kPaintClosedPath(
    _In_ HDC Handle,
    _In_ BOOLEAN Fill,
    _In_ BOOLEAN Stroke)
{
    W32K_PATH_CONTEXT Context;
    PW32K_GDI_PATH Path;
    PW32K_DC Dc;
    BOOL Result;

    W32kMergeFramesUnder(Handle, NULL);
    Dc = W32kLockPathDc(Handle);
    if (Dc == NULL)
        return FALSE;
    if (W32kDcRecordsMetafile(Dc))
    {
        /* gdi32 has turned the path into a region already, to record its bounds */
        W32kUnlockDc(Dc);
        return TRUE;
    }
    Path = W32kTakeClosedPath(Dc);
    if (Path == NULL)
    {
        W32kUnlockDc(Dc);
        return FALSE;
    }
    W32kPathContext(Dc, &Context);
    Result = W32kPaintPath(Dc, &Context, Path, Fill, Stroke);
    W32kUnlockDc(Dc);
    W32kFreeGdiPath(Path);
    return Result;
}

BOOL
APIENTRY
NtGdiFillPath(
    _In_ HDC Handle)
{
    return W32kPaintClosedPath(Handle, TRUE, FALSE);
}

BOOL
APIENTRY
NtGdiStrokePath(
    _In_ HDC Handle)
{
    return W32kPaintClosedPath(Handle, FALSE, TRUE);
}

BOOL
APIENTRY
NtGdiStrokeAndFillPath(
    _In_ HDC Handle)
{
    return W32kPaintClosedPath(Handle, TRUE, TRUE);
}
