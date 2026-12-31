/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Lines, curves, shapes, region painting, flood fill and the bounds of a DC
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "pathp.h"

#define W32K_TAG_PAINT 'tK3W'
#define W32K_FIX_LIMIT 0x07FFFFFF

VOID
W32kResetDcBounds(
    _Out_ PRECT Bounds)
{
    Bounds->left = MAXLONG;
    Bounds->top = MAXLONG;
    Bounds->right = MINLONG;
    Bounds->bottom = MINLONG;
}

static
BOOLEAN
W32kBoundsEmpty(
    _In_ const RECT *Bounds)
{
    return Bounds->left >= Bounds->right || Bounds->top >= Bounds->bottom;
}

VOID
W32kPenInfo(
    _In_ PW32K_DC Dc,
    _In_ const W32K_PATH_CONTEXT *Context,
    _Out_ PW32K_PEN_INFO Info)
{
    PW32K_GDI_PEN Pen = Dc->Pen;
    POINT Points[2];
    double Width;

    ASSERT(Pen != NULL);
    RtlZeroMemory(Info, sizeof(*Info));
    Info->Style = Pen->Style;
    if (Pen->Extended)
        Info->Type = Pen->Style & PS_TYPE_MASK;
    else
        Info->Type = Pen->Width > 1 ? PS_GEOMETRIC : PS_COSMETIC;
    Info->Null = (Pen->Style & PS_STYLE_MASK) == PS_NULL || Pen->Brush.lbStyle == BS_NULL;
    Info->Color = (Pen->Flags & W32K_PEN_DC) ? Context->Attr.PenColor : Pen->Brush.lbColor;
    C_ASSERT(sizeof(Info->StyleEntries) == sizeof(Pen->StyleEntries));
    ASSERT(Pen->StyleCount <= RTL_NUMBER_OF(Pen->StyleEntries));
    Info->StyleCount = min(Pen->StyleCount, (ULONG)RTL_NUMBER_OF(Info->StyleEntries));
    RtlCopyMemory(Info->StyleEntries, Pen->StyleEntries, Info->StyleCount * sizeof(ULONG));
    if (Info->Type == PS_COSMETIC || Pen->Width == 0)
    {
        Info->Width = 1;
    }
    else
    {
        Points[0].x = Points[0].y = Points[1].y = 0;
        Points[1].x = (LONG)min(Pen->Width, (ULONG)MAXLONG);
        W32kPathLogicalToDevice(Context, Points, 2);
        Width = W32kSegmentLength((double)Points[1].x - Points[0].x, (double)Points[1].y - Points[0].y);
        Info->Width = Width >= 1.0 && Width < (double)MAXLONG ? (ULONG)Width : 1;
    }
    Info->Wide = !Info->Null && Info->Width > 1;
}

static
FIX
W32kDeviceToFix(
    _In_ LONG Value,
    _In_ LONG Origin)
{
    LONGLONG Surface = (LONGLONG)Value + Origin;

    if (Surface > W32K_FIX_LIMIT)
        Surface = W32K_FIX_LIMIT;
    if (Surface < -W32K_FIX_LIMIT)
        Surface = -W32K_FIX_LIMIT;
    return (FIX)(Surface * 16);
}

static
VOID
W32kFreePathObj(
    _Inout_ PW32K_PATH Path)
{
    if (Path->Points != NULL)
        ExFreePoolWithTag(Path->Points, W32K_TAG_PAINT);
    if (Path->Records != NULL)
        ExFreePoolWithTag(Path->Records, W32K_TAG_PAINT);
    RtlZeroMemory(Path, sizeof(*Path));
}

/* Builds the driver path of a flattened path: one record per figure of two points or more, in surface FIX coordinates */
static
BOOLEAN
W32kBuildPathObj(
    _In_ const W32K_DRAW *Draw,
    _In_ const W32K_GDI_PATH *Flat,
    _Out_ PW32K_PATH Path)
{
    ULONG Figures = 0;
    ULONG Index, Start, End;
    POINTFIX *Point;

    RtlZeroMemory(Path, sizeof(*Path));
    for (Index = 0; Index < Flat->Count; Index++)
    {
        if (Flat->Flags[Index] == PT_MOVETO)
            Figures++;
    }
    if (Figures == 0 || Flat->Count == 0)
        return TRUE;
    Path->Points = ExAllocatePoolUninitialized(PagedPool, Flat->Count * sizeof(POINTFIX), W32K_TAG_PAINT);
    Path->Records = ExAllocatePoolZero(PagedPool, Figures * sizeof(W32K_PATH_RECORD), W32K_TAG_PAINT);
    if (Path->Points == NULL || Path->Records == NULL)
    {
        W32kFreePathObj(Path);
        return FALSE;
    }
    Path->Bounds.xLeft = Path->Bounds.yTop = MAXLONG;
    Path->Bounds.xRight = Path->Bounds.yBottom = MINLONG;
    for (Index = 0; Index < Flat->Count; Index++)
    {
        Point = &Path->Points[Index];
        Point->x = W32kDeviceToFix(Flat->Points[Index].x, Draw->Dc->Origin.x);
        Point->y = W32kDeviceToFix(Flat->Points[Index].y, Draw->Dc->Origin.y);
        Path->Bounds.xLeft = min(Path->Bounds.xLeft, Point->x);
        Path->Bounds.yTop = min(Path->Bounds.yTop, Point->y);
        Path->Bounds.xRight = max(Path->Bounds.xRight, Point->x);
        Path->Bounds.yBottom = max(Path->Bounds.yBottom, Point->y);
    }
    Path->PointCount = Flat->Count;

    ASSERT(Flat->Flags[0] == PT_MOVETO);
    for (Start = 0; Start < Flat->Count; Start = End)
    {
        for (End = Start + 1; End < Flat->Count && Flat->Flags[End] != PT_MOVETO; End++)
            NOTHING;
        if (End - Start < 2)
            continue;
        ASSERT(Path->RecordCount < Figures);
        Path->Records[Path->RecordCount].Flags = PD_BEGINSUBPATH | PD_ENDSUBPATH;
        if (Flat->Flags[End - 1] & PT_CLOSEFIGURE)
            Path->Records[Path->RecordCount].Flags |= PD_CLOSEFIGURE;
        Path->Records[Path->RecordCount].Start = Start;
        Path->Records[Path->RecordCount].Count = End - Start;
        Path->RecordCount++;
        Path->PathObj.cCurves += End - Start - 1;
    }
    Path->PathObj.fl = PO_ALL_INTEGERS;
    return TRUE;
}

static
BOOLEAN
W32kFillGdiPath(
    _Inout_ PW32K_DRAW Draw,
    _In_ const W32K_GDI_PATH *Flat,
    _In_ PW32K_BRUSH Brush,
    _In_ MIX Mix,
    _In_ FLONG Options)
{
    W32K_PATH Path;
    BOOLEAN Result = TRUE;

    if (!W32kBuildPathObj(Draw, Flat, &Path))
        return FALSE;
    if (Path.RecordCount != 0)
        Result = W32kDrawFillPath(Draw, &Path.PathObj, Brush, Mix, Options);
    W32kFreePathObj(&Path);
    return Result;
}

/* The cosmetic styles in style steps: the predefined ones, or the entries of a user style */
static
ULONG
W32kCosmeticStyle(
    _In_ const W32K_PEN_INFO *Pen,
    _Out_writes_(W32K_PEN_STYLE_MAX) FLOAT_LONG *Style)
{
    static const LONG Dash[] = { 6, 2 };
    static const LONG Dot[] = { 1, 1 };
    static const LONG DashDot[] = { 3, 2, 1, 2 };
    static const LONG DashDotDot[] = { 3, 1, 1, 1, 1, 1 };
    const LONG *Lengths;
    ULONG Count;
    ULONG Index;

    switch (Pen->Style & PS_STYLE_MASK)
    {
        case PS_USERSTYLE:
            ASSERT(Pen->StyleCount <= W32K_PEN_STYLE_MAX);
            for (Index = 0; Index < Pen->StyleCount; Index++)
                Style[Index].l = (LONG)Pen->StyleEntries[Index];
            return Pen->StyleCount;
        case PS_DASH:
            Lengths = Dash;
            Count = RTL_NUMBER_OF(Dash);
            break;
        case PS_DOT:
            Lengths = Dot;
            Count = RTL_NUMBER_OF(Dot);
            break;
        case PS_DASHDOT:
            Lengths = DashDot;
            Count = RTL_NUMBER_OF(DashDot);
            break;
        case PS_DASHDOTDOT:
            Lengths = DashDotDot;
            Count = RTL_NUMBER_OF(DashDotDot);
            break;
        default:
            return 0;
    }
    ASSERT(Count <= W32K_PEN_STYLE_MAX);
    for (Index = 0; Index < Count; Index++)
        Style[Index].l = Lengths[Index];
    return Count;
}

/* The dashes and gaps of a styled geometric pen in device units: pen widths for the predefined styles, logical units for a user style */
ULONG
W32kGeometricDashes(
    _In_ const W32K_PATH_CONTEXT *Context,
    _In_ const W32K_PEN_INFO *Pen,
    _Out_writes_(W32K_PEN_STYLE_MAX) double *Dashes)
{
    static const UCHAR Dash[] = { 3, 1 };
    static const UCHAR Dot[] = { 1, 1 };
    static const UCHAR DashDot[] = { 3, 1, 1, 1 };
    static const UCHAR DashDotDot[] = { 3, 1, 1, 1, 1, 1 };
    const UCHAR *Widths;
    POINT Points[2];
    double Total = 0;
    ULONG Count;
    ULONG Index;

    switch (Pen->Style & PS_STYLE_MASK)
    {
        case PS_USERSTYLE:
            ASSERT(Pen->StyleCount <= W32K_PEN_STYLE_MAX);
            for (Index = 0; Index < Pen->StyleCount; Index++)
            {
                Points[0].x = Points[0].y = Points[1].y = 0;
                Points[1].x = (LONG)min(Pen->StyleEntries[Index], (ULONG)MAXLONG);
                W32kPathLogicalToDevice(Context, Points, 2);
                Dashes[Index] = W32kSegmentLength((double)Points[1].x - Points[0].x, (double)Points[1].y - Points[0].y);
                Total += Dashes[Index];
            }
            Count = Pen->StyleCount;
            /* FIXME: a user style shorter than one pixel is drawn solid */
            return Total >= 1 ? Count : 0;
        case PS_DASH:
            Widths = Dash;
            Count = RTL_NUMBER_OF(Dash);
            break;
        case PS_DOT:
            Widths = Dot;
            Count = RTL_NUMBER_OF(Dot);
            break;
        case PS_DASHDOT:
            Widths = DashDot;
            Count = RTL_NUMBER_OF(DashDot);
            break;
        case PS_DASHDOTDOT:
            Widths = DashDotDot;
            Count = RTL_NUMBER_OF(DashDotDot);
            break;
        default:
            return 0;
    }
    ASSERT(Count <= W32K_PEN_STYLE_MAX);
    ASSERT(Pen->Width != 0);
    for (Index = 0; Index < Count; Index++)
        Dashes[Index] = (double)Widths[Index] * Pen->Width;
    if (Pen->Wide && (Pen->Style & PS_ENDCAP_MASK) != PS_ENDCAP_FLAT)
    {
        /* The caps reach half a width past both ends of a dash */
        for (Index = 0; Index + 1 < Count; Index += 2)
        {
            Dashes[Index] -= Pen->Width;
            Dashes[Index + 1] += Pen->Width;
        }
    }
    return Count;
}

static
BOOLEAN
W32kStrokeGdiPath(
    _Inout_ PW32K_DRAW Draw,
    _In_ const W32K_GDI_PATH *Flat,
    _In_ PW32K_BRUSH Brush,
    _In_opt_ PW32K_BRUSH Gap,
    _In_ MIX Mix,
    _In_ const W32K_PEN_INFO *Pen)
{
    FLOAT_LONG Style[W32K_PEN_STYLE_MAX];
    LINEATTRS Attributes;
    W32K_PATH Path;
    ULONG Count = 0;
    BOOLEAN Result = TRUE;

    if (!W32kBuildPathObj(Draw, Flat, &Path))
        return FALSE;
    RtlZeroMemory(&Attributes, sizeof(Attributes));
    Attributes.iJoin = JOIN_ROUND;
    Attributes.iEndCap = ENDCAP_ROUND;
    Attributes.elWidth.l = 1;
    if (Pen->Type == PS_COSMETIC)
        Count = W32kCosmeticStyle(Pen, Style);
    if ((Pen->Style & PS_STYLE_MASK) == PS_ALTERNATE)
    {
        Attributes.fl |= LA_ALTERNATE;
    }
    else if (Count != 0)
    {
        Attributes.fl |= LA_STYLED;
        Attributes.pstyle = Style;
        Attributes.cstyle = Count;
    }
    if (Path.RecordCount != 0 && Gap != NULL && (Attributes.fl & (LA_ALTERNATE | LA_STYLED)))
    {
        Attributes.fl |= LA_STARTGAP;
        Result = W32kDrawStrokePath(Draw, &Path.PathObj, Gap, &Attributes, Mix);
        Attributes.fl &= ~LA_STARTGAP;
        Attributes.elStyleState.l = 0;
    }
    if (Path.RecordCount != 0 && Result)
        Result = W32kDrawStrokePath(Draw, &Path.PathObj, Brush, &Attributes, Mix);
    W32kFreePathObj(&Path);
    return Result;
}

static
LONGLONG
W32kPenBoundsReach(
    _In_ const W32K_PEN_INFO *Pen)
{
    LONGLONG Reach = (LONGLONG)Pen->Width + 2;

    if ((Pen->Style & PS_JOIN_MASK) == PS_JOIN_MITER)
    {
        Reach *= 5;
        return (Pen->Style & PS_ENDCAP_MASK) == PS_ENDCAP_SQUARE ? (Reach * 3 + 1) / 2 : Reach;
    }
    return (Pen->Style & PS_ENDCAP_MASK) == PS_ENDCAP_SQUARE ? Reach - Reach / 4 : (Reach + 1) / 2;
}

static
LONG
W32kClampBound(
    _In_ LONGLONG Value)
{
    if (Value > MAXLONG)
        return MAXLONG;
    if (Value < -(LONGLONG)MAXLONG - 1)
        return -MAXLONG - 1;
    return (LONG)Value;
}

/* The bounds of a DC grow by the part of a box in device units that the clip region of the program leaves */
static
VOID
W32kAddDeviceBounds(
    _Inout_ PW32K_DC Dc,
    _In_ const RECT *Box)
{
    RECT Part = *Box;

    ASSERT(Dc->Lock != 0);
    if (Dc->HasClip)
    {
        Part.left = max(Part.left, Dc->Clip.Extents.left);
        Part.top = max(Part.top, Dc->Clip.Extents.top);
        Part.right = min(Part.right, Dc->Clip.Extents.right);
        Part.bottom = min(Part.bottom, Dc->Clip.Extents.bottom);
    }
    if (Dc->HasMeta)
    {
        Part.left = max(Part.left, Dc->Meta.Extents.left);
        Part.top = max(Part.top, Dc->Meta.Extents.top);
        Part.right = min(Part.right, Dc->Meta.Extents.right);
        Part.bottom = min(Part.bottom, Dc->Meta.Extents.bottom);
    }
    if (Part.left >= Part.right || Part.top >= Part.bottom)
        return;
    Dc->Bounds.left = min(Dc->Bounds.left, Part.left);
    Dc->Bounds.top = min(Dc->Bounds.top, Part.top);
    Dc->Bounds.right = max(Dc->Bounds.right, Part.right);
    Dc->Bounds.bottom = max(Dc->Bounds.bottom, Part.bottom);
}

/* Bounds count each point of the path, widened by the reach Windows estimates for a geometric pen */
static
VOID
W32kAddPathBounds(
    _Inout_ PW32K_DC Dc,
    _In_ const W32K_GDI_PATH *Flat,
    _In_opt_ const W32K_PEN_INFO *Pen)
{
    LONGLONG Reach = 0;
    ULONG Index;
    RECT Box = { MAXLONG, MAXLONG, MINLONG, MINLONG };

    ASSERT(Dc->Lock != 0);
    if (!Dc->BoundsEnabled)
        return;
    if (Pen != NULL && Pen->Type == PS_GEOMETRIC)
        Reach = W32kPenBoundsReach(Pen);
    ASSERT(Reach >= 0);
    for (Index = 0; Index < Flat->Count; Index++)
    {
        LONGLONG X = Flat->Points[Index].x;
        LONGLONG Y = Flat->Points[Index].y;

        Box.left = min(Box.left, W32kClampBound(X - Reach));
        Box.top = min(Box.top, W32kClampBound(Y - Reach));
        Box.right = max(Box.right, W32kClampBound(X + Reach + 1));
        Box.bottom = max(Box.bottom, W32kClampBound(Y + Reach + 1));
    }
    W32kAddDeviceBounds(Dc, &Box);
}

static
BOOLEAN
W32kCopyRegionObject(
    _In_ HRGN Handle,
    _Out_ PW32K_RGN Rgn);

/* Longer coordinates would make regions of more rows than any surface has */
#define W32K_PEN_REGION_LIMIT 0x7FFF

/* The pixels a wide pen covers; FALSE when the line is too long for a region */
static
BOOLEAN
W32kWidePenRegion(
    _In_ PW32K_DRAW Draw,
    _In_ const W32K_GDI_PATH *Flat,
    _In_ const W32K_PEN_INFO *Pen,
    _In_ FLOAT MiterLimit,
    _In_reads_(DashCount) const double *Dashes,
    _In_ ULONG DashCount,
    _Out_ PW32K_RGN Region)
{
    LONG Width = (LONG)Pen->Width;
    W32K_PEN_STROKE Stroke;
    W32K_RGN Round;
    ULONG Index;
    BOOLEAN Result;

    ASSERT(Pen->Wide);
    ASSERT(DashCount <= RTL_NUMBER_OF(Stroke.Dashes));
    W32kRgnInitialize(Region);
    if (Pen->Width > W32K_PEN_REGION_LIMIT)
        return FALSE;
    for (Index = 0; Index < Flat->Count; Index++)
    {
        if (Flat->Points[Index].x > W32K_PEN_REGION_LIMIT || Flat->Points[Index].x < -W32K_PEN_REGION_LIMIT ||
            Flat->Points[Index].y > W32K_PEN_REGION_LIMIT || Flat->Points[Index].y < -W32K_PEN_REGION_LIMIT)
        {
            return FALSE;
        }
    }

    RtlZeroMemory(&Stroke, sizeof(Stroke));
    Stroke.Region = Region;
    Stroke.Round = &Round;
    Stroke.Width = Width;
    Stroke.EndCap = Pen->Style & PS_ENDCAP_MASK;
    Stroke.Join = Pen->Style & PS_JOIN_MASK;
    Stroke.MiterLimit = MiterLimit;
    Stroke.Limit.left = Draw->Clip.ClipObj.rclBounds.left - Draw->Dc->Origin.x;
    Stroke.Limit.top = Draw->Clip.ClipObj.rclBounds.top - Draw->Dc->Origin.y;
    Stroke.Limit.right = Draw->Clip.ClipObj.rclBounds.right - Draw->Dc->Origin.x;
    Stroke.Limit.bottom = Draw->Clip.ClipObj.rclBounds.bottom - Draw->Dc->Origin.y;
    for (Index = 0; Index < DashCount; Index++)
    {
        Stroke.Dashes[Index] = (ULONG)min(Dashes[Index], (double)W32K_PEN_REGION_LIMIT * 4);
        Stroke.DashTotal += Stroke.Dashes[Index];
    }
    if (Stroke.DashTotal != 0)
        Stroke.DashCount = DashCount;
    if (DashCount & 1)
        Stroke.DashTotal *= 2;

    W32kRgnInitialize(&Round);
    if ((Stroke.EndCap == PS_ENDCAP_ROUND || Stroke.Join == PS_JOIN_ROUND) && !W32kRgnSetPenDisc(&Round, Width))
        return FALSE;
    Result = W32kPenStrokeRegion(&Stroke, Flat);
    W32kRgnFree(&Round);
    if (!Result)
    {
        W32kRgnFree(Region);
        W32kRgnInitialize(Region);
    }
    return Result;
}

static
BOOL
W32kPaintDeviceRegion(
    _Inout_ PW32K_DRAW Draw,
    _In_ const W32K_RGN *Region,
    _In_ PW32K_BRUSH Brush,
    _In_ ULONG Rop3)
{
    const RECT *Rects = W32kRgnRects(Region);
    RECTL Target;
    ULONG Index;
    BOOL Result = TRUE;

    for (Index = 0; Index < Region->Count; Index++)
    {
        Target.left = Rects[Index].left + Draw->Dc->Origin.x;
        Target.top = Rects[Index].top + Draw->Dc->Origin.y;
        Target.right = Rects[Index].right + Draw->Dc->Origin.x;
        Target.bottom = Rects[Index].bottom + Draw->Dc->Origin.y;
        if (!W32kDrawBlt(Draw, &Target, NULL, NULL, NULL, Brush, (ROP4)((Rop3 << 8) | Rop3)))
            Result = FALSE;
    }
    return Result;
}

BOOL
W32kPaintPath(
    _In_ PW32K_DC Dc,
    _In_ const W32K_PATH_CONTEXT *Context,
    _In_ const W32K_GDI_PATH *Path,
    _In_ BOOLEAN Fill,
    _In_ BOOLEAN Stroke)
{
    PW32K_GDI_PATH Flat, Widened, Outline, Dashed, Line;
    double Dashes[W32K_PEN_STYLE_MAX];
    W32K_PEN_INFO Pen;
    ULONG Count;
    W32K_BRUSH Brush;
    W32K_BRUSH Gap;
    W32K_DRAW Draw;
    W32K_RGN Region;
    FLOAT Miter;
    MIX Mix;
    BOOL Result = TRUE;

    ASSERT(Dc->Lock != 0);
    if (Path->Count == 0)
        return TRUE;
    Flat = W32kFlattenGdiPath(Path);
    if (Flat == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    if (Stroke)
        W32kPenInfo(Dc, Context, &Pen);
    W32kAddPathBounds(Dc, Flat, Stroke ? &Pen : NULL);
    if (!W32kDrawBegin(Dc, &Draw, NULL))
    {
        W32kFreeGdiPath(Flat);
        return TRUE;
    }
    Draw.GeometryBounds = TRUE;
    Mix = (MIX)(((ULONG)Context->Attr.Rop2 << 8) | Context->Attr.Rop2);
    if (Fill && W32kDrawRealizeBrush(&Draw, Dc->Brush, &Brush))
    {
        Result = W32kFillGdiPath(&Draw, Flat, &Brush, Mix,
                                 Context->Attr.PolyFillMode == WINDING ? FP_WINDINGMODE : FP_ALTERNATEMODE);
    }
    if (Stroke)
    {
        if (!Pen.Null)
        {
            if (Pen.Type != PS_GEOMETRIC || Dc->Pen->PaintBrush == NULL ||
                !W32kDrawRealizeBrush(&Draw, Dc->Pen->PaintBrush, &Brush))
            {
                RtlZeroMemory(&Brush, sizeof(Brush));
                Brush.Rgb = Pen.Color;
                Brush.BrushObj.iSolidColor = W32kDrawPaintColor(&Draw, Pen.Color);
            }
            Line = Flat;
            Dashed = NULL;
            RtlCopyMemory(&Miter, &Context->Attr.MiterLimit, sizeof(Miter));
            W32kRgnInitialize(&Region);
            Count = Dc->Pen->Extended && Pen.Type == PS_GEOMETRIC ? W32kGeometricDashes(Context, &Pen, Dashes) : 0;
            if (Pen.Wide && W32kWidePenRegion(&Draw, Flat, &Pen, Miter, Dashes, Count, &Region))
            {
                if (!W32kPaintDeviceRegion(&Draw, &Region, &Brush, W32kEngRop2ToRop3(Context->Attr.Rop2)))
                    Result = FALSE;
                W32kRgnFree(&Region);
                goto Stroked;
            }
            if (Count != 0)
            {
                Dashed = W32kDashGdiPath(Flat, Dashes, Count, Pen.Wide);
                Line = Dashed;
            }
            if (Line == NULL)
            {
                Result = FALSE;
            }
            else if (Pen.Wide)
            {
                Widened = W32kWidenGdiPath(Line, Pen.Style, Pen.Width, Miter);
                Outline = Widened != NULL ? W32kFlattenGdiPath(Widened) : NULL;
                W32kFreeGdiPath(Widened);
                if (Outline == NULL)
                    Result = FALSE;
                else if (!W32kFillGdiPath(&Draw, Outline, &Brush, Mix, FP_WINDINGMODE))
                    Result = FALSE;
                W32kFreeGdiPath(Outline);
            }
            else
            {
                RtlZeroMemory(&Gap, sizeof(Gap));
                Gap.Rgb = Context->Attr.BackgroundColor;
                Gap.BrushObj.iSolidColor = W32kDrawColor(&Draw, Context->Attr.BackgroundColor);
                if (!W32kStrokeGdiPath(&Draw, Line, &Brush,
                                       Context->Attr.BackgroundMode == OPAQUE && !Dc->Pen->Extended ? &Gap : NULL, Mix,
                                       &Pen))
                {
                    Result = FALSE;
                }
            }
            W32kFreeGdiPath(Dashed);
        }
    }
Stroked:
    W32kFreeGdiPath(Flat);
    W32kDrawEnd(&Draw);
    return Result;
}

static
BOOLEAN
W32kBuildShape(
    _In_ const W32K_PATH_CONTEXT *Context,
    _Inout_ PW32K_GDI_PATH Path,
    _In_ const W32K_SHAPE *Shape)
{
    const INT *v = Shape->Value;
    INT Direction;

    switch (Shape->Kind)
    {
        case W32kShapeLineTo:
            return W32kPathLineTo(Context, Path, v[0], v[1]);
        case W32kShapeRectangle:
            return W32kPathRectangle(Context, Path, v[0], v[1], v[2], v[3]);
        case W32kShapeRoundRect:
            return W32kPathRoundRect(Context, Path, v[0], v[1], v[2], v[3], v[4], v[5]);
        case W32kShapeEllipse:
            return W32kPathEllipse(Context, Path, v[0], v[1], v[2], v[3]);
        case W32kShapeArc:
            /* The advanced mode turns around in logical space, the compatible one on the device */
            Direction = Context->Attr.ArcDirection;
            if (Context->Attr.GraphicsMode == GM_ADVANCED && W32kPathIsMirrored(Context))
                Direction = Direction == AD_CLOCKWISE ? AD_COUNTERCLOCKWISE : AD_CLOCKWISE;
            return W32kPathArc(Context, Path, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], Direction, Shape->Lines);
        case W32kShapeAngleArc:
            return W32kPathAngleArc(Context, Path, v[0], v[1], Shape->Radius, Shape->StartAngle, Shape->SweepAngle);
        case W32kShapePolyPolygon:
            return W32kPathPolyPolygon(Context, Path, Shape->Points, Shape->Counts, Shape->Count);
        case W32kShapePolyPolyline:
            return W32kPathPolyPolyline(Context, Path, Shape->Points, Shape->Counts, Shape->Count);
        case W32kShapePolyBezier:
            return W32kPathPolyBezier(Context, Path, Shape->Points, Shape->Count);
        case W32kShapePolyBezierTo:
            return W32kPathPolyBezierTo(Context, Path, Shape->Points, Shape->Count);
        case W32kShapePolylineTo:
            return W32kPathPolylineTo(Context, Path, Shape->Points, Shape->Count);
        case W32kShapePolyDraw:
            return W32kPathPolyDraw(Context, Path, Shape->Points, Shape->Types, Shape->Count);
        default:
            ASSERT(FALSE);
            return FALSE;
    }
}

/* Draws a shape with the pen and brush of the DC, or adds it to the path the DC is recording */
static
BOOL
W32kPaintShape(
    _In_ HDC Handle,
    _In_ const W32K_SHAPE *Shape)
{
    W32K_PATH_CONTEXT Context;
    W32K_PEN_INFO Pen;
    PW32K_GDI_PATH Path;
    PW32K_DC Dc;
    BOOL Result;

    W32kMergeFramesUnder(Handle, NULL);
    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    W32kPathContext(Dc, &Context);
    if (Dc->PathOpen)
    {
        ASSERT(Dc->Path != NULL);
        Result = W32kBuildShape(&Context, Dc->Path, Shape);
    }
    else if (W32kDcRecordsMetafile(Dc))
    {
        Result = W32kMetafileShape(&Context, Shape);
        if (Result && !Shape->SetPosition)
            W32kDcWriteAttr(Dc, &Context.Attr);
    }
    else
    {
        Path = W32kAllocGdiPath(0);
        if (Path == NULL)
        {
            W32kUnlockDc(Dc);
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
        Path->Position = Context.Attr.CurrentPosition;
        W32kPathLogicalToDevice(&Context, &Path->Position, 1);
        /* A mirrored layout maps an edge to the last pixel of a drawn shape, not to the one after it */
        Context.MirrorEdges = (Context.Attr.Layout & LAYOUT_RTL) != 0;
        if (Shape->InsideFrame)
        {
            W32kPenInfo(Dc, &Context, &Pen);
            if ((Pen.Style & PS_STYLE_MASK) == PS_INSIDEFRAME && Pen.Type == PS_GEOMETRIC)
                Context.InsideFrame = (LONG)Pen.Width;
        }
        Result = W32kBuildShape(&Context, Path, Shape);
        if (Result)
            Result = W32kPaintPath(Dc, &Context, Path, Shape->Fill, TRUE);
        W32kFreeGdiPath(Path);
    }
    if (Result && Shape->SetPosition)
    {
        Context.Attr.CurrentPosition = Shape->Position;
        W32kDcWriteAttr(Dc, &Context.Attr);
    }
    W32kUnlockDc(Dc);
    return Result;
}

BOOL
APIENTRY
NtGdiMoveTo(
    _In_ HDC Handle,
    _In_ INT X,
    _In_ INT Y,
    _Out_opt_ LPPOINT Previous)
{
    W32K_PATH_CONTEXT Context;
    POINT Old;
    PW32K_DC Dc;
    BOOL Result = TRUE;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    W32kPathContext(Dc, &Context);
    Old = Context.Attr.CurrentPosition;
    Context.Attr.CurrentPosition.x = X;
    Context.Attr.CurrentPosition.y = Y;
    W32kDcWriteAttr(Dc, &Context.Attr);
    if (Dc->PathOpen)
        W32kPathMoveTo(&Context, Dc->Path, X, Y);
    W32kUnlockDc(Dc);
    if (Previous != NULL)
    {
        _SEH2_TRY
        {
            ProbeForWrite(Previous, sizeof(*Previous), sizeof(ULONG));
            *Previous = Old;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Result = FALSE;
        }
        _SEH2_END;
    }
    return Result;
}

BOOL
APIENTRY
NtGdiLineTo(
    _In_ HDC Handle,
    _In_ INT X,
    _In_ INT Y)
{
    W32K_SHAPE Shape;

    RtlZeroMemory(&Shape, sizeof(Shape));
    Shape.Kind = W32kShapeLineTo;
    Shape.Value[0] = X;
    Shape.Value[1] = Y;
    Shape.SetPosition = TRUE;
    Shape.Position.x = X;
    Shape.Position.y = Y;
    return W32kPaintShape(Handle, &Shape);
}

BOOL
APIENTRY
NtGdiRectangle(
    _In_ HDC Handle,
    _In_ INT Left,
    _In_ INT Top,
    _In_ INT Right,
    _In_ INT Bottom)
{
    W32K_SHAPE Shape;

    RtlZeroMemory(&Shape, sizeof(Shape));
    Shape.Kind = W32kShapeRectangle;
    Shape.Value[0] = Left;
    Shape.Value[1] = Top;
    Shape.Value[2] = Right;
    Shape.Value[3] = Bottom;
    Shape.Fill = TRUE;
    Shape.InsideFrame = TRUE;
    return W32kPaintShape(Handle, &Shape);
}

BOOL
APIENTRY
NtGdiRoundRect(
    _In_ HDC Handle,
    _In_ INT Left,
    _In_ INT Top,
    _In_ INT Right,
    _In_ INT Bottom,
    _In_ INT EllipseWidth,
    _In_ INT EllipseHeight)
{
    W32K_SHAPE Shape;

    RtlZeroMemory(&Shape, sizeof(Shape));
    Shape.Kind = W32kShapeRoundRect;
    Shape.Value[0] = Left;
    Shape.Value[1] = Top;
    Shape.Value[2] = Right;
    Shape.Value[3] = Bottom;
    Shape.Value[4] = EllipseWidth;
    Shape.Value[5] = EllipseHeight;
    Shape.Fill = TRUE;
    Shape.InsideFrame = TRUE;
    return W32kPaintShape(Handle, &Shape);
}

BOOL
APIENTRY
NtGdiEllipse(
    _In_ HDC Handle,
    _In_ INT Left,
    _In_ INT Top,
    _In_ INT Right,
    _In_ INT Bottom)
{
    W32K_SHAPE Shape;

    RtlZeroMemory(&Shape, sizeof(Shape));
    Shape.Kind = W32kShapeEllipse;
    Shape.Value[0] = Left;
    Shape.Value[1] = Top;
    Shape.Value[2] = Right;
    Shape.Value[3] = Bottom;
    Shape.Fill = TRUE;
    Shape.InsideFrame = TRUE;
    return W32kPaintShape(Handle, &Shape);
}

BOOL
APIENTRY
NtGdiArcInternal(
    _In_ ULONG Type,
    _In_ HDC Handle,
    _In_ INT Left,
    _In_ INT Top,
    _In_ INT Right,
    _In_ INT Bottom,
    _In_ INT XStart,
    _In_ INT YStart,
    _In_ INT XEnd,
    _In_ INT YEnd)
{
    W32K_SHAPE Shape;
    PW32K_DC Dc;
    double Width, Height, XRadius, YRadius, XCenter, YCenter, Angle;

    RtlZeroMemory(&Shape, sizeof(Shape));
    Shape.Kind = W32kShapeArc;
    Shape.Value[0] = Left;
    Shape.Value[1] = Top;
    Shape.Value[2] = Right;
    Shape.Value[3] = Bottom;
    Shape.Value[4] = XStart;
    Shape.Value[5] = YStart;
    Shape.Value[6] = XEnd;
    Shape.Value[7] = YEnd;
    Shape.InsideFrame = TRUE;
    switch (Type)
    {
        case W32K_GDI_ARC:
            Shape.Lines = 0;
            break;
        case W32K_GDI_ARC_TO:
            Shape.Lines = -1;
            Shape.InsideFrame = FALSE;
            Width = abs(Right - Left);
            Height = abs(Bottom - Top);
            if (Width == 0 || Height == 0)
            {
                Dc = W32kLockDc(Handle);
                if (Dc == NULL)
                    return FALSE;
                W32kUnlockDc(Dc);
                return TRUE;
            }
            XRadius = Width / 2;
            YRadius = Height / 2;
            XCenter = Right > Left ? Left + XRadius : Right + XRadius;
            YCenter = Bottom > Top ? Top + YRadius : Bottom + YRadius;
            Angle = atan2((YEnd - YCenter) / Height, (XEnd - XCenter) / Width);
            Shape.SetPosition = TRUE;
            Shape.Position.x = W32kRound(XCenter + cos(Angle) * XRadius);
            Shape.Position.y = W32kRound(YCenter + sin(Angle) * YRadius);
            break;
        case W32K_GDI_CHORD:
            Shape.Lines = 1;
            Shape.Fill = TRUE;
            break;
        case W32K_GDI_PIE:
            Shape.Lines = 2;
            Shape.Fill = TRUE;
            break;
        default:
            Dc = W32kLockDc(Handle);
            if (Dc == NULL)
                return FALSE;
            W32kUnlockDc(Dc);
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
    }
    return W32kPaintShape(Handle, &Shape);
}

BOOL
APIENTRY
NtGdiAngleArc(
    _In_ HDC Handle,
    _In_ INT X,
    _In_ INT Y,
    _In_ DWORD Radius,
    _In_ DWORD StartAngle,
    _In_ DWORD SweepAngle)
{
    W32K_SHAPE Shape;

    if ((LONG)Radius < 0)
        return FALSE;
    RtlZeroMemory(&Shape, sizeof(Shape));
    Shape.Kind = W32kShapeAngleArc;
    Shape.Value[0] = X;
    Shape.Value[1] = Y;
    Shape.Radius = Radius;
    RtlCopyMemory(&Shape.StartAngle, &StartAngle, sizeof(FLOAT));
    RtlCopyMemory(&Shape.SweepAngle, &SweepAngle, sizeof(FLOAT));
    Shape.SetPosition = TRUE;
    Shape.Position.x = W32kRound(X + cos((Shape.StartAngle + Shape.SweepAngle) * M_PI / 180) * Radius);
    Shape.Position.y = W32kRound(Y - sin((Shape.StartAngle + Shape.SweepAngle) * M_PI / 180) * Radius);
    return W32kPaintShape(Handle, &Shape);
}

static
PVOID
W32kCaptureArray(
    _In_reads_bytes_(Size) const VOID *User,
    _In_ SIZE_T Size,
    _In_ ULONG Alignment)
{
    PVOID Copy;

    if (User == NULL || Size == 0)
        return NULL;
    Copy = ExAllocatePoolUninitialized(PagedPool, Size, W32K_TAG_PAINT);
    if (Copy == NULL)
        return NULL;
    _SEH2_TRY
    {
        ProbeForRead(User, Size, Alignment);
        RtlCopyMemory(Copy, User, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        ExFreePoolWithTag(Copy, W32K_TAG_PAINT);
        Copy = NULL;
    }
    _SEH2_END;
    return Copy;
}

/* Polygon region points are 28.4 fixed-point device coordinates: the bits past the 28th are lost */
static
LONG
W32kFixRegionCoordinate(
    _In_ LONG Coordinate)
{
    return (LONG)(((ULONG)Coordinate & 0x0FFFFFFF) ^ 0x08000000) - 0x08000000;
}

static
HRGN
W32kCreatePolyPolygonRegion(
    _Inout_updates_(PointCount) PPOINT Points,
    _In_ ULONG PointCount,
    _In_reads_(Polygons) const ULONG *Counts,
    _In_ ULONG Polygons,
    _In_ INT Mode)
{
    PW32K_REGION Region;
    W32K_RGN Rgn;
    HRGN Handle;
    ULONG Index;

    for (Index = 0; Index < PointCount; Index++)
    {
        Points[Index].x = W32kFixRegionCoordinate(Points[Index].x);
        Points[Index].y = W32kFixRegionCoordinate(Points[Index].y);
        ASSERT(Points[Index].x >= -0x8000000 && Points[Index].x <= 0x7FFFFFF);
        ASSERT(Points[Index].y >= -0x8000000 && Points[Index].y <= 0x7FFFFFF);
    }
    W32kRgnInitialize(&Rgn);
    if (!W32kRgnSetPolyPolygon(&Rgn, Counts, Polygons, Points, PointCount, Mode == WINDING ? WINDING : ALTERNATE))
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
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

ULONG_PTR
APIENTRY
NtGdiPolyPolyDraw(
    _In_ HDC Handle,
    _In_ PPOINT UserPoints,
    _In_reads_(Count) PULONG UserCounts,
    _In_ ULONG Count,
    _In_ INT Function)
{
    W32K_SHAPE Shape;
    PULONG Counts;
    PPOINT Points;
    PW32K_DC Dc;
    ULONG Total = 0;
    ULONG Index;
    ULONG_PTR Result = 0;

    if (Count == 0 || Count > W32K_PATH_MAX_POINTS)
        return 0;
    if (Function < W32K_GDI_POLY_POLYGON || Function > W32K_GDI_POLY_POLYGON_RGN)
        return 0;
    if (Function != W32K_GDI_POLY_POLYGON && Function != W32K_GDI_POLY_POLYLINE &&
        Function != W32K_GDI_POLY_POLYGON_RGN && Count != 1)
    {
        return 0;
    }
    if (Function == W32K_GDI_POLY_POLYGON_RGN && (ULONG_PTR)Handle != ALTERNATE && (ULONG_PTR)Handle != WINDING)
        return 0;
    Counts = W32kCaptureArray(UserCounts, Count * sizeof(ULONG), sizeof(ULONG));
    if (Counts == NULL)
        return 0;
    for (Index = 0; Index < Count; Index++)
    {
        if ((Function == W32K_GDI_POLY_POLYGON || Function == W32K_GDI_POLY_POLYLINE) &&
            (Counts[Index] < 2 || Counts[Index] > W32K_PATH_MAX_POINTS - Total))
        {
            ExFreePoolWithTag(Counts, W32K_TAG_PAINT);
            Dc = W32kLockDc(Handle);
            if (Dc != NULL)
            {
                W32kUnlockDc(Dc);
                W32kSetLastError(ERROR_INVALID_PARAMETER);
            }
            return 0;
        }
        if (Counts[Index] > W32K_PATH_MAX_POINTS - Total)
        {
            ExFreePoolWithTag(Counts, W32K_TAG_PAINT);
            return 0;
        }
        Total += Counts[Index];
    }
    if (Total == 0)
    {
        ExFreePoolWithTag(Counts, W32K_TAG_PAINT);
        if (Function == W32K_GDI_POLY_POLYGON_RGN)
            return 0;
        return FALSE;
    }
    Points = W32kCaptureArray(UserPoints, Total * sizeof(POINT), sizeof(ULONG));
    if (Points == NULL)
    {
        ExFreePoolWithTag(Counts, W32K_TAG_PAINT);
        return 0;
    }

    RtlZeroMemory(&Shape, sizeof(Shape));
    Shape.Points = Points;
    Shape.Counts = Counts;
    switch (Function)
    {
        case W32K_GDI_POLY_POLYGON_RGN:
            Result = (ULONG_PTR)W32kCreatePolyPolygonRegion(Points, Total, Counts, Count, (INT)(ULONG_PTR)Handle);
            break;
        case W32K_GDI_POLY_POLYGON:
            Shape.Kind = W32kShapePolyPolygon;
            Shape.Count = Count;
            Shape.Fill = TRUE;
            Result = W32kPaintShape(Handle, &Shape);
            break;
        case W32K_GDI_POLY_POLYLINE:
            Shape.Kind = W32kShapePolyPolyline;
            Shape.Count = Count;
            Result = W32kPaintShape(Handle, &Shape);
            break;
        case W32K_GDI_POLY_BEZIER:
            if (Counts[0] != 1 && Counts[0] % 3 == 1)
            {
                Shape.Kind = W32kShapePolyBezier;
                Shape.Count = Counts[0];
                Shape.SetPosition = TRUE;
                Shape.Position = Points[Counts[0] - 1];
                Result = W32kPaintShape(Handle, &Shape);
            }
            break;
        case W32K_GDI_POLY_BEZIER_TO:
            if (Counts[0] % 3 == 0)
            {
                Shape.Kind = W32kShapePolyBezierTo;
                Shape.Count = Counts[0];
                Shape.SetPosition = TRUE;
                Shape.Position = Points[Counts[0] - 1];
                Result = W32kPaintShape(Handle, &Shape);
            }
            break;
        case W32K_GDI_POLYLINE_TO:
            Shape.Kind = W32kShapePolylineTo;
            Shape.Count = Counts[0];
            Shape.SetPosition = TRUE;
            Shape.Position = Points[Counts[0] - 1];
            Result = W32kPaintShape(Handle, &Shape);
            break;
        default:
            break;
    }
    ExFreePoolWithTag(Points, W32K_TAG_PAINT);
    ExFreePoolWithTag(Counts, W32K_TAG_PAINT);
    return Result;
}

BOOL
APIENTRY
NtGdiPolyDraw(
    _In_ HDC Handle,
    _In_reads_(Count) LPPOINT UserPoints,
    _In_reads_(Count) LPBYTE UserTypes,
    _In_ ULONG Count)
{
    W32K_SHAPE Shape;
    PPOINT Points;
    PBYTE Types;
    BOOL Result;

    if (Count == 0)
        return TRUE;
    if (Count > W32K_PATH_MAX_POINTS)
        return FALSE;
    Points = W32kCaptureArray(UserPoints, Count * sizeof(POINT), sizeof(ULONG));
    if (Points == NULL)
        return FALSE;
    Types = W32kCaptureArray(UserTypes, Count, sizeof(BYTE));
    if (Types == NULL)
    {
        ExFreePoolWithTag(Points, W32K_TAG_PAINT);
        return FALSE;
    }
    RtlZeroMemory(&Shape, sizeof(Shape));
    Shape.Kind = W32kShapePolyDraw;
    Shape.Points = Points;
    Shape.Types = Types;
    Shape.Count = Count;
    Shape.SetPosition = TRUE;
    Shape.Position = Points[Count - 1];
    Result = W32kPaintShape(Handle, &Shape);
    ExFreePoolWithTag(Types, W32K_TAG_PAINT);
    ExFreePoolWithTag(Points, W32K_TAG_PAINT);
    return Result;
}

static
BOOLEAN
W32kCopyRegionObject(
    _In_ HRGN Handle,
    _Out_ PW32K_RGN Rgn)
{
    PW32K_REGION Region;
    BOOLEAN Result;

    W32kRgnInitialize(Rgn);
    Region = W32kReferenceRegion(Handle);
    if (Region == NULL)
        return FALSE;
    W32kLockRegions();
    Result = W32kRgnCopy(Rgn, &Region->Rgn);
    W32kUnlockRegions();
    W32kDereferenceGdiObject(Region);
    return Result;
}

/* Paints every rectangle of a region given in logical coordinates with a brush and a binary raster operation. Unlike the
 * edges of a drawn shape, those of a region do not move by a pixel in a mirrored layout */
static
BOOL
W32kPaintRegionRects(
    _In_ HDC Handle,
    _In_ const W32K_RGN *Rgn,
    _In_ PW32K_GDI_BRUSH Brush,
    _In_ BOOLEAN UseDcRop2,
    _In_ ULONG Rop2)
{
    W32K_BRUSH Realized;
    W32K_DRAW Draw;
    W32K_RGN Device;
    XFORM Page, Full;
    const RECT *Rects;
    POINT Corners[2];
    RECTL Target;
    PW32K_DC Dc;
    ULONG Rop3;
    ULONG Index;
    BOOLEAN Rotated;
    BOOL Result = TRUE;

    W32kMergeFramesUnder(Handle, NULL);
    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    W32kRgnInitialize(&Device);
    if (W32kDrawBegin(Dc, &Draw, NULL))
    {
        Rop3 = W32kEngRop2ToRop3(UseDcRop2 ? Draw.Attr.Rop2 : Rop2);
        W32kXformPageToDevice(&Draw.Attr, &Page);
        W32kXformCombine(&Full, &Dc->World, &Page);
        Rotated = Full.eM12 != 0.0f || Full.eM21 != 0.0f;
        if (Rotated)
        {
            Full.eDx += (FLOAT)Dc->Origin.x;
            Full.eDy += (FLOAT)Dc->Origin.y;
            if (!W32kRgnTransform(&Device, Rgn, &Full))
                Result = FALSE;
        }
        if (Result && W32kDrawRealizeBrush(&Draw, Brush, &Realized))
        {
            Rects = W32kRgnRects(Rotated ? &Device : Rgn);
            for (Index = 0; Index < (Rotated ? Device.Count : Rgn->Count); Index++)
            {
                if (Rotated)
                {
                    Target.left = Rects[Index].left;
                    Target.top = Rects[Index].top;
                    Target.right = Rects[Index].right;
                    Target.bottom = Rects[Index].bottom;
                }
                else
                {
                    Corners[0].x = Rects[Index].left;
                    Corners[0].y = Rects[Index].top;
                    Corners[1].x = Rects[Index].right;
                    Corners[1].y = Rects[Index].bottom;
                    W32kDrawLogicalToSurface(&Draw, Corners, 2);
                    Target.left = min(Corners[0].x, Corners[1].x);
                    Target.top = min(Corners[0].y, Corners[1].y);
                    Target.right = max(Corners[0].x, Corners[1].x);
                    Target.bottom = max(Corners[0].y, Corners[1].y);
                }
                if (!W32kDrawBlt(&Draw, &Target, NULL, NULL, NULL, &Realized, (ROP4)((Rop3 << 8) | Rop3)))
                    Result = FALSE;
            }
        }
        W32kDrawEnd(&Draw);
    }
    W32kRgnFree(&Device);
    W32kUnlockDc(Dc);
    return Result;
}

BOOL
APIENTRY
NtGdiFillRgn(
    _In_ HDC Handle,
    _In_ HRGN RegionHandle,
    _In_ HBRUSH BrushHandle)
{
    PW32K_GDI_BRUSH Brush;
    W32K_RGN Rgn;
    BOOL Result;

    Brush = W32kReferenceBrush(BrushHandle);
    if (Brush == NULL)
        return FALSE;
    if (!W32kCopyRegionObject(RegionHandle, &Rgn))
    {
        W32kDereferenceGdiObject(Brush);
        return FALSE;
    }
    Result = W32kPaintRegionRects(Handle, &Rgn, Brush, TRUE, 0);
    W32kRgnFree(&Rgn);
    W32kDereferenceGdiObject(Brush);
    return Result;
}

/* The frame of a region: its pixels that leave it when the region is shifted diagonally by Width and Height */
static
BOOLEAN
W32kFrameRegion(
    _Inout_ PW32K_RGN Frame,
    _In_ const W32K_RGN *Source,
    _In_ INT Width,
    _In_ INT Height)
{
    static const LONG Signs[4][2] = { { 1, 1 }, { -1, 1 }, { -1, -1 }, { 1, -1 } };
    W32K_RGN Shifted;
    BOOLEAN Result;
    ULONG Index;

    if (Source->Count == 0)
        return W32kRgnCopy(Frame, Source);
    W32kRgnInitialize(&Shifted);
    Result = W32kRgnCopy(Frame, Source);
    for (Index = 0; Result && Index < RTL_NUMBER_OF(Signs); Index++)
    {
        Result = W32kRgnCopy(&Shifted, Source);
        if (Result)
        {
            W32kRgnOffset(&Shifted, Signs[Index][0] * Width, Signs[Index][1] * Height);
            Result = W32kRgnCombine(Frame, Frame, &Shifted, RGN_AND);
        }
    }
    Result = Result && W32kRgnCombine(Frame, Source, Frame, RGN_DIFF);
    W32kRgnFree(&Shifted);
    return Result;
}

BOOL
APIENTRY
NtGdiFrameRgn(
    _In_ HDC Handle,
    _In_ HRGN RegionHandle,
    _In_ HBRUSH BrushHandle,
    _In_ INT Width,
    _In_ INT Height)
{
    PW32K_GDI_BRUSH Brush;
    W32K_RGN Rgn, Frame;
    BOOL Result;

    Brush = W32kReferenceBrush(BrushHandle);
    if (Brush == NULL)
        return FALSE;
    if (!W32kCopyRegionObject(RegionHandle, &Rgn))
    {
        W32kDereferenceGdiObject(Brush);
        return FALSE;
    }
    W32kRgnInitialize(&Frame);
    Result = W32kFrameRegion(&Frame, &Rgn, Width, Height);
    if (Result)
        Result = W32kPaintRegionRects(Handle, &Frame, Brush, TRUE, 0);
    W32kRgnFree(&Frame);
    W32kRgnFree(&Rgn);
    W32kDereferenceGdiObject(Brush);
    return Result;
}

BOOL
APIENTRY
NtGdiInvertRgn(
    _In_ HDC Handle,
    _In_ HRGN RegionHandle)
{
    PW32K_GDI_BRUSH Brush;
    W32K_RGN Rgn;
    BOOL Result;

    if (!W32kCopyRegionObject(RegionHandle, &Rgn))
        return FALSE;
    Brush = W32kReferenceStock(BLACK_BRUSH);
    ASSERT(Brush != NULL);
    Result = W32kPaintRegionRects(Handle, &Rgn, Brush, FALSE, R2_NOT);
    W32kDereferenceGdiObject(Brush);
    W32kRgnFree(&Rgn);
    return Result;
}

typedef struct _W32K_FLOOD
{
    SURFOBJ *Surface;
    CLIPOBJ *Clip;
    RECTL Bounds;
    PULONG Visited;
    ULONG Pixel;
    UINT Type;
} W32K_FLOOD, *PW32K_FLOOD;

static
BOOLEAN
W32kFloodInterior(
    _In_ const W32K_FLOOD *Flood,
    _In_ LONG X,
    _In_ LONG Y)
{
    ULONG Pixel;

    if (X < Flood->Bounds.left || X >= Flood->Bounds.right || Y < Flood->Bounds.top || Y >= Flood->Bounds.bottom)
        return FALSE;
    if (!W32kEngClipContains(Flood->Clip, X, Y))
        return FALSE;
    Pixel = W32kEngGetPixel(Flood->Surface, X, Y);
    return Flood->Type == FLOODFILLBORDER ? Pixel != Flood->Pixel : Pixel == Flood->Pixel;
}

static
BOOLEAN
W32kFloodVisited(
    _Inout_ PW32K_FLOOD Flood,
    _In_ LONG X,
    _In_ LONG Y,
    _In_ BOOLEAN Mark)
{
    ULONG_PTR Bit = (ULONG_PTR)(Y - Flood->Bounds.top) * (ULONG_PTR)(Flood->Bounds.right - Flood->Bounds.left) +
                    (ULONG_PTR)(X - Flood->Bounds.left);
    BOOLEAN Set = (Flood->Visited[Bit / 32] & (1UL << (Bit % 32))) != 0;

    if (Mark)
        Flood->Visited[Bit / 32] |= 1UL << (Bit % 32);
    return Set;
}

typedef struct _W32K_FLOOD_LIST
{
    PRECTL Items;
    ULONG Count;
    ULONG Capacity;
} W32K_FLOOD_LIST, *PW32K_FLOOD_LIST;

static
BOOLEAN
W32kFloodPush(
    _Inout_ PW32K_FLOOD_LIST List,
    _In_ LONG Left,
    _In_ LONG Top,
    _In_ LONG Right)
{
    PRECTL Items;
    ULONG Capacity;

    if (List->Count == List->Capacity)
    {
        if (List->Capacity > MAXULONG / sizeof(RECTL) / 2)
            return FALSE;
        Capacity = List->Capacity != 0 ? List->Capacity * 2 : 64;
        Items = ExAllocatePoolUninitialized(PagedPool, Capacity * sizeof(RECTL), W32K_TAG_PAINT);
        if (Items == NULL)
            return FALSE;
        if (List->Items != NULL)
        {
            RtlCopyMemory(Items, List->Items, List->Count * sizeof(RECTL));
            ExFreePoolWithTag(List->Items, W32K_TAG_PAINT);
        }
        List->Items = Items;
        List->Capacity = Capacity;
    }
    List->Items[List->Count].left = Left;
    List->Items[List->Count].top = Top;
    List->Items[List->Count].right = Right;
    List->Items[List->Count].bottom = Top + 1;
    List->Count++;
    return TRUE;
}

/* Scan line flood fill with an explicit stack of seeds: collects the rows to paint before any pixel changes */
static
BOOLEAN
W32kFloodCollect(
    _Inout_ PW32K_FLOOD Flood,
    _In_ LONG X,
    _In_ LONG Y,
    _Inout_ PW32K_FLOOD_LIST Rows)
{
    W32K_FLOOD_LIST Seeds;
    RECTL Seed;
    LONG Left, Right, Row, Column;
    BOOLEAN Result = TRUE;
    INT Direction;

    RtlZeroMemory(&Seeds, sizeof(Seeds));
    if (!W32kFloodPush(&Seeds, X, Y, X + 1))
        return FALSE;
    while (Seeds.Count != 0 && Result)
    {
        Seed = Seeds.Items[--Seeds.Count];
        if (W32kFloodVisited(Flood, Seed.left, Seed.top, FALSE) || !W32kFloodInterior(Flood, Seed.left, Seed.top))
            continue;
        Left = Seed.left;
        Right = Seed.left + 1;
        while (W32kFloodInterior(Flood, Left - 1, Seed.top) && !W32kFloodVisited(Flood, Left - 1, Seed.top, FALSE))
            Left--;
        while (W32kFloodInterior(Flood, Right, Seed.top) && !W32kFloodVisited(Flood, Right, Seed.top, FALSE))
            Right++;
        for (Column = Left; Column < Right; Column++)
            W32kFloodVisited(Flood, Column, Seed.top, TRUE);
        if (!W32kFloodPush(Rows, Left, Seed.top, Right))
        {
            Result = FALSE;
            break;
        }
        for (Direction = -1; Direction <= 1 && Result; Direction += 2)
        {
            Row = Seed.top + Direction;
            if (Row < Flood->Bounds.top || Row >= Flood->Bounds.bottom)
                continue;
            for (Column = Left; Column < Right && Result; Column++)
            {
                if (!W32kFloodInterior(Flood, Column, Row) || W32kFloodVisited(Flood, Column, Row, FALSE))
                    continue;
                Result = W32kFloodPush(&Seeds, Column, Row, Column + 1);
                while (Column + 1 < Right && W32kFloodInterior(Flood, Column + 1, Row))
                    Column++;
            }
        }
    }
    if (Seeds.Items != NULL)
        ExFreePoolWithTag(Seeds.Items, W32K_TAG_PAINT);
    return Result;
}

BOOL
APIENTRY
NtGdiExtFloodFill(
    _In_ HDC Handle,
    _In_ INT X,
    _In_ INT Y,
    _In_ COLORREF Color,
    _In_ UINT Type)
{
    W32K_FLOOD_LIST Rows;
    W32K_BRUSH Realized;
    W32K_FLOOD Flood;
    W32K_DRAW Draw;
    SIZE_T Bits;
    POINT Point;
    PW32K_DC Dc;
    ULONG Rop3;
    ULONG Index;
    BOOL Result = FALSE;

    if (Type != FLOODFILLBORDER && Type != FLOODFILLSURFACE)
        return FALSE;
    W32kMergeFramesUnder(Handle, NULL);
    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    if (!W32kDrawBegin(Dc, &Draw, NULL))
    {
        W32kUnlockDc(Dc);
        return FALSE;
    }
    if (Draw.Surface->pvScan0 == NULL)
    {
        /* FIXME: flood fills on device surfaces without CPU-visible bits are refused */
        W32kDrawEnd(&Draw);
        W32kUnlockDc(Dc);
        return FALSE;
    }
    Point.x = X;
    Point.y = Y;
    W32kDrawLogicalToSurface(&Draw, &Point, 1);
    RtlZeroMemory(&Flood, sizeof(Flood));
    Flood.Surface = Draw.Surface;
    Flood.Clip = &Draw.Clip.ClipObj;
    Flood.Type = Type;
    Flood.Pixel = W32kDrawColor(&Draw, Color);
    Flood.Bounds.left = max(Draw.Clip.ClipObj.rclBounds.left, 0);
    Flood.Bounds.top = max(Draw.Clip.ClipObj.rclBounds.top, 0);
    Flood.Bounds.right = min(Draw.Clip.ClipObj.rclBounds.right, Draw.Surface->sizlBitmap.cx);
    Flood.Bounds.bottom = min(Draw.Clip.ClipObj.rclBounds.bottom, Draw.Surface->sizlBitmap.cy);
    RtlZeroMemory(&Rows, sizeof(Rows));
    if (Flood.Bounds.left < Flood.Bounds.right && Flood.Bounds.top < Flood.Bounds.bottom &&
        W32kFloodInterior(&Flood, Point.x, Point.y))
    {
        Bits = (SIZE_T)(Flood.Bounds.right - Flood.Bounds.left) * (SIZE_T)(Flood.Bounds.bottom - Flood.Bounds.top);
        Flood.Visited = ExAllocatePoolZero(PagedPool, (Bits + 31) / 32 * sizeof(ULONG), W32K_TAG_PAINT);
        if (Flood.Visited != NULL && W32kFloodCollect(&Flood, Point.x, Point.y, &Rows) &&
            W32kDrawRealizeBrush(&Draw, Dc->Brush, &Realized))
        {
            Rop3 = W32kEngRop2ToRop3(Draw.Attr.Rop2);
            Result = TRUE;
            for (Index = 0; Index < Rows.Count; Index++)
            {
                if (!W32kDrawBlt(&Draw, &Rows.Items[Index], NULL, NULL, NULL, &Realized, (ROP4)((Rop3 << 8) | Rop3)))
                    Result = FALSE;
            }
        }
        if (Flood.Visited != NULL)
            ExFreePoolWithTag(Flood.Visited, W32K_TAG_PAINT);
        if (Rows.Items != NULL)
            ExFreePoolWithTag(Rows.Items, W32K_TAG_PAINT);
    }
    W32kDrawEnd(&Draw);
    W32kUnlockDc(Dc);
    return Result;
}

BOOL
APIENTRY
NtGdiPtVisible(
    _In_ HDC Handle,
    _In_ INT X,
    _In_ INT Y)
{
    W32K_PATH_CONTEXT Context;
    POINT Point;
    PW32K_DC Dc;
    BOOL Result;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return (BOOL)-1;
    W32kPathContext(Dc, &Context);
    Point.x = X;
    Point.y = Y;
    W32kPathLogicalToDevice(&Context, &Point, 1);
    Result = W32kRgnPtIn(W32kDcClipRegion(Dc), Point.x + Dc->Origin.x, Point.y + Dc->Origin.y);
    W32kUnlockDc(Dc);
    return Result;
}

BOOL
APIENTRY
NtGdiRectVisible(
    _In_ HDC Handle,
    _In_ LPRECT UserRect)
{
    W32K_PATH_CONTEXT Context;
    POINT Points[2];
    RECT Rect;
    PW32K_DC Dc;
    BOOL Result;

    _SEH2_TRY
    {
        ProbeForRead(UserRect, sizeof(*UserRect), sizeof(ULONG));
        Rect = *UserRect;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return -1;
    W32kPathContext(Dc, &Context);
    Points[0].x = Rect.left;
    Points[0].y = Rect.top;
    Points[1].x = Rect.right;
    Points[1].y = Rect.bottom;
    W32kPathLogicalToDevice(&Context, Points, 2);
    Rect.left = min(Points[0].x, Points[1].x) + Dc->Origin.x;
    Rect.right = max(Points[0].x, Points[1].x) + Dc->Origin.x;
    Rect.top = min(Points[0].y, Points[1].y) + Dc->Origin.y;
    Rect.bottom = max(Points[0].y, Points[1].y) + Dc->Origin.y;
    Result = W32kRgnRectIn(W32kDcClipRegion(Dc), &Rect);
    W32kUnlockDc(Dc);
    return Result;
}

BOOL
APIENTRY
NtGdiSetBrushOrg(
    _In_ HDC Handle,
    _In_ INT X,
    _In_ INT Y,
    _Out_opt_ LPPOINT Previous)
{
    W32K_DC_ATTR Attr;
    POINT Old;
    PW32K_DC Dc;
    BOOL Result = TRUE;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    W32kDcReadAttr(Dc, &Attr);
    Old = Attr.BrushOrigin;
    Attr.BrushOrigin.x = X;
    Attr.BrushOrigin.y = Y;
    W32kDcWriteAttr(Dc, &Attr);
    W32kUnlockDc(Dc);
    if (Previous != NULL)
    {
        _SEH2_TRY
        {
            ProbeForWrite(Previous, sizeof(*Previous), sizeof(ULONG));
            *Previous = Old;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Result = FALSE;
        }
        _SEH2_END;
    }
    return Result;
}

BOOL
APIENTRY
NtGdiGetMiterLimit(
    _In_ HDC Handle,
    _Out_ PDWORD Limit)
{
    W32K_DC_ATTR Attr;
    PW32K_DC Dc;
    BOOL Result = TRUE;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    W32kDcReadAttr(Dc, &Attr);
    W32kUnlockDc(Dc);
    if (Limit != NULL)
    {
        _SEH2_TRY
        {
            ProbeForWrite(Limit, sizeof(*Limit), sizeof(ULONG));
            *Limit = Attr.MiterLimit;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Result = FALSE;
        }
        _SEH2_END;
    }
    return Result;
}

BOOL
APIENTRY
NtGdiSetMiterLimit(
    _In_ HDC Handle,
    _In_ DWORD Limit,
    _Out_opt_ PDWORD Previous)
{
    W32K_DC_ATTR Attr;
    PW32K_DC Dc;
    DWORD Old;
    BOOL Result = TRUE;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    W32kDcReadAttr(Dc, &Attr);
    Old = Attr.MiterLimit;
    Attr.MiterLimit = Limit;
    W32kDcWriteAttr(Dc, &Attr);
    W32kUnlockDc(Dc);
    if (Previous != NULL)
    {
        _SEH2_TRY
        {
            ProbeForWrite(Previous, sizeof(*Previous), sizeof(ULONG));
            *Previous = Old;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Result = FALSE;
        }
        _SEH2_END;
    }
    return Result;
}

COLORREF
APIENTRY
NtGdiGetNearestColor(
    _In_ HDC Handle,
    _In_ COLORREF Color)
{
    W32K_DRAW Draw;
    PW32K_DC Dc;
    COLORREF Result;

    Dc = W32kLockDcQuiet(Handle);
    if (Dc == NULL)
        return CLR_INVALID;
    if (W32kDrawBegin(Dc, &Draw, NULL) || W32kDrawBeginSource(Dc, &Draw))
    {
        Result = W32kDrawNearestColor(&Draw, Color);
        W32kDrawEnd(&Draw);
    }
    else
    {
        Result = Color & 0x00FFFFFF;
    }
    W32kUnlockDc(Dc);
    return Result;
}

UINT
APIENTRY
NtGdiGetBoundsRect(
    _In_ HDC Handle,
    _Out_ LPRECT UserRect,
    _In_ DWORD Flags)
{
    W32K_PATH_CONTEXT Context;
    RECT Rect;
    PW32K_DC Dc;
    UINT Result;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return 0;
    W32kPathContext(Dc, &Context);
    if (W32kBoundsEmpty(&Dc->Bounds))
    {
        RtlZeroMemory(&Rect, sizeof(Rect));
        Result = DCB_RESET;
    }
    else
    {
        Rect = Dc->Bounds;
        Rect.left = max(Rect.left, 0);
        Rect.top = max(Rect.top, 0);
        Rect.right = min(Rect.right, Context.Attr.VisRect.right - Context.Attr.VisRect.left);
        Rect.bottom = min(Rect.bottom, Context.Attr.VisRect.bottom - Context.Attr.VisRect.top);
        Result = DCB_SET;
        if (!W32kDcDeviceToLogical(&Context.Attr, &Context.World, (PPOINT)&Rect, 2))
            RtlZeroMemory(&Rect, sizeof(Rect));
    }
    if (Flags & DCB_RESET)
        W32kResetDcBounds(&Dc->Bounds);
    W32kUnlockDc(Dc);
    if (UserRect == NULL)
        return 0;
    _SEH2_TRY
    {
        ProbeForWrite(UserRect, sizeof(*UserRect), sizeof(ULONG));
        *UserRect = Rect;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Result = 0;
    }
    _SEH2_END;
    return Result;
}

UINT
APIENTRY
NtGdiSetBoundsRect(
    _In_ HDC Handle,
    _In_opt_ LPRECT UserRect,
    _In_ DWORD Flags)
{
    W32K_PATH_CONTEXT Context;
    RECT Rect;
    PW32K_DC Dc;
    UINT Result;

    if ((Flags & DCB_ENABLE) && (Flags & DCB_DISABLE))
        return 0;
    if ((Flags & DCB_ACCUMULATE) && UserRect != NULL)
    {
        _SEH2_TRY
        {
            ProbeForRead(UserRect, sizeof(*UserRect), sizeof(ULONG));
            Rect = *UserRect;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return 0);
        }
        _SEH2_END;
    }
    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return 0;
    Result = (Dc->BoundsEnabled ? DCB_ENABLE : DCB_DISABLE) | (W32kBoundsEmpty(&Dc->Bounds) ? DCB_RESET : DCB_SET);
    if (Flags & DCB_RESET)
        W32kResetDcBounds(&Dc->Bounds);
    if ((Flags & DCB_ACCUMULATE) && UserRect != NULL)
    {
        W32kPathContext(Dc, &Context);
        W32kPathLogicalToDevice(&Context, (PPOINT)&Rect, 2);
        Dc->Bounds.left = min(Dc->Bounds.left, min(Rect.left, Rect.right));
        Dc->Bounds.top = min(Dc->Bounds.top, min(Rect.top, Rect.bottom));
        Dc->Bounds.right = max(Dc->Bounds.right, max(Rect.left, Rect.right));
        Dc->Bounds.bottom = max(Dc->Bounds.bottom, max(Rect.top, Rect.bottom));
    }
    if (Flags & DCB_ENABLE)
        Dc->BoundsEnabled = TRUE;
    if (Flags & DCB_DISABLE)
        Dc->BoundsEnabled = FALSE;
    W32kUnlockDc(Dc);
    return Result;
}

BOOL
W32kKPolygon(
    _In_ HDC Handle,
    _In_reads_(Count) const POINT *Points,
    _In_ ULONG Count)
{
    W32K_SHAPE Shape;

    if (Count < 2)
        return FALSE;
    RtlZeroMemory(&Shape, sizeof(Shape));
    Shape.Kind = W32kShapePolyPolygon;
    Shape.Points = Points;
    Shape.Counts = &Count;
    Shape.Count = 1;
    Shape.Fill = TRUE;
    return W32kPaintShape(Handle, &Shape);
}

BOOL
W32kKPolyline(
    _In_ HDC Handle,
    _In_reads_(Count) const POINT *Points,
    _In_ ULONG Count)
{
    W32K_SHAPE Shape;

    if (Count < 2)
        return FALSE;
    RtlZeroMemory(&Shape, sizeof(Shape));
    Shape.Kind = W32kShapePolyPolyline;
    Shape.Points = Points;
    Shape.Counts = &Count;
    Shape.Count = 1;
    return W32kPaintShape(Handle, &Shape);
}
