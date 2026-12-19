/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GDI engine clip objects and the enumeration of their rectangles
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "engp.h"

BOOLEAN
NTAPI
W32kEngIntersectRect(
    _Out_ PRECTL Result,
    _In_ const RECTL *First,
    _In_ const RECTL *Second)
{
    Result->left = max(First->left, Second->left);
    Result->top = max(First->top, Second->top);
    Result->right = min(First->right, Second->right);
    Result->bottom = min(First->bottom, Second->bottom);
    if (Result->left < Result->right && Result->top < Result->bottom)
        return TRUE;
    RtlZeroMemory(Result, sizeof(*Result));
    return FALSE;
}

VOID
NTAPI
W32kEngInitClip(
    _Out_ PW32K_CLIP Clip,
    _In_ const RECTL *Bounds)
{
    RtlZeroMemory(Clip, sizeof(*Clip));
    Clip->ClipObj.rclBounds = *Bounds;
    Clip->ClipObj.iDComplexity = DC_RECT;
    Clip->ClipObj.iFComplexity = FC_RECT;
    Clip->ClipObj.iMode = TC_RECTANGLES;
    Clip->Rects = Clip->Inline;
    Clip->Inline[0] = *Bounds;
    Clip->Count = 1;
}

ENGAPI
CLIPOBJ *
APIENTRY
EngCreateClip(VOID)
{
    PW32K_CLIP Clip;
    RECTL Empty = {0, 0, 0, 0};

    Clip = ExAllocatePoolWithTag(PagedPool, sizeof(W32K_CLIP), W32K_TAG_ENGINE);
    if (Clip == NULL)
        return NULL;
    W32kEngInitClip(Clip, &Empty);
    Clip->ClipObj.iDComplexity = DC_TRIVIAL;
    Clip->Count = 0;
    return &Clip->ClipObj;
}

ENGAPI
VOID
APIENTRY
EngDeleteClip(
    _In_ _Post_ptr_invalid_ CLIPOBJ *ClipObj)
{
    PW32K_CLIP Clip;

    if (ClipObj == NULL)
        return;
    Clip = W32K_CLIP_OF(ClipObj);
    if (Clip->Rects != Clip->Inline && Clip->Rects != NULL)
        ExFreePoolWithTag(Clip->Rects, W32K_TAG_ENGINE);
    ExFreePoolWithTag(Clip, W32K_TAG_ENGINE);
}

static
ULONG
W32kClipBandEnd(
    _In_ const W32K_CLIP *Clip,
    _In_ ULONG Start)
{
    ULONG End = Start + 1;

    while (End < Clip->Count && Clip->Rects[End].top == Clip->Rects[Start].top)
        End++;
    return End;
}

static
ULONG
W32kClipBandStart(
    _In_ const W32K_CLIP *Clip,
    _In_ ULONG Last)
{
    ULONG Start = Last;

    while (Start > 0 && Clip->Rects[Start - 1].top == Clip->Rects[Last].top)
        Start--;
    return Start;
}

static
ULONG
W32kClipPhysicalIndex(
    _In_ const W32K_CLIP *Clip,
    _In_ ULONG Direction,
    _In_ ULONG Logical)
{
    ULONG Start, End, Remaining = Logical;

    ASSERT(Logical < Clip->Count);
    switch (Direction)
    {
        case CD_LEFTUP:
            return Clip->Count - 1 - Logical;

        case CD_LEFTDOWN:
            for (Start = 0;; Start = End)
            {
                End = W32kClipBandEnd(Clip, Start);
                if (Remaining < End - Start)
                    return End - 1 - Remaining;
                Remaining -= End - Start;
            }

        case CD_RIGHTUP:
            for (End = Clip->Count;; End = Start)
            {
                Start = W32kClipBandStart(Clip, End - 1);
                if (Remaining < End - Start)
                    return Start + Remaining;
                Remaining -= End - Start;
            }

        default:
            return Logical;
    }
}

ENGAPI
ULONG
APIENTRY
CLIPOBJ_cEnumStart(
    _Inout_ CLIPOBJ *ClipObj,
    _In_ BOOL All,
    _In_ ULONG Type,
    _In_ ULONG Direction,
    _In_ ULONG Limit)
{
    PW32K_CLIP Clip;

    UNREFERENCED_PARAMETER(All);
    UNREFERENCED_PARAMETER(Limit);

    if (ClipObj == NULL)
        return 0;
    Clip = W32K_CLIP_OF(ClipObj);
    Clip->Next = 0;
    Clip->Direction = Direction;
    if (Type != CT_RECTANGLES)
    {
        /* TODO: enumeration as trapezoids (CT_TRAPEZOIDS) */
        Clip->Next = Clip->Count;
        return 0;
    }
    if (ClipObj->iDComplexity == DC_TRIVIAL)
        return 0xFFFFFFFF;
    return Clip->Count;
}

ENGAPI
BOOL
APIENTRY
CLIPOBJ_bEnum(
    _Inout_ CLIPOBJ *ClipObj,
    _In_ ULONG Size,
    _Out_writes_bytes_(Size) ULONG *Buffer)
{
    PW32K_CLIP Clip;
    ENUMRECTS *Rects = (ENUMRECTS *)Buffer;
    ULONG Capacity, Count = 0;

    if (ClipObj == NULL || Buffer == NULL || Size < sizeof(ENUMRECTS))
        return FALSE;
    Clip = W32K_CLIP_OF(ClipObj);
    Capacity = (Size - FIELD_OFFSET(ENUMRECTS, arcl)) / sizeof(RECTL);

    if (ClipObj->iDComplexity == DC_TRIVIAL)
    {
        Rects->c = 0;
        return FALSE;
    }

    while (Count < Capacity && Clip->Next < Clip->Count)
    {
        Rects->arcl[Count++] = Clip->Rects[W32kClipPhysicalIndex(Clip, Clip->Direction, Clip->Next)];
        Clip->Next++;
    }
    Rects->c = Count;
    return Clip->Next < Clip->Count;
}

BOOLEAN
NTAPI
W32kEngClipNext(
    _In_opt_ CLIPOBJ *ClipObj,
    _In_ const RECTL *Bounds,
    _In_ ULONG Direction,
    _Inout_ PULONG State,
    _Out_ PRECTL Rect)
{
    PW32K_CLIP Clip;

    if (ClipObj == NULL || ClipObj->iDComplexity == DC_TRIVIAL)
    {
        if ((*State)++ != 0)
            return FALSE;
        return W32kEngIntersectRect(Rect, Bounds, Bounds);
    }

    if (ClipObj->iDComplexity == DC_RECT)
    {
        if ((*State)++ != 0)
            return FALSE;
        return W32kEngIntersectRect(Rect, Bounds, &ClipObj->rclBounds);
    }

    Clip = W32K_CLIP_OF(ClipObj);
    while (*State < Clip->Count)
    {
        if (W32kEngIntersectRect(Rect, Bounds, &Clip->Rects[W32kClipPhysicalIndex(Clip, Direction, (*State)++)]))
            return TRUE;
    }
    return FALSE;
}

BOOLEAN
NTAPI
W32kEngClipContains(
    _In_opt_ CLIPOBJ *ClipObj,
    _In_ LONG X,
    _In_ LONG Y)
{
    PW32K_CLIP Clip;
    ULONG Index;

    if (ClipObj == NULL || ClipObj->iDComplexity == DC_TRIVIAL)
        return TRUE;
    if (X < ClipObj->rclBounds.left || X >= ClipObj->rclBounds.right || Y < ClipObj->rclBounds.top ||
        Y >= ClipObj->rclBounds.bottom)
        return FALSE;
    if (ClipObj->iDComplexity == DC_RECT)
        return TRUE;

    Clip = W32K_CLIP_OF(ClipObj);
    for (Index = 0; Index < Clip->Count; Index++)
    {
        const RECTL *Rect = &Clip->Rects[Index];

        if (Y < Rect->top)
            break;
        if (X >= Rect->left && X < Rect->right && Y < Rect->bottom)
            return TRUE;
    }
    return FALSE;
}

ENGAPI
PATHOBJ *
APIENTRY
CLIPOBJ_ppoGetPath(
    _In_ CLIPOBJ *ClipObj)
{
    UNREFERENCED_PARAMETER(ClipObj);
    /* TODO: the outline of a clip region as a path */
    return NULL;
}
