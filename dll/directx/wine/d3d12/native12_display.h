/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Primary heap requests and the driver's allocation response
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once
#include <assert.h>

static inline D3D12_HEAP_FLAGS Native12FlipHeap(BOOL Display)
{
    D3D12_HEAP_FLAGS Flags = D3D12_HEAP_FLAG_SHARED;
    if (Display) Flags |= D3D12_HEAP_FLAG_ALLOW_DISPLAY;
    return Flags;
}

static inline D3D12DDI_HEAP_FLAGS Native12HeapFlags(D3D12DDI_HEAP_FLAGS Base, D3D12_HEAP_FLAGS Flags)
{
    return (D3D12DDI_HEAP_FLAGS)(Base | ((Flags & D3D12_HEAP_FLAG_ALLOW_DISPLAY) ? D3D12DDI_HEAP_FLAG_PRIMARY : 0));
}

static inline D3D12DDI_RESOURCE_OPTIMIZATION_FLAGS Native12Optimization(UINT Base, D3D12_HEAP_FLAGS Flags)
{
    if (Flags & D3D12_HEAP_FLAG_ALLOW_DISPLAY) Base |= D3D12DDI_RESOURCE_OPTIMIZATION_FLAG_PRIMARY;
    return (D3D12DDI_RESOURCE_OPTIMIZATION_FLAGS)Base;
}

static inline BOOL Native12PrimaryAllocation(UINT Count, BOOL Primary, UINT Source)
{
    return Count == 1 && Primary && Source == 0;
}

typedef struct _NATIVE12_DISPLAY_REQUEST
{
    struct _NATIVE12_DISPLAY_REQUEST *Next;
    HANDLE Identity;
    BOOL Received;
    D3DKMT_HANDLE Primary;
} NATIVE12_DISPLAY_REQUEST;

typedef struct _NATIVE12_DISPLAY_LIST
{
    SRWLOCK Lock;
    NATIVE12_DISPLAY_REQUEST *Head;
} NATIVE12_DISPLAY_LIST;

static inline void Native12BeginDisplay(NATIVE12_DISPLAY_LIST *List, NATIVE12_DISPLAY_REQUEST *Request, HANDLE Identity)
{
    assert(Identity != NULL);
    Request->Identity = Identity;
    Request->Received = FALSE;
    Request->Primary = 0;
    AcquireSRWLockExclusive(&List->Lock);
    Request->Next = List->Head;
    List->Head = Request;
    ReleaseSRWLockExclusive(&List->Lock);
}

static inline void Native12RecordDisplay(NATIVE12_DISPLAY_LIST *List, HANDLE Identity, UINT Count,
                                          const D3DDDI_ALLOCATIONINFO2 *Info)
{
    NATIVE12_DISPLAY_REQUEST *Request;
    assert(Count != 0);
    assert(Info != NULL);
    AcquireSRWLockExclusive(&List->Lock);
    for (Request = List->Head; Request; Request = Request->Next)
    {
        if (Request->Identity != Identity) continue;
        Request->Primary = !Request->Received && !Info->Flags.Stereo &&
                           Native12PrimaryAllocation(Count, Info->Flags.Primary, Info->VidPnSourceId) ? Info->hAllocation : 0;
        Request->Received = TRUE;
        break;
    }
    ReleaseSRWLockExclusive(&List->Lock);
}

static inline D3DKMT_HANDLE Native12EndDisplay(NATIVE12_DISPLAY_LIST *List, NATIVE12_DISPLAY_REQUEST *Request)
{
    NATIVE12_DISPLAY_REQUEST **Link;
    AcquireSRWLockExclusive(&List->Lock);
    for (Link = &List->Head; *Link != Request; Link = &(*Link)->Next)
        assert(*Link != NULL);
    assert(!Request->Primary || Request->Received);
    *Link = Request->Next;
    ReleaseSRWLockExclusive(&List->Lock);
    return Request->Primary;
}
