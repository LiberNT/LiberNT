/*
 * PROJECT:     LiberNT Cache Manager
 * FILE:        ntoskrnl/cc/engine/cachemap.c
 * PURPOSE:     Shared cache map management
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "../include/ccengine.h"

VOID
CcMapInitialize(
    _Out_ PCC_MAP Map,
    _In_ PCC_CACHE Cache,
    _In_ PCC_BACKING_OPS Ops,
    _In_ PVOID Context,
    _In_ ULONG64 SectionSize,
    _In_ ULONG64 FileSize,
    _In_ ULONG64 ValidDataLength)
{
    RtlZeroMemory(Map, sizeof(*Map));
    Map->NodeByteSize = sizeof(*Map);
    Map->Cache = Cache;
    Map->Ops = *Ops;
    Map->Context = Context;
    Map->SectionSize = SectionSize;
    Map->FileSize = FileSize;
    Map->ValidDataLength = ValidDataLength;
    CC_LOCK_INIT(&Map->IndexLock);
    CC_LOCK_INIT(&Map->BcbLock);
    InitializeListHead(&Map->BcbList);
    InitializeListHead(&Map->DirtyLink);
    if (!CC_RESOURCE_INIT(&Map->FlushResource))
        CC_ASSERT(FALSE);
}

VOID
CcMapSetSizes(
    _Inout_ PCC_MAP Map,
    _In_ ULONG64 SectionSize,
    _In_ ULONG64 FileSize,
    _In_ ULONG64 ValidDataLength)
{
    KIRQL OldIrql;

    CC_LOCK_ACQUIRE(&Map->IndexLock, &OldIrql);
    CC_ATOMIC_WRITE64(&Map->SectionSize, SectionSize);
    Map->FileSize = FileSize;
    Map->ValidDataLength = ValidDataLength;
    CC_LOCK_RELEASE(&Map->IndexLock, OldIrql);
}

BOOLEAN
CcMapUninitialize(
    _Inout_ PCC_MAP Map)
{
    ULONG i;
    KIRQL OldIrql;
    BOOLEAN Detached;
    BOOLEAN Busy;

    if (CcBcbRangeBusy(Map, 0, (ULONG64)-1) || CcMapViewsBusy(Map))
        return FALSE;

    CcBcbDiscard(Map);
    CC_ASSERT(IsListEmpty(&Map->BcbList));

    Detached = CcMapDetachViews(Map, 0, (ULONG64)-1);
    CC_ASSERT(Detached);
    if (!Detached)
        return FALSE;

    CC_LOCK_ACQUIRE(&Map->IndexLock, &OldIrql);
    Busy = (Map->ReclaimsInProgress != 0);
    CC_LOCK_RELEASE(&Map->IndexLock, OldIrql);
    CC_ASSERT(!Busy);
    if (Busy)
        return FALSE;

    CcDirtyDiscard(Map, 0, (ULONG64)-1);

    for (i = 0; i < CC_PINNED_BCB_HASH_SIZE; i++)
        CC_ASSERT(!IsListEmpty(&Map->BcbList) || Map->PinnedBcbHash[i] == NULL);

    for (i = 0; i < Map->LeafCount; i++)
    {
        if (Map->Leaf[i] != NULL)
            CC_FREE(Map->Leaf[i]);
    }

    if (Map->Leaf != NULL)
        CC_FREE(Map->Leaf);

    Map->Leaf = NULL;
    CC_ATOMIC_WRITE32(&Map->LeafCount, 0);
    CC_RESOURCE_DELETE(&Map->FlushResource);
    return TRUE;
}
