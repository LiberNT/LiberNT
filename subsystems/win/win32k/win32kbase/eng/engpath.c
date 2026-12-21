/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GDI engine path objects and their enumeration
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "engp.h"

ENGAPI
VOID
APIENTRY
PATHOBJ_vEnumStart(
    _Inout_ PATHOBJ *PathObj)
{
    if (PathObj != NULL)
        W32K_PATH_OF(PathObj)->Next = 0;
}

ENGAPI
BOOL
APIENTRY
PATHOBJ_bEnum(
    _Inout_ PATHOBJ *PathObj,
    _Out_ PATHDATA *Data)
{
    PW32K_PATH Path;
    PW32K_PATH_RECORD Record;

    if (PathObj == NULL || Data == NULL)
        return FALSE;
    Path = W32K_PATH_OF(PathObj);
    if (Path->Next >= Path->RecordCount)
    {
        Data->flags = 0;
        Data->count = 0;
        Data->pptfx = NULL;
        return FALSE;
    }

    Record = &Path->Records[Path->Next++];
    ASSERT(Record->Start + Record->Count <= Path->PointCount);
    Data->flags = Record->Flags;
    if (Path->Next == Path->RecordCount && Path->FigureOpen)
        Data->flags |= PD_ENDSUBPATH;
    Data->count = Record->Count;
    Data->pptfx = &Path->Points[Record->Start];
    return Path->Next < Path->RecordCount;
}

ENGAPI
VOID
APIENTRY
PATHOBJ_vGetBounds(
    _In_ PATHOBJ *PathObj,
    _Out_ PRECTFX Bounds)
{
    if (PathObj == NULL)
    {
        RtlZeroMemory(Bounds, sizeof(*Bounds));
        return;
    }
    *Bounds = W32K_PATH_OF(PathObj)->Bounds;
}

W32KBASEAPI
BOOLEAN
NTAPI
W32kEngInitLineStyle(
    _In_opt_ SURFOBJ *Surface,
    _In_ const LINEATTRS *LineAttributes,
    _Out_ PW32K_LINE_STYLE Style)
{
    PW32K_PDEV Pdev = Surface != NULL ? W32K_SURFACE_OF(Surface)->Pdev : NULL;
    ULONG Index;

    ASSERT(LineAttributes != NULL);
    ASSERT(Style != NULL);

    RtlZeroMemory(Style, sizeof(*Style));
    Style->StartGap = (LineAttributes->fl & LA_STARTGAP) != 0;
    if (LineAttributes->fl & LA_ALTERNATE)
    {
        Style->Lengths[0] = 1;
        Style->Lengths[1] = 1;
        Style->Count = 2;
        Style->Total = 2;
        Style->XStep = Style->YStep = Style->Denominator = 1;
        return TRUE;
    }
    if (!(LineAttributes->fl & LA_STYLED) || LineAttributes->pstyle == NULL || LineAttributes->cstyle == 0)
        return FALSE;
    if (LineAttributes->cstyle > W32K_MAX_LINE_STYLE)
        /* FIXME: a style array longer than the sixteen entries of a user style is drawn solid */
        return FALSE;
    for (Index = 0; Index < LineAttributes->cstyle; Index++)
    {
        if (LineAttributes->pstyle[Index].l < 0)
            return FALSE;
        Style->Lengths[Index] = LineAttributes->pstyle[Index].l;
        Style->Total += (ULONGLONG)Style->Lengths[Index];
    }
    Style->Count = LineAttributes->cstyle;
    if (Style->Count & 1)
        Style->Total *= 2;
    if (Style->Total == 0)
        return FALSE;
    if (Pdev != NULL && Pdev->GdiInfo.xStyleStep != 0 && Pdev->GdiInfo.yStyleStep != 0 &&
        Pdev->GdiInfo.denStyleStep != 0)
    {
        Style->XStep = Pdev->GdiInfo.xStyleStep;
        Style->YStep = Pdev->GdiInfo.yStyleStep;
        Style->Denominator = Pdev->GdiInfo.denStyleStep;
    }
    else
    {
        /* FIXME: an engine bitmap takes the style steps of the display drivers, three pixels a step, until measured */
        Style->XStep = 1;
        Style->YStep = 1;
        Style->Denominator = 3;
    }
    Style->Position = (ULONGLONG)HIWORD(LineAttributes->elStyleState.l) * Style->Denominator +
                      LOWORD(LineAttributes->elStyleState.l);
    return TRUE;
}

/* A line whose minor axis advances more style units than its major one is styled along y */
W32KBASEAPI
ULONG
NTAPI
W32kEngLineStyleAdvance(
    _In_ const W32K_LINE_STYLE *Style,
    _In_ LONGLONG Ax,
    _In_ LONGLONG Ay)
{
    ASSERT(Ax >= 0);
    ASSERT(Ay >= 0);
    return ((ULONGLONG)Ay * Style->YStep >= (ULONGLONG)Ax * Style->XStep) ? Style->YStep : Style->XStep;
}

W32KBASEAPI
LONG
NTAPI
W32kEngLineStyleState(
    _In_ const W32K_LINE_STYLE *Style)
{
    ULONGLONG Units;

    ASSERT(Style->Total != 0);
    ASSERT(Style->Denominator != 0);
    Units = Style->Position / Style->Denominator;
    return (LONG)MAKELONG((WORD)(Style->Position % Style->Denominator), (WORD)(Units % Style->Total));
}

/*
 * A line stepped as the engine draws it: pixel k of the Steps pixels sits k
 * pixels along the major axis and ceil((k * Amin - Amaj / 2) / Amaj) along the
 * minor one, so the pixels a rectangle holds form one range of k.
 */
typedef struct _W32K_LINE_STEP
{
    LONGLONG X1;
    LONGLONG Y1;
    LONG Sx;
    LONG Sy;
    LONGLONG Ax;
    LONGLONG Ay;
    LONGLONG Steps;
    BOOLEAN XMajor;
} W32K_LINE_STEP, *PW32K_LINE_STEP;

static
VOID
W32kInitLineStep(
    _Out_ PW32K_LINE_STEP Step,
    _In_ const POINTFIX *Start,
    _In_ const POINTFIX *End)
{
    LONGLONG Dx;
    LONGLONG Dy;

    /* FIXME: the endpoints are rounded to pixels as the engine's own lines are; the GIQ rules for fractional endpoints are not applied */
    Step->X1 = FXTOLROUND(Start->x);
    Step->Y1 = FXTOLROUND(Start->y);
    Dx = (LONGLONG)FXTOLROUND(End->x) - Step->X1;
    Dy = (LONGLONG)FXTOLROUND(End->y) - Step->Y1;
    Step->Ax = Dx < 0 ? -Dx : Dx;
    Step->Ay = Dy < 0 ? -Dy : Dy;
    Step->Sx = Dx < 0 ? -1 : 1;
    Step->Sy = Dy < 0 ? -1 : 1;
    Step->Steps = max(Step->Ax, Step->Ay);
    Step->XMajor = Step->Ax > Step->Ay;
}

/* The range [First, Last) of k where Origin + Sign * k lies in [Low, High) */
static
VOID
W32kMajorStepRange(
    _In_ LONGLONG Origin,
    _In_ LONG Sign,
    _In_ LONGLONG Low,
    _In_ LONGLONG High,
    _Out_ PLONGLONG First,
    _Out_ PLONGLONG Last)
{
    if (Sign > 0)
    {
        *First = Low - Origin;
        *Last = High - Origin;
    }
    else
    {
        *First = Origin - High + 1;
        *Last = Origin - Low + 1;
    }
}

/* The first k whose pixel has moved Count pixels along the minor axis */
static
LONGLONG
W32kMinorFirstStep(
    _In_ const W32K_LINE_STEP *Step,
    _In_ LONGLONG Count)
{
    LONGLONG Major = Step->XMajor ? Step->Ax : Step->Ay;
    LONGLONG Minor = Step->XMajor ? Step->Ay : Step->Ax;

    if (Count <= 0)
        return 0;
    if (Minor == 0)
        return MAXLONGLONG;
    ASSERT(Major >= Minor);
    return ((Count - 1) * Major + Major / 2) / Minor + 1;
}

/* The range [First, Last) of k whose pixel lies in [Low, High) on the minor axis */
static
VOID
W32kMinorStepRange(
    _In_ const W32K_LINE_STEP *Step,
    _In_ LONGLONG Origin,
    _In_ LONG Sign,
    _In_ LONGLONG Low,
    _In_ LONGLONG High,
    _Out_ PLONGLONG First,
    _Out_ PLONGLONG Last)
{
    LONGLONG CountLow;
    LONGLONG CountHigh;

    if (Sign > 0)
    {
        CountLow = Low - Origin;
        CountHigh = High - Origin - 1;
    }
    else
    {
        CountLow = Origin - High + 1;
        CountHigh = Origin - Low;
    }
    if (CountHigh < 0 || CountHigh < CountLow)
    {
        *First = 0;
        *Last = 0;
        return;
    }
    *First = W32kMinorFirstStep(Step, CountLow);
    *Last = W32kMinorFirstStep(Step, CountHigh + 1);
}

static
VOID
W32kRectStepRange(
    _In_ const W32K_LINE_STEP *Step,
    _In_ const RECTL *Rect,
    _Out_ PLONGLONG First,
    _Out_ PLONGLONG Last)
{
    LONGLONG MajorFirst;
    LONGLONG MajorLast;
    LONGLONG MinorFirst;
    LONGLONG MinorLast;

    if (Step->XMajor)
    {
        W32kMajorStepRange(Step->X1, Step->Sx, Rect->left, Rect->right, &MajorFirst, &MajorLast);
        W32kMinorStepRange(Step, Step->Y1, Step->Sy, Rect->top, Rect->bottom, &MinorFirst, &MinorLast);
    }
    else
    {
        W32kMajorStepRange(Step->Y1, Step->Sy, Rect->top, Rect->bottom, &MajorFirst, &MajorLast);
        W32kMinorStepRange(Step, Step->X1, Step->Sx, Rect->left, Rect->right, &MinorFirst, &MinorLast);
    }
    *First = max(max(MajorFirst, MinorFirst), 0);
    *Last = min(min(MajorLast, MinorLast), Step->Steps);
    if (*Last < *First)
        *Last = *First;
}

/* A pixel is visible inside the clip bounds and one rectangle of the region, as the engine's own pixels are */
static
VOID
W32kClipRectStepRange(
    _In_ const W32K_LINE_STEP *Step,
    _In_ CLIPOBJ *ClipObj,
    _In_ const RECTL *Rect,
    _Out_ PLONGLONG First,
    _Out_ PLONGLONG Last)
{
    RECTL Visible;

    if (!W32kEngIntersectRect(&Visible, &ClipObj->rclBounds, Rect))
    {
        *First = 0;
        *Last = 0;
        return;
    }
    W32kRectStepRange(Step, &Visible, First, Last);
}

/* The next visible run at or after pixel From, merged with the runs of the neighbouring rectangles it touches */
static
BOOLEAN
W32kNextClipRun(
    _In_ const W32K_LINE_STEP *Step,
    _In_opt_ CLIPOBJ *ClipObj,
    _In_ LONGLONG From,
    _Out_ PLONGLONG Start,
    _Out_ PLONGLONG Stop)
{
    const RECTL *Rects;
    ULONG Count;
    ULONG Index;
    LONGLONG First;
    LONGLONG Last;
    LONGLONG BestStart = MAXLONGLONG;
    LONGLONG BestStop = 0;
    BOOLEAN Extended;

    ASSERT(From >= 0);

    if (ClipObj == NULL || ClipObj->iDComplexity == DC_TRIVIAL)
    {
        if (From >= Step->Steps)
            return FALSE;
        *Start = From;
        *Stop = Step->Steps;
        return TRUE;
    }
    if (ClipObj->iDComplexity == DC_RECT)
    {
        Rects = &ClipObj->rclBounds;
        Count = 1;
    }
    else
    {
        Rects = W32K_CLIP_OF(ClipObj)->Rects;
        Count = W32K_CLIP_OF(ClipObj)->Count;
        ASSERT(Count == 0 || Rects != NULL);
    }

    for (Index = 0; Index < Count; Index++)
    {
        W32kClipRectStepRange(Step, ClipObj, &Rects[Index], &First, &Last);
        if (Last <= From || First == Last)
            continue;
        First = max(First, From);
        if (First < BestStart)
        {
            BestStart = First;
            BestStop = Last;
        }
    }
    if (BestStart == MAXLONGLONG)
        return FALSE;
    do
    {
        Extended = FALSE;
        for (Index = 0; Index < Count; Index++)
        {
            W32kClipRectStepRange(Step, ClipObj, &Rects[Index], &First, &Last);
            if (First < Last && First <= BestStop && Last > BestStop)
            {
                BestStop = Last;
                Extended = TRUE;
            }
        }
    } while (Extended);
    ASSERT(BestStart < BestStop);
    ASSERT(BestStop <= Step->Steps);
    *Start = BestStart;
    *Stop = BestStop;
    return TRUE;
}

/* The next line segment of the path, the closing line of a closed figure included */
static
BOOLEAN
W32kNextClipSegment(
    _In_ PW32K_PATH Path,
    _Inout_ PW32K_CLIP_LINES Lines,
    _Out_ POINTFIX *Start,
    _Out_ POINTFIX *End)
{
    PW32K_PATH_RECORD Record;
    POINTFIX Point;

    while (Lines->Record < Path->RecordCount)
    {
        Record = &Path->Records[Lines->Record];
        ASSERT(Record->Start + Record->Count <= Path->PointCount);
        if (Record->Flags & PD_BEZIERS)
        {
            /* FIXME: a path with Béziers, which the documentation rules out, ends the enumeration */
            Lines->Record = Path->RecordCount;
            return FALSE;
        }
        if (Lines->Point < Record->Count)
        {
            Point = Path->Points[Record->Start + Lines->Point];
            Lines->Point++;
            if ((Lines->Point == 1 && (Record->Flags & PD_BEGINSUBPATH)) || !Lines->HavePrevious)
            {
                /* FIXME: each figure restarts the style, as the engine's own lines do; whether Windows carries it on is not measured */
                if (Lines->Styled)
                    Lines->Style.Position = Lines->StyleStart;
                Lines->FigureStart = Point;
                Lines->Previous = Point;
                Lines->HavePrevious = TRUE;
                continue;
            }
            *Start = Lines->Previous;
            *End = Point;
            Lines->Previous = Point;
            return TRUE;
        }
        if ((Record->Flags & PD_CLOSEFIGURE) && !Lines->Closed && Lines->HavePrevious)
        {
            Lines->Closed = TRUE;
            *Start = Lines->Previous;
            *End = Lines->FigureStart;
            Lines->Previous = Lines->FigureStart;
            return TRUE;
        }
        Lines->Record++;
        Lines->Point = 0;
        Lines->Closed = FALSE;
    }
    return FALSE;
}

ENGAPI
VOID
APIENTRY
PATHOBJ_vEnumStartClipLines(
    _Inout_ PATHOBJ *PathObj,
    _In_ CLIPOBJ *ClipObj,
    _In_ SURFOBJ *SurfObj,
    _In_ LINEATTRS *LineAttributes)
{
    PW32K_CLIP_LINES Lines;

    if (PathObj == NULL)
        return;
    Lines = &W32K_PATH_OF(PathObj)->ClipLines;
    RtlZeroMemory(Lines, sizeof(*Lines));
    Lines->Clip = ClipObj;
    if (LineAttributes != NULL)
    {
        /* TODO: cosmetic wide lines, for which the enumeration walks the path as many times as the widened figure needs */
        Lines->Styled = W32kEngInitLineStyle(SurfObj, LineAttributes, &Lines->Style);
        Lines->StyleStart = Lines->Style.Position;
    }
    Lines->Started = TRUE;
}

/* One segment a call, again with its next runs while they do not fit; runs count pixels from the first pixel of the unclipped line */
ENGAPI
BOOL
APIENTRY
PATHOBJ_bEnumClipLines(
    _Inout_ PATHOBJ *PathObj,
    _In_ ULONG Size,
    _Out_writes_bytes_(Size) CLIPLINE *Lines)
{
    PW32K_PATH Path;
    PW32K_CLIP_LINES State;
    W32K_CLIP_LINES Ahead;
    W32K_LINE_STEP Step;
    POINTFIX Start;
    POINTFIX End;
    LONGLONG RunStart;
    LONGLONG RunStop;
    ULONG Capacity;
    ULONG Count = 0;

    if (PathObj == NULL || Lines == NULL || Size < sizeof(CLIPLINE))
        return FALSE;
    Capacity = (Size - FIELD_OFFSET(CLIPLINE, arun)) / sizeof(RUN);
    ASSERT(Capacity >= 1);
    RtlZeroMemory(Lines, sizeof(*Lines));
    Path = W32K_PATH_OF(PathObj);
    State = &Path->ClipLines;
    if (!State->Started)
        return FALSE;

    if (!State->SegmentOpen)
    {
        if (!W32kNextClipSegment(Path, State, &State->SegmentStart, &State->SegmentEnd))
        {
            State->Started = FALSE;
            return FALSE;
        }
        State->SegmentOpen = TRUE;
        State->Resume = 0;
        W32kInitLineStep(&Step, &State->SegmentStart, &State->SegmentEnd);
        State->SegmentStyleState = State->Styled ? W32kEngLineStyleState(&State->Style) : 0;
        if (State->Styled)
            State->Style.Position += (ULONGLONG)Step.Steps * W32kEngLineStyleAdvance(&State->Style, Step.Ax, Step.Ay);
    }
    else
    {
        W32kInitLineStep(&Step, &State->SegmentStart, &State->SegmentEnd);
    }

    Lines->ptfxA = State->SegmentStart;
    Lines->ptfxB = State->SegmentEnd;
    Lines->lStyleState = State->SegmentStyleState;
    while (Count < Capacity && W32kNextClipRun(&Step, State->Clip, State->Resume, &RunStart, &RunStop))
    {
        ASSERT(RunStart >= State->Resume);
        ASSERT(RunStop > RunStart);
        ASSERT(RunStop <= Step.Steps);
        /* FIXME: iStop is taken as the last pixel of the run; the RUN documentation only calls it the stopping point */
        Lines->arun[Count].iStart = (LONG)RunStart;
        Lines->arun[Count].iStop = (LONG)(RunStop - 1);
        Count++;
        State->Resume = RunStop;
    }
    Lines->c = Count;
    if (Count == Capacity && W32kNextClipRun(&Step, State->Clip, State->Resume, &RunStart, &RunStop))
        return TRUE;

    State->SegmentOpen = FALSE;
    Ahead = *State;
    if (W32kNextClipSegment(Path, &Ahead, &Start, &End))
        return TRUE;
    State->Started = FALSE;
    return FALSE;
}

ENGAPI
PATHOBJ *
APIENTRY
EngCreatePath(VOID)
{
    PW32K_PATH Path;

    PAGED_CODE();

    Path = ExAllocatePoolZero(PagedPool, sizeof(*Path), W32K_TAG_ENGINE);
    if (Path == NULL)
        return NULL;
    Path->PathObj.fl = PO_ALL_INTEGERS;
    Path->EngineOwned = TRUE;
    return &Path->PathObj;
}

ENGAPI
VOID
APIENTRY
EngDeletePath(
    _In_ _Post_ptr_invalid_ PATHOBJ *ppo)
{
    PW32K_PATH Path;

    PAGED_CODE();

    if (ppo == NULL)
        return;
    Path = W32K_PATH_OF(ppo);
    ASSERT(Path->EngineOwned);
    ASSERT(Path->PointCount <= Path->PointCapacity);
    ASSERT(Path->RecordCount <= Path->RecordCapacity);
    if (Path->Points != NULL)
        ExFreePoolWithTag(Path->Points, W32K_TAG_ENGINE);
    if (Path->Records != NULL)
        ExFreePoolWithTag(Path->Records, W32K_TAG_ENGINE);
    ExFreePoolWithTag(Path, W32K_TAG_ENGINE);
}

static
BOOLEAN
W32kPathGrow(
    _Inout_ PVOID *Array,
    _Inout_ PULONG Capacity,
    _In_ ULONG Used,
    _In_ ULONG Needed,
    _In_ ULONG ElementSize)
{
    ULONG NewCapacity;
    PVOID NewArray;

    ASSERT(Used <= *Capacity);
    if (Needed > MAXULONG - Used)
        return FALSE;
    if (Used + Needed <= *Capacity)
        return TRUE;
    NewCapacity = max(max(Used + Needed, 16), *Capacity < MAXULONG / 2 ? *Capacity * 2 : MAXULONG);
    if (NewCapacity > MAXULONG / ElementSize)
        NewCapacity = Used + Needed;
    if (NewCapacity > MAXULONG / ElementSize)
        return FALSE;
    NewArray = ExAllocatePoolWithTag(PagedPool, (SIZE_T)NewCapacity * ElementSize, W32K_TAG_ENGINE);
    if (NewArray == NULL)
        return FALSE;
    if (Used != 0)
        RtlCopyMemory(NewArray, *Array, (SIZE_T)Used * ElementSize);
    if (*Array != NULL)
        ExFreePoolWithTag(*Array, W32K_TAG_ENGINE);
    *Array = NewArray;
    *Capacity = NewCapacity;
    return TRUE;
}

static
BOOLEAN
W32kPathReserve(
    _Inout_ PW32K_PATH Path,
    _In_ ULONG Points,
    _In_ ULONG Records)
{
    ASSERT(Path->EngineOwned);
    return W32kPathGrow((PVOID *)&Path->Points, &Path->PointCapacity, Path->PointCount, Points, sizeof(POINTFIX)) &&
           W32kPathGrow((PVOID *)&Path->Records, &Path->RecordCapacity, Path->RecordCount, Records, sizeof(W32K_PATH_RECORD));
}

static
VOID
W32kPathAddPoint(
    _Inout_ PW32K_PATH Path,
    _In_ POINTFIX Point)
{
    ASSERT(Path->PointCount < Path->PointCapacity);

    if (Path->PointCount == 0)
    {
        Path->Bounds.xLeft = Path->Bounds.xRight = Point.x;
        Path->Bounds.yTop = Path->Bounds.yBottom = Point.y;
    }
    else
    {
        Path->Bounds.xLeft = min(Path->Bounds.xLeft, Point.x);
        Path->Bounds.yTop = min(Path->Bounds.yTop, Point.y);
        Path->Bounds.xRight = max(Path->Bounds.xRight, Point.x);
        Path->Bounds.yBottom = max(Path->Bounds.yBottom, Point.y);
    }
    if (((Point.x | Point.y) & (LTOFX(1) - 1)) != 0)
        Path->PathObj.fl &= ~PO_ALL_INTEGERS;
    Path->Points[Path->PointCount++] = Point;
}

/* Begins a figure at Point; an open figure before it ends there */
static
BOOL
W32kPathMoveTo(
    _Inout_ PW32K_PATH Path,
    _In_ POINTFIX Point)
{
    PW32K_PATH_RECORD Record;

    if (!W32kPathReserve(Path, 1, 1))
        return FALSE;
    if (Path->FigureOpen)
    {
        ASSERT(Path->RecordCount != 0);
        Path->Records[Path->RecordCount - 1].Flags |= PD_ENDSUBPATH;
    }
    Record = &Path->Records[Path->RecordCount++];
    Record->Flags = PD_BEGINSUBPATH;
    Record->Start = Path->PointCount;
    Record->Count = 1;
    Path->FigureStart = Path->PointCount;
    Path->FigureOpen = TRUE;
    W32kPathAddPoint(Path, Point);
    return TRUE;
}

ENGAPI
BOOL
APIENTRY
PATHOBJ_bMoveTo(
    _In_ PATHOBJ *ppo,
    _In_ POINTFIX ptfx)
{
    PW32K_PATH Path;

    if (ppo == NULL)
        return FALSE;
    Path = W32K_PATH_OF(ppo);
    ASSERT(Path->EngineOwned);
    if (!Path->EngineOwned)
        return FALSE;
    return W32kPathMoveTo(Path, ptfx);
}

/* Appends Count points of one kind to the open figure; after a closed figure a new one starts at its first point */
static
BOOL
W32kPathAppend(
    _Inout_ PATHOBJ *ppo,
    _In_reads_(Count) const POINTFIX *Points,
    _In_ ULONG Count,
    _In_ FLONG Kind)
{
    PW32K_PATH Path;
    PW32K_PATH_RECORD Record;
    ULONG Index;

    if (ppo == NULL)
        return FALSE;
    Path = W32K_PATH_OF(ppo);
    ASSERT(Path->EngineOwned);
    if (!Path->EngineOwned || (Count != 0 && Points == NULL))
        return FALSE;
    if (Count == 0)
        return TRUE;
    if (!Path->FigureOpen)
    {
        if (Path->PointCount == 0)
        {
            /* FIXME: segments into an empty path are refused; the current position Windows starts them from is not measured */
            return FALSE;
        }
        ASSERT(Path->FigureStart < Path->PointCount);
        if (!W32kPathMoveTo(Path, Path->Points[Path->FigureStart]))
            return FALSE;
    }
    if (!W32kPathReserve(Path, Count, 1))
        return FALSE;
    ASSERT(Path->RecordCount != 0);
    Record = &Path->Records[Path->RecordCount - 1];
    ASSERT(!(Record->Flags & PD_ENDSUBPATH));
    if ((Record->Flags & PD_BEZIERS) != Kind)
    {
        if (Record->Count == 1 && (Record->Flags & PD_BEGINSUBPATH))
        {
            Record->Flags = (Record->Flags & ~PD_BEZIERS) | Kind;
        }
        else
        {
            Record = &Path->Records[Path->RecordCount++];
            Record->Flags = Kind;
            Record->Start = Path->PointCount;
            Record->Count = 0;
        }
    }
    ASSERT(Record->Start + Record->Count == Path->PointCount);
    for (Index = 0; Index < Count; Index++)
        W32kPathAddPoint(Path, Points[Index]);
    Record->Count += Count;
    if (Kind == PD_BEZIERS)
    {
        Path->PathObj.fl |= PO_BEZIERS;
        Path->PathObj.cCurves += Count / 3;
    }
    else
    {
        Path->PathObj.cCurves += Count;
    }
    return TRUE;
}

ENGAPI
BOOL
APIENTRY
PATHOBJ_bPolyLineTo(
    _In_ PATHOBJ *ppo,
    _In_count_(cptfx) POINTFIX *pptfx,
    _In_ ULONG cptfx)
{
    return W32kPathAppend(ppo, pptfx, cptfx, 0);
}

ENGAPI
BOOL
APIENTRY
PATHOBJ_bPolyBezierTo(
    _In_ PATHOBJ *ppo,
    _In_count_(cptfx) POINTFIX *pptfx,
    _In_ ULONG cptfx)
{
    if (cptfx % 3 != 0)
        return FALSE;
    return W32kPathAppend(ppo, pptfx, cptfx, PD_BEZIERS);
}

ENGAPI
BOOL
APIENTRY
PATHOBJ_bCloseFigure(
    _In_ PATHOBJ *ppo)
{
    PW32K_PATH Path;

    if (ppo == NULL)
        return FALSE;
    Path = W32K_PATH_OF(ppo);
    ASSERT(Path->EngineOwned);
    if (!Path->EngineOwned || !Path->FigureOpen)
        return FALSE;
    ASSERT(Path->RecordCount != 0);
    Path->Records[Path->RecordCount - 1].Flags |= PD_CLOSEFIGURE | PD_ENDSUBPATH;
    Path->FigureOpen = FALSE;
    return TRUE;
}
