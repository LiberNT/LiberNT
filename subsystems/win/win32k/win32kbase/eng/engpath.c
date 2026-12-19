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
