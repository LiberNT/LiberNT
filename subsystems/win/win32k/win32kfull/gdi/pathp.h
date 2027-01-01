/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private declarations of the GDI paths and of the painting of lines and shapes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "draw.h"
#include <math.h>

static inline double W32kSegmentLength(double Dx, double Dy)
{
    return sqrt(Dx * Dx + Dy * Dy);
}

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#ifndef M_PI_2
#define M_PI_2 1.57079632679489661923
#endif
#ifndef M_PI_4
#define M_PI_4 0.785398163397448309616
#endif

#define W32K_TAG_PATH 'pK3W'
#define W32K_PATH_INITIAL 16
#define W32K_PATH_MAX_POINTS 0x10000000UL

typedef struct _W32K_GDI_PATH
{
    PPOINT Points;
    PBYTE Flags;
    ULONG Count;
    ULONG Allocated;
    BOOLEAN NewStroke;
    POINT Position;
    POINT PointsBuffer[W32K_PATH_INITIAL];
    BYTE FlagsBuffer[W32K_PATH_INITIAL];
} W32K_GDI_PATH, *PW32K_GDI_PATH;

typedef struct _W32K_PATH_CONTEXT
{
    W32K_DC_ATTR Attr;
    XFORM World;
    XFORM Device;
    LONG InsideFrame;
    BOOLEAN MirrorEdges;
} W32K_PATH_CONTEXT, *PW32K_PATH_CONTEXT;

#define W32K_PEN_STYLE_MAX 16

typedef struct _W32K_PEN_INFO
{
    ULONG Style;
    ULONG Type;
    ULONG Width;
    COLORREF Color;
    BOOLEAN Null;
    BOOLEAN Wide;
    ULONG StyleCount;
    ULONG StyleEntries[W32K_PEN_STYLE_MAX];
} W32K_PEN_INFO, *PW32K_PEN_INFO;

static inline
INT
W32kRound(
    _In_ double Value)
{
    return (INT)floor(Value + 0.5);
}

/* A wide pen in device units; Round is the disc of its round caps and joins, and only parts that reach into Limit count */
typedef struct _W32K_PEN_STROKE
{
    PW32K_RGN Region;
    PW32K_RGN Round;
    RECT Limit;
    LONG Width;
    ULONG EndCap;
    ULONG Join;
    FLOAT MiterLimit;
    ULONG DashCount;
    ULONG DashTotal;
    ULONG Dashes[W32K_PEN_STYLE_MAX];
    BOOLEAN Failed;
} W32K_PEN_STROKE, *PW32K_PEN_STROKE;

BOOLEAN W32kPenStrokeRegion(_Inout_ PW32K_PEN_STROKE Stroke, _In_ const W32K_GDI_PATH *Flat);

typedef enum _W32K_SHAPE_KIND
{
    W32kShapeLineTo,
    W32kShapeRectangle,
    W32kShapeRoundRect,
    W32kShapeEllipse,
    W32kShapeArc,
    W32kShapeAngleArc,
    W32kShapePolyPolygon,
    W32kShapePolyPolyline,
    W32kShapePolyBezier,
    W32kShapePolyBezierTo,
    W32kShapePolylineTo,
    W32kShapePolyDraw
} W32K_SHAPE_KIND;

typedef struct _W32K_SHAPE
{
    W32K_SHAPE_KIND Kind;
    INT Value[8];
    INT Lines;
    ULONG Radius;
    FLOAT StartAngle;
    FLOAT SweepAngle;
    const POINT *Points;
    const ULONG *Counts;
    const BYTE *Types;
    ULONG Count;
    BOOLEAN Fill;
    BOOLEAN InsideFrame;
    BOOLEAN SetPosition;
    POINT Position;
} W32K_SHAPE, *PW32K_SHAPE;

static inline
BOOLEAN
W32kDcRecordsMetafile(
    _In_ const W32K_DC *Dc)
{
    return W32K_GDI_HANDLE_TYPE(Dc->Header.Handle) == W32kGdiTypeEnhMetaDc;
}

VOID W32kAddDeviceBounds(_Inout_ PW32K_DC Dc, _In_ const RECT *Box);
BOOL W32kMetafileShape(_Inout_ PW32K_DC Dc, _Inout_ PW32K_PATH_CONTEXT Context, _In_ const W32K_SHAPE *Shape);
VOID W32kMetafilePixel(_In_ PW32K_DC Dc, _In_ INT X, _In_ INT Y);
BOOLEAN W32kPathAddOutline(_Inout_ PW32K_GDI_PATH Path, _In_ LONG X, _In_ LONG Y, _In_reads_bytes_(Size) const VOID *Outline, _In_ ULONG Size);
BOOLEAN W32kPathAddPolygon(_Inout_ PW32K_GDI_PATH Path, _In_reads_(Count) const POINT *Points, _In_ ULONG Count);
VOID W32kPathContext(_In_ PW32K_DC Dc, _Out_ PW32K_PATH_CONTEXT Context);
VOID W32kPathLogicalToDevice(_In_ const W32K_PATH_CONTEXT *Context, _Inout_updates_(Count) PPOINT Points, _In_ ULONG Count);
VOID W32kPenInfo(_In_ PW32K_DC Dc, _In_ const W32K_PATH_CONTEXT *Context, _Out_ PW32K_PEN_INFO Info);
ULONG W32kGeometricDashes(_In_ const W32K_PATH_CONTEXT *Context, _In_ const W32K_PEN_INFO *Pen, _Out_writes_(W32K_PEN_STYLE_MAX) double *Dashes);

PW32K_GDI_PATH W32kAllocGdiPath(_In_ ULONG Count);
VOID W32kFreeGdiPath(_In_opt_ PW32K_GDI_PATH Path);
PW32K_GDI_PATH W32kCopyGdiPath(_In_ const W32K_GDI_PATH *Path);
PW32K_GDI_PATH W32kFlattenGdiPath(_In_ const W32K_GDI_PATH *Path);
PW32K_GDI_PATH W32kWidenGdiPath(_In_ const W32K_GDI_PATH *Path, _In_ ULONG PenStyle, _In_ ULONG PenWidth, _In_ FLOAT MiterLimit);
PW32K_GDI_PATH W32kDashGdiPath(_In_ const W32K_GDI_PATH *Flat, _In_reads_(Count) const double *Dashes, _In_ ULONG Count, _In_ BOOLEAN Wide);
BOOLEAN W32kGdiPathToRgn(_In_ const W32K_GDI_PATH *Flat, _In_ INT Mode, _Inout_ PW32K_RGN Rgn);
PPOINT W32kBezierPoints(_In_reads_(Count) const POINT *Points, _In_ ULONG Count, _Out_ PULONG Produced);

BOOLEAN W32kPathMoveTo(_In_ const W32K_PATH_CONTEXT *Context, _Inout_ PW32K_GDI_PATH Path, _In_ INT X, _In_ INT Y);
BOOLEAN W32kPathLineTo(_In_ const W32K_PATH_CONTEXT *Context, _Inout_ PW32K_GDI_PATH Path, _In_ INT X, _In_ INT Y);
BOOLEAN W32kPathRectangle(_In_ const W32K_PATH_CONTEXT *Context, _Inout_ PW32K_GDI_PATH Path, _In_ INT Left, _In_ INT Top, _In_ INT Right, _In_ INT Bottom);
BOOLEAN W32kPathIsMirrored(_In_ const W32K_PATH_CONTEXT *Context);
BOOLEAN W32kPathRoundRect(_In_ const W32K_PATH_CONTEXT *Context, _Inout_ PW32K_GDI_PATH Path, _In_ INT Left, _In_ INT Top, _In_ INT Right, _In_ INT Bottom, _In_ INT EllipseWidth, _In_ INT EllipseHeight);
BOOLEAN W32kPathEllipse(_In_ const W32K_PATH_CONTEXT *Context, _Inout_ PW32K_GDI_PATH Path, _In_ INT Left, _In_ INT Top, _In_ INT Right, _In_ INT Bottom);
BOOLEAN W32kPathArc(_In_ const W32K_PATH_CONTEXT *Context, _Inout_ PW32K_GDI_PATH Path, _In_ INT Left, _In_ INT Top, _In_ INT Right, _In_ INT Bottom, _In_ INT XStart, _In_ INT YStart, _In_ INT XEnd, _In_ INT YEnd, _In_ INT Direction, _In_ INT Lines);
BOOLEAN W32kPathAngleArc(_In_ const W32K_PATH_CONTEXT *Context, _Inout_ PW32K_GDI_PATH Path, _In_ INT X, _In_ INT Y, _In_ ULONG Radius, _In_ FLOAT StartAngle, _In_ FLOAT SweepAngle);
BOOLEAN W32kPathPolyBezier(_In_ const W32K_PATH_CONTEXT *Context, _Inout_ PW32K_GDI_PATH Path, _In_reads_(Count) const POINT *Points, _In_ ULONG Count);
BOOLEAN W32kPathPolyBezierTo(_In_ const W32K_PATH_CONTEXT *Context, _Inout_ PW32K_GDI_PATH Path, _In_reads_(Count) const POINT *Points, _In_ ULONG Count);
BOOLEAN W32kPathPolyDraw(_In_ const W32K_PATH_CONTEXT *Context, _Inout_ PW32K_GDI_PATH Path, _In_reads_(Count) const POINT *Points, _In_reads_(Count) const BYTE *Types, _In_ ULONG Count);
BOOLEAN W32kPathPolylineTo(_In_ const W32K_PATH_CONTEXT *Context, _Inout_ PW32K_GDI_PATH Path, _In_reads_(Count) const POINT *Points, _In_ ULONG Count);
BOOLEAN W32kPathPolyPolygon(_In_ const W32K_PATH_CONTEXT *Context, _Inout_ PW32K_GDI_PATH Path, _In_ const POINT *Points, _In_reads_(Polygons) const ULONG *Counts, _In_ ULONG Polygons);
BOOLEAN W32kPathPolyPolyline(_In_ const W32K_PATH_CONTEXT *Context, _Inout_ PW32K_GDI_PATH Path, _In_ const POINT *Points, _In_reads_(Polylines) const ULONG *Counts, _In_ ULONG Polylines);
VOID W32kPathCloseFigure(_Inout_ PW32K_GDI_PATH Path);

BOOL W32kPaintPath(_In_ PW32K_DC Dc, _In_ const W32K_PATH_CONTEXT *Context, _In_ const W32K_GDI_PATH *Path, _In_ BOOLEAN Fill, _In_ BOOLEAN Stroke);
