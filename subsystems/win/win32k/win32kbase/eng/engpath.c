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

ENGAPI
VOID
APIENTRY
PATHOBJ_vEnumStartClipLines(
    _Inout_ PATHOBJ *PathObj,
    _In_ CLIPOBJ *ClipObj,
    _In_ SURFOBJ *SurfObj,
    _In_ LINEATTRS *LineAttributes)
{
    UNREFERENCED_PARAMETER(ClipObj);
    UNREFERENCED_PARAMETER(SurfObj);
    UNREFERENCED_PARAMETER(LineAttributes);
    /* TODO: the enumeration of the clipped runs of a path's lines */
    PATHOBJ_vEnumStart(PathObj);
}

ENGAPI
BOOL
APIENTRY
PATHOBJ_bEnumClipLines(
    _Inout_ PATHOBJ *PathObj,
    _In_ ULONG Size,
    _Out_writes_bytes_(Size) CLIPLINE *Lines)
{
    UNREFERENCED_PARAMETER(PathObj);
    if (Lines != NULL && Size >= sizeof(CLIPLINE))
        Lines->c = 0;
    /* TODO: the clipped runs of a path's lines */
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
