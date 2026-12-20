/*
 * PROJECT:     LiberNT Cache Manager
 * FILE:        ntoskrnl/cc/engine/bcb.c
 * PURPOSE:     Cache buffer control block management
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "../include/ccengine.h"

#define CC_BCB_UNMARKED_GENERATION ((ULONG64)-1)

C_ASSERT((CC_PINNED_BCB_HASH_SIZE & (CC_PINNED_BCB_HASH_SIZE - 1)) == 0);

static
ULONG
CcBcbPinnedHashIndex(
    _In_ ULONG64 FileOffset,
    _In_ ULONG Length)
{
    ULONG64 Key = (FileOffset ^ ((ULONG64)Length << 44)) * 0x9E3779B97F4A7C15ULL;

    return (ULONG)(Key >> 32) & (CC_PINNED_BCB_HASH_SIZE - 1);
}

static
PCC_BCB
CcBcbPinnedHashFind(
    _In_ PCC_MAP Map,
    _In_ ULONG64 FileOffset,
    _In_ ULONG Length)
{
    PCC_BCB Bcb;

    for (Bcb = Map->PinnedBcbHash[CcBcbPinnedHashIndex(FileOffset, Length)]; Bcb != NULL; Bcb = Bcb->PinnedHashNext)
    {
        CC_ASSERT(Bcb->Map == Map && Bcb->Pinned);
        if (Bcb->View == NULL && Bcb->OwnBase == NULL)
            continue;
        if (Bcb->FileOffset == FileOffset && Bcb->Length == Length)
            return Bcb;
    }

    return NULL;
}

static
VOID
CcBcbPinnedHashInsert(
    _Inout_ PCC_MAP Map,
    _Inout_ PCC_BCB Bcb)
{
    PCC_BCB *Head = &Map->PinnedBcbHash[CcBcbPinnedHashIndex(Bcb->FileOffset, Bcb->Length)];

    CC_ASSERT(Bcb->Pinned && Bcb->PinnedHashNext == NULL);
    CC_ASSERT(CcBcbPinnedHashFind(Map, Bcb->FileOffset, Bcb->Length) == NULL);
    Bcb->PinnedHashNext = *Head;
    *Head = Bcb;
}

static
VOID
CcBcbUnlink(
    _Inout_ PCC_MAP Map,
    _Inout_ PCC_BCB Bcb)
{
    PCC_BCB *Link;

    CC_ASSERT(Bcb->Map == Map);
    RemoveEntryList(&Bcb->Link);
    if (!Bcb->Pinned)
        return;

    for (Link = &Map->PinnedBcbHash[CcBcbPinnedHashIndex(Bcb->FileOffset, Bcb->Length)]; *Link != Bcb;
         Link = &(*Link)->PinnedHashNext)
    {
        CC_ASSERT(*Link != NULL);
    }

    *Link = Bcb->PinnedHashNext;
    Bcb->PinnedHashNext = NULL;
}

static
PCC_BCB
CcBcbFindInList(
    _In_ PCC_MAP Map,
    _In_ ULONG64 FileOffset,
    _In_ ULONG Length,
    _In_ BOOLEAN Pinned)
{
    PLIST_ENTRY Entry;

    for (Entry = Map->BcbList.Flink; Entry != &Map->BcbList; Entry = Entry->Flink)
    {
        PCC_BCB Bcb = CONTAINING_RECORD(Entry, CC_BCB, Link);

        CC_ASSERT(Bcb->Map == Map);
        CC_ASSERT(Bcb->Length != 0 && Bcb->BeyondLastByte > Bcb->FileOffset);
        CC_ASSERT(Bcb->BeyondLastByte - Bcb->FileOffset == Bcb->Length);
        CC_ASSERT(Bcb->ReferenceCount >= 0);
        CC_ASSERT(Bcb->ReferenceCount != 0 || Bcb->Dirty);
        CC_ASSERT(Bcb->PinCount <= (ULONG)Bcb->ReferenceCount);
        CC_ASSERT(Bcb->PinCount == 0 || Bcb->Pinned);
        CC_ASSERT(Bcb->Pinned || !Bcb->Dirty);
        if (Bcb->View == NULL && Bcb->OwnBase == NULL)
        {
            CC_ASSERT(Bcb->ReferenceCount == 0);
            CC_ASSERT(Bcb->PinCount == 0);
            CC_ASSERT(Bcb->Dirty);
            continue;
        }

        if (Bcb->Pinned != Pinned)
        {
            /* Mapped BCBs are kept ahead of every pinned one, so a mapped lookup ends at the first pinned BCB */
            if (!Pinned)
                break;
            continue;
        }

        if (Bcb->FileOffset <= FileOffset && Bcb->BeyondLastByte >= FileOffset + Length)
            return Bcb;
    }

    return NULL;
}

/* Whether a pinned BCB shares any byte with the range */
static
BOOLEAN
CcBcbPinnedOverlaps(
    _In_ PCC_MAP Map,
    _In_ ULONG64 FileOffset,
    _In_ ULONG Length)
{
    PLIST_ENTRY Entry;

    CC_ASSERT(Length != 0 && FileOffset + Length > FileOffset);

    for (Entry = Map->BcbList.Blink; Entry != &Map->BcbList; Entry = Entry->Blink)
    {
        PCC_BCB Bcb = CONTAINING_RECORD(Entry, CC_BCB, Link);

        CC_ASSERT(Bcb->Map == Map);
        CC_ASSERT(Bcb->BeyondLastByte - Bcb->FileOffset == Bcb->Length);

        /* Pinned BCBs follow every mapped one, so the walk from the tail ends at the first mapped BCB */
        if (!Bcb->Pinned)
            break;

        if (Bcb->FileOffset < FileOffset + Length && Bcb->BeyondLastByte > FileOffset)
            return TRUE;
    }

    return FALSE;
}

static
PCC_BCB
CcBcbFind(
    _In_ PCC_MAP Map,
    _In_ ULONG64 FileOffset,
    _In_ ULONG Length,
    _In_ BOOLEAN Pinned)
{
    PCC_BCB Bcb;

    if (Pinned)
    {
        /* A pinned BCB is created only when no older pinned BCB contains its range, so an exact match is the first container in list order */
        Bcb = CcBcbPinnedHashFind(Map, FileOffset, Length);
        if (Bcb != NULL)
        {
            CC_ASSERT(Bcb == CcBcbFindInList(Map, FileOffset, Length, TRUE));
            return Bcb;
        }
    }

    return CcBcbFindInList(Map, FileOffset, Length, Pinned);
}

static
VOID
CcBcbDestroy(
    _Inout_ PCC_BCB Bcb)
{
    PCC_MAP Map = Bcb->Map;

    CC_ASSERT(Bcb->ReferenceCount == 0);
    CC_ASSERT(Bcb->PinCount == 0);
    CC_ASSERT(!Bcb->Dirty);
    CC_ASSERT(Bcb->OwnBase == NULL || Bcb->View == NULL);
    CC_ASSERT(Bcb->OwnBase != NULL || Bcb->View != NULL || Bcb->BaseAddress == NULL);

    if (Bcb->OwnBase != NULL)
        Map->Ops.UnmapView(Map->Context, Bcb->OwnBase);
    else if (Bcb->View != NULL)
        CcViewDereference(Bcb->View);

    if (Map->Cache->BcbDeleting != NULL)
        Map->Cache->BcbDeleting(Bcb);

    CC_FREE(Bcb);
}

NTSTATUS
CcBcbAcquire(
    _Inout_ PCC_MAP Map,
    _In_ ULONG64 FileOffset,
    _In_ ULONG Length,
    _In_ BOOLEAN Pinned,
    _In_ BOOLEAN OnlyExisting,
    _Out_ PCC_BCB *OutBcb,
    _Out_ PBOOLEAN Created)
{
    PCC_CACHE Cache = Map->Cache;
    ULONG Bytes = (Cache->BcbBytes > sizeof(CC_BCB)) ? Cache->BcbBytes : sizeof(CC_BCB);
    CC_VIEW_RANGE Range;
    PCC_BCB Existing;
    PCC_BCB Bcb;
    NTSTATUS Status;
    KIRQL OldIrql;

    *OutBcb = NULL;
    *Created = FALSE;

    if (Length == 0 || FileOffset + Length < FileOffset)
        return STATUS_INVALID_PARAMETER;

    CC_LOCK_ACQUIRE(&Map->BcbLock, &OldIrql);
    Existing = CcBcbFind(Map, FileOffset, Length, Pinned);
    if (Existing != NULL)
    {
        CC_ASSERT(Existing->ReferenceCount < 0x7fffffffL);
        Existing->ReferenceCount++;
    }
    CC_LOCK_RELEASE(&Map->BcbLock, OldIrql);

    if (Existing != NULL)
    {
        *OutBcb = Existing;
        return STATUS_SUCCESS;
    }

    /* PIN_IF_BCB: a pinned BCB anywhere in the range, such as one entry of a metadata page, means the range has work */
    if (OnlyExisting)
    {
        BOOLEAN Overlaps = FALSE;

        if (Pinned)
        {
            CC_LOCK_ACQUIRE(&Map->BcbLock, &OldIrql);
            Overlaps = CcBcbPinnedOverlaps(Map, FileOffset, Length);
            CC_LOCK_RELEASE(&Map->BcbLock, OldIrql);
        }
        if (!Overlaps)
            return STATUS_CANT_WAIT;
    }

    Bcb = CC_ALLOCATE(Bytes);
    if (Bcb == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(Bcb, Bytes);
    Bcb->Map = Map;
    Bcb->FileOffset = FileOffset;
    Bcb->Length = Length;
    Bcb->BeyondLastByte = FileOffset + Length;
    Bcb->Pinned = Pinned;
    Bcb->ReferenceCount = 1;

    if (Bcb->BeyondLastByte > (ULONG64)CC_ATOMIC_READ64(&Map->SectionSize) && Map->Ops.Extend != NULL)
    {
        Status = Map->Ops.Extend(Map->Context, Bcb->BeyondLastByte);
        if (!NT_SUCCESS(Status))
        {
            CC_FREE(Bcb);
            return Status;
        }

        CC_LOCK_ACQUIRE(&Map->IndexLock, &OldIrql);
        if (Bcb->BeyondLastByte > Map->SectionSize)
            CC_ATOMIC_WRITE64(&Map->SectionSize, Bcb->BeyondLastByte);
        CC_LOCK_RELEASE(&Map->IndexLock, OldIrql);
    }

    if ((FileOffset >> CC_VIEW_SHIFT) == ((FileOffset + Length - 1) >> CC_VIEW_SHIFT))
    {
        Status = CcViewAcquire(Map, FileOffset, Length, &Range);
        if (NT_SUCCESS(Status))
        {
            Bcb->View = Range.View;
            Bcb->BaseAddress = Range.Address;
        }
    }
    else
    {
        Bcb->OwnOffset = FileOffset & ~((ULONG64)CC_BCB_ALIGNMENT - 1);
        Status = Map->Ops.MapView(Map->Context, Bcb->OwnOffset,
                                  (SIZE_T)(FileOffset + Length - Bcb->OwnOffset), &Bcb->OwnBase);
        if (NT_SUCCESS(Status))
            Bcb->BaseAddress = (PUCHAR)Bcb->OwnBase + (SIZE_T)(FileOffset - Bcb->OwnOffset);
    }

    if (!NT_SUCCESS(Status))
    {
        CC_FREE(Bcb);
        return Status;
    }

    if (Cache->BcbCreated != NULL)
        Cache->BcbCreated(Bcb);

    CC_LOCK_ACQUIRE(&Map->BcbLock, &OldIrql);
    Existing = CcBcbFind(Map, FileOffset, Length, Pinned);
    if (Existing != NULL)
    {
        CC_ASSERT(Existing->ReferenceCount < 0x7fffffffL);
        Existing->ReferenceCount++;
    }
    else if (Pinned)
    {
        InsertTailList(&Map->BcbList, &Bcb->Link);
        CcBcbPinnedHashInsert(Map, Bcb);
    }
    else
        InsertHeadList(&Map->BcbList, &Bcb->Link);
    CC_LOCK_RELEASE(&Map->BcbLock, OldIrql);

    if (Existing != NULL)
    {
        Bcb->ReferenceCount = 0;
        CcBcbDestroy(Bcb);
        *OutBcb = Existing;
        return STATUS_SUCCESS;
    }

    *OutBcb = Bcb;
    *Created = TRUE;
    return STATUS_SUCCESS;
}

PVOID
CcBcbAddress(
    _In_ PCC_BCB Bcb,
    _In_ ULONG64 FileOffset)
{
    CC_ASSERT(FileOffset >= Bcb->FileOffset && FileOffset < Bcb->BeyondLastByte);
    return (PUCHAR)Bcb->BaseAddress + (SIZE_T)(FileOffset - Bcb->FileOffset);
}

VOID
CcBcbReference(
    _Inout_ PCC_BCB Bcb)
{
    KIRQL OldIrql;

    CC_LOCK_ACQUIRE(&Bcb->Map->BcbLock, &OldIrql);
    CC_ASSERT(Bcb->ReferenceCount > 0 && Bcb->ReferenceCount < 0x7fffffffL);
    CC_ASSERT(Bcb->PinCount <= (ULONG)Bcb->ReferenceCount);
    Bcb->ReferenceCount++;
    CC_LOCK_RELEASE(&Bcb->Map->BcbLock, OldIrql);
}

VOID
CcBcbDereference(
    _Inout_ PCC_BCB Bcb)
{
    PCC_MAP Map = Bcb->Map;
    BOOLEAN Destroy = FALSE;
    KIRQL OldIrql;

    CC_LOCK_ACQUIRE(&Map->BcbLock, &OldIrql);
    CC_ASSERT(Bcb->ReferenceCount > 0);
    Bcb->ReferenceCount--;
    CC_ASSERT(Bcb->PinCount <= (ULONG)Bcb->ReferenceCount);
    if (Bcb->ReferenceCount == 0 && !Bcb->Dirty)
    {
        CcBcbUnlink(Map, Bcb);
        Destroy = TRUE;
    }
    CC_LOCK_RELEASE(&Map->BcbLock, OldIrql);

    if (Destroy)
        CcBcbDestroy(Bcb);
}

BOOLEAN
CcBcbTryPin(
    _Inout_ PCC_BCB Bcb)
{
    KIRQL OldIrql;

    CC_LOCK_ACQUIRE(&Bcb->Map->BcbLock, &OldIrql);
    CC_ASSERT(Bcb->Pinned);
    CC_ASSERT(Bcb->ReferenceCount > 0);
    CC_ASSERT(Bcb->PinCount < (ULONG)Bcb->ReferenceCount);
    if (Bcb->FileOffset < Bcb->Map->WriteEnd && Bcb->BeyondLastByte > Bcb->Map->WriteStart &&
        Bcb->Map->WriteOwner != CC_CURRENT_THREAD())
    {
        CC_LOCK_RELEASE(&Bcb->Map->BcbLock, OldIrql);
        return FALSE;
    }
    Bcb->PinCount++;
    CC_LOCK_RELEASE(&Bcb->Map->BcbLock, OldIrql);
    return TRUE;
}

BOOLEAN
CcBcbPin(
    _Inout_ PCC_BCB Bcb)
{
    BOOLEAN Pinned;

    if (CcBcbTryPin(Bcb))
        return TRUE;

    CC_RESOURCE_ACQUIRE_SHARED(&Bcb->Map->FlushResource);
    Pinned = CcBcbTryPin(Bcb);
    CC_RESOURCE_RELEASE(&Bcb->Map->FlushResource);
    return Pinned;
}

VOID
CcBcbUnpin(
    _Inout_ PCC_BCB Bcb)
{
    KIRQL OldIrql;

    CC_LOCK_ACQUIRE(&Bcb->Map->BcbLock, &OldIrql);
    CC_ASSERT(Bcb->Pinned && Bcb->PinCount > 0);
    CC_ASSERT(Bcb->ReferenceCount > 0 && Bcb->PinCount <= (ULONG)Bcb->ReferenceCount);
    Bcb->PinCount--;
    CC_LOCK_RELEASE(&Bcb->Map->BcbLock, OldIrql);
}

NTSTATUS
CcBcbMakeResident(
    _Inout_ PCC_BCB Bcb,
    _In_ BOOLEAN SkipRead)
{
    PCC_MAP Map = Bcb->Map;
    ULONG64 Offset = Bcb->FileOffset;
    ULONG Remaining = Bcb->Length;

    if (SkipRead)
        return STATUS_SUCCESS;

    while (Remaining != 0)
    {
        ULONG Chunk = CC_VIEW_SIZE - (ULONG)(Offset & CC_VIEW_MASK);
        NTSTATUS Status;

        if (Chunk > Remaining)
            Chunk = Remaining;

        if (!Map->Ops.IsResident(Map->Context, Offset, Chunk))
        {
            Status = Map->Ops.MakeResident(Map->Context, Offset, Chunk, ~0ULL);
            if (!NT_SUCCESS(Status))
                return Status;
        }

        Offset += Chunk;
        Remaining -= Chunk;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
CcBcbSetDirty(
    _Inout_ PCC_BCB Bcb,
    _In_ ULONG64 Lsn)
{
    PCC_MAP Map = Bcb->Map;
    NTSTATUS Status;
    LONG64 Before = 0;
    LONG64 Added = 0;
    KIRQL OldIrql;

    Status = CcDirtyMarkPrepare(Map, Bcb->FileOffset, Bcb->Length);

    CC_LOCK_ACQUIRE(&Map->BcbLock, &OldIrql);
    CC_ASSERT(Bcb->ReferenceCount > 0);
    CC_ASSERT(Bcb->PinCount <= (ULONG)Bcb->ReferenceCount);
    CC_ASSERT(Map->BcbGeneration < CC_BCB_UNMARKED_GENERATION - 1);
    Bcb->Dirty = TRUE;
    Bcb->DirtyGeneration = NT_SUCCESS(Status) ? ++Map->BcbGeneration : CC_BCB_UNMARKED_GENERATION;
    if (Lsn != 0)
    {
        if (Bcb->OldestLsn == 0 || Lsn < Bcb->OldestLsn)
            Bcb->OldestLsn = Lsn;
        if (Lsn > Bcb->NewestLsn)
            Bcb->NewestLsn = Lsn;
    }
    if (NT_SUCCESS(Status))
        Added = CcDirtyMarkBits(Map, Bcb->FileOffset, Bcb->Length, &Before);
    CC_LOCK_RELEASE(&Map->BcbLock, OldIrql);

    CcDirtyPublish(Map, Before, Added);
    return Status;
}

ULONG64
CcBcbBeginFlush(
    _Inout_ PCC_MAP Map)
{
    ULONG64 Generation;
    KIRQL OldIrql;

    CC_LOCK_ACQUIRE(&Map->BcbLock, &OldIrql);
    Generation = Map->BcbGeneration;
    if (CC_ATOMIC_READ64(&Map->DirtyPages) != 0)
    {
        PLIST_ENTRY Entry;

        for (Entry = Map->BcbList.Flink; Entry != &Map->BcbList; Entry = Entry->Flink)
        {
            PCC_BCB Bcb = CONTAINING_RECORD(Entry, CC_BCB, Link);

            if (Bcb->DirtyGeneration != CC_BCB_UNMARKED_GENERATION)
                continue;
            CC_ASSERT(Bcb->Dirty && Bcb->Map == Map);
            if (CcDirtyRangeMarked(Map, Bcb->FileOffset, Bcb->BeyondLastByte))
                Bcb->DirtyGeneration = Generation;
        }
    }
    CC_LOCK_RELEASE(&Map->BcbLock, OldIrql);
    return Generation;
}

BOOLEAN
CcBcbCompleteFlush(
    _Inout_ PCC_MAP Map,
    _In_ ULONG64 Start,
    _In_ ULONG64 End,
    _In_ ULONG64 Generation)
{
    LIST_ENTRY Retired;
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;
    BOOLEAN StillDirty = FALSE;
    KIRQL OldIrql;

    CC_ASSERT(CC_ATOMIC_READ32(&Map->FlushesInProgress) == 0);
    InitializeListHead(&Retired);
    CC_LOCK_ACQUIRE(&Map->BcbLock, &OldIrql);

    for (Entry = Map->BcbList.Flink; Entry != &Map->BcbList; Entry = Next)
    {
        PCC_BCB Bcb = CONTAINING_RECORD(Entry, CC_BCB, Link);

        Next = Entry->Flink;
        CC_ASSERT(Bcb->Map == Map && Bcb->ReferenceCount >= 0);
        CC_ASSERT(Bcb->ReferenceCount != 0 || Bcb->Dirty);
        CC_ASSERT(Bcb->PinCount <= (ULONG)Bcb->ReferenceCount);
        CC_ASSERT(Bcb->PinCount == 0 || Bcb->Pinned);
        if (Bcb->FileOffset < Start || Bcb->FileOffset + Bcb->Length > End)
            continue;

        if (Bcb->Dirty && Bcb->PinCount == 0 && Bcb->DirtyGeneration <= Generation &&
            !CcDirtyQuery(Map, Bcb->FileOffset, Bcb->Length))
        {
            Bcb->Dirty = FALSE;
            Bcb->OldestLsn = 0;
            Bcb->NewestLsn = 0;

            if (Bcb->ReferenceCount == 0)
            {
                CcBcbUnlink(Map, Bcb);
                InsertTailList(&Retired, Entry);
            }
        }

        StillDirty |= Bcb->Dirty;
    }

    CC_LOCK_RELEASE(&Map->BcbLock, OldIrql);

    while (!IsListEmpty(&Retired))
    {
        Entry = Retired.Flink;
        RemoveEntryList(Entry);
        CcBcbDestroy(CONTAINING_RECORD(Entry, CC_BCB, Link));
    }

    return StillDirty;
}

BOOLEAN
CcBcbTruncateDetach(
    _Inout_ PCC_MAP Map,
    _In_ ULONG64 ViewStart,
    _In_ ULONG64 Boundary)
{
    PLIST_ENTRY Entry;
    BOOLEAN Busy = FALSE;
    BOOLEAN Detached;
    KIRQL OldIrql;

    CC_ASSERT(ViewStart <= Boundary);
    CC_ASSERT((Boundary & (PAGE_SIZE - 1)) == 0);
    CC_ASSERT((ViewStart & CC_VIEW_MASK) == 0);

    do
    {
        PCC_VIEW View = NULL;
        PVOID OwnBase = NULL;

        Detached = FALSE;
        CC_LOCK_ACQUIRE(&Map->BcbLock, &OldIrql);

        for (Entry = Map->BcbList.Flink; Entry != &Map->BcbList; Entry = Entry->Flink)
        {
            PCC_BCB Bcb = CONTAINING_RECORD(Entry, CC_BCB, Link);

            CC_ASSERT(Bcb->Map == Map);
            CC_ASSERT(Bcb->ReferenceCount >= 0);
            CC_ASSERT(Bcb->ReferenceCount != 0 || Bcb->Dirty);
            CC_ASSERT(Bcb->PinCount <= (ULONG)Bcb->ReferenceCount);
            if (Bcb->BeyondLastByte <= ViewStart)
                continue;

            if (Bcb->ReferenceCount != 0 || Bcb->PinCount != 0 || Bcb->FileOffset < Boundary)
            {
                Busy = TRUE;
                break;
            }

            if (Bcb->View == NULL && Bcb->OwnBase == NULL)
                continue;

            CC_ASSERT(Bcb->ReferenceCount == 0);
            CC_ASSERT(Bcb->PinCount == 0);
            CC_ASSERT(Bcb->Dirty);
            CC_ASSERT((Bcb->View != NULL) != (Bcb->OwnBase != NULL));
            View = Bcb->View;
            OwnBase = Bcb->OwnBase;
            Bcb->View = NULL;
            Bcb->OwnBase = NULL;
            Bcb->BaseAddress = NULL;
            Detached = TRUE;
            break;
        }

        CC_LOCK_RELEASE(&Map->BcbLock, OldIrql);

        if (View != NULL)
            CcViewDereference(View);
        if (OwnBase != NULL)
            Map->Ops.UnmapView(Map->Context, OwnBase);
    } while (!Busy && Detached);

    return !Busy;
}

VOID
CcBcbRetireWritten(
    _Inout_ PCC_MAP Map,
    _In_ ULONG64 Generation)
{
    LIST_ENTRY Retired;
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;
    KIRQL OldIrql;

    CC_ASSERT(CC_ATOMIC_READ32(&Map->FlushesInProgress) == 0);
    InitializeListHead(&Retired);
    CC_LOCK_ACQUIRE(&Map->BcbLock, &OldIrql);

    for (Entry = Map->BcbList.Flink; Entry != &Map->BcbList; Entry = Next)
    {
        PCC_BCB Bcb = CONTAINING_RECORD(Entry, CC_BCB, Link);

        Next = Entry->Flink;
        CC_ASSERT(Bcb->Map == Map && Bcb->ReferenceCount >= 0);
        CC_ASSERT(Bcb->ReferenceCount != 0 || Bcb->Dirty);
        CC_ASSERT(Bcb->PinCount <= (ULONG)Bcb->ReferenceCount);
        if (!Bcb->Dirty || Bcb->PinCount != 0 || Bcb->DirtyGeneration > Generation)
            continue;

        if (CcDirtyQuery(Map, Bcb->FileOffset, Bcb->Length))
            continue;

        CC_ASSERT(Bcb->Pinned);
        Bcb->Dirty = FALSE;
        Bcb->OldestLsn = 0;
        Bcb->NewestLsn = 0;

        if (Bcb->ReferenceCount == 0)
        {
            CcBcbUnlink(Map, Bcb);
            InsertTailList(&Retired, Entry);
        }
    }

    CC_LOCK_RELEASE(&Map->BcbLock, OldIrql);

    while (!IsListEmpty(&Retired))
    {
        Entry = Retired.Flink;
        RemoveEntryList(Entry);
        CcBcbDestroy(CONTAINING_RECORD(Entry, CC_BCB, Link));
    }
}

VOID
CcBcbFailFlush(
    _Inout_ PCC_MAP Map,
    _In_ ULONG64 Start,
    _In_ ULONG64 End,
    _In_ ULONG64 Generation,
    _In_ ULONG64 LoggedLsn)
{
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    CC_LOCK_ACQUIRE(&Map->BcbLock, &OldIrql);

    for (Entry = Map->BcbList.Flink; Entry != &Map->BcbList; Entry = Entry->Flink)
    {
        PCC_BCB Bcb = CONTAINING_RECORD(Entry, CC_BCB, Link);

        CC_ASSERT(Bcb->Map == Map && Bcb->ReferenceCount >= 0);
        CC_ASSERT(Bcb->ReferenceCount != 0 || Bcb->Dirty);
        CC_ASSERT(Bcb->OldestLsn <= Bcb->NewestLsn);
        if (Bcb->FileOffset < Start || Bcb->FileOffset + Bcb->Length > End)
            continue;

        if (Bcb->Dirty && Bcb->PinCount == 0 && Bcb->DirtyGeneration <= Generation &&
            Bcb->NewestLsn <= LoggedLsn)
        {
            Bcb->OldestLsn = 0;
            Bcb->NewestLsn = 0;
        }
    }

    CC_LOCK_RELEASE(&Map->BcbLock, OldIrql);
}

VOID
CcBcbDiscard(
    _Inout_ PCC_MAP Map)
{
    LIST_ENTRY Retired;
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;
    KIRQL OldIrql;

    CC_ASSERT(CC_ATOMIC_READ32(&Map->FlushesInProgress) == 0);
    InitializeListHead(&Retired);
    CC_LOCK_ACQUIRE(&Map->BcbLock, &OldIrql);

    for (Entry = Map->BcbList.Flink; Entry != &Map->BcbList; Entry = Next)
    {
        PCC_BCB Bcb = CONTAINING_RECORD(Entry, CC_BCB, Link);

        Next = Entry->Flink;
        CC_ASSERT(Bcb->Map == Map && Bcb->ReferenceCount >= 0);
        CC_ASSERT(Bcb->ReferenceCount != 0 || Bcb->Dirty);
        CC_ASSERT(Bcb->PinCount <= (ULONG)Bcb->ReferenceCount);
        if (Bcb->ReferenceCount != 0)
            continue;

        Bcb->Dirty = FALSE;
        Bcb->OldestLsn = 0;
        Bcb->NewestLsn = 0;
        CcBcbUnlink(Map, Bcb);
        InsertTailList(&Retired, Entry);
    }

    CC_LOCK_RELEASE(&Map->BcbLock, OldIrql);

    while (!IsListEmpty(&Retired))
    {
        Entry = Retired.Flink;
        RemoveEntryList(Entry);
        CcBcbDestroy(CONTAINING_RECORD(Entry, CC_BCB, Link));
    }
}

BOOLEAN
CcBcbRangeBusy(
    _Inout_ PCC_MAP Map,
    _In_ ULONG64 Start,
    _In_ ULONG64 End)
{
    BOOLEAN Busy = FALSE;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    CC_LOCK_ACQUIRE(&Map->BcbLock, &OldIrql);

    for (Entry = Map->BcbList.Flink; Entry != &Map->BcbList; Entry = Entry->Flink)
    {
        PCC_BCB Bcb = CONTAINING_RECORD(Entry, CC_BCB, Link);

        if (Bcb->FileOffset < End && Bcb->FileOffset + Bcb->Length > Start &&
            (Bcb->ReferenceCount != 0 || Bcb->PinCount != 0))
        {
            Busy = TRUE;
            break;
        }
    }

    CC_LOCK_RELEASE(&Map->BcbLock, OldIrql);
    return Busy;
}

NTSTATUS
CcBcbBeginWrite(
    _Inout_ PCC_MAP Map,
    _In_ ULONG64 Start,
    _Inout_ PULONG64 WriteEnd,
    _In_ PCC_FLUSH_LOG_ROUTINE LogRoutine,
    _In_opt_ PVOID LogContext,
    _Inout_ PULONG64 LoggedLsn,
    _In_ BOOLEAN Wait)
{
    ULONG64 End = *WriteEnd;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    CC_ASSERT(Start < End);
    for (;;)
    {
        ULONG64 Newest = *LoggedLsn;

        CC_LOCK_ACQUIRE(&Map->BcbLock, &OldIrql);
        CC_ASSERT(Map->WriteEnd == 0);
        for (Entry = Map->BcbList.Flink; Entry != &Map->BcbList; Entry = Entry->Flink)
        {
            PCC_BCB Bcb = CONTAINING_RECORD(Entry, CC_BCB, Link);

            CC_ASSERT(Bcb->Map == Map && Bcb->ReferenceCount >= 0);
            CC_ASSERT(Bcb->OldestLsn <= Bcb->NewestLsn);
            if (Bcb->FileOffset >= End || Bcb->BeyondLastByte <= Start)
                continue;
            if (Bcb->PinCount != 0)
            {
                ULONG64 First = Bcb->FileOffset & ~((ULONG64)PAGE_SIZE - 1);

                if (Wait)
                {
                    CC_LOCK_RELEASE(&Map->BcbLock, OldIrql);
                    return STATUS_CANT_WAIT;
                }
                if (First <= Start)
                {
                    ULONG64 Last = (Bcb->BeyondLastByte - 1) & ~((ULONG64)PAGE_SIZE - 1);

                    *WriteEnd = Last >= End ? End : Last + PAGE_SIZE;
                    CC_LOCK_RELEASE(&Map->BcbLock, OldIrql);
                    return STATUS_CANT_WAIT;
                }
                End = First;
                break;
            }
            if (Bcb->Dirty && Bcb->NewestLsn > Newest)
                Newest = Bcb->NewestLsn;
        }

        if (Entry != &Map->BcbList)
        {
            CC_LOCK_RELEASE(&Map->BcbLock, OldIrql);
            continue;
        }
        if (Newest == *LoggedLsn)
        {
            *WriteEnd = End;
            Map->WriteStart = Start;
            Map->WriteEnd = End;
            Map->WriteOwner = CC_CURRENT_THREAD();
            CC_LOCK_RELEASE(&Map->BcbLock, OldIrql);
            return STATUS_SUCCESS;
        }
        CC_LOCK_RELEASE(&Map->BcbLock, OldIrql);
        LogRoutine(LogContext, Newest);
        *LoggedLsn = Newest;
    }
}

VOID
CcBcbEndWrite(
    _Inout_ PCC_MAP Map)
{
    KIRQL OldIrql;

    CC_LOCK_ACQUIRE(&Map->BcbLock, &OldIrql);
    CC_ASSERT(Map->WriteStart < Map->WriteEnd && Map->WriteOwner == CC_CURRENT_THREAD());
    Map->WriteStart = 0;
    Map->WriteEnd = 0;
    Map->WriteOwner = NULL;
    CC_LOCK_RELEASE(&Map->BcbLock, OldIrql);
}

VOID
CcBcbWaitUnpinned(
    _Inout_ PCC_MAP Map,
    _In_ ULONG64 Start,
    _In_ ULONG64 End)
{
    for (;;)
    {
        BOOLEAN Pinned = FALSE;
        PLIST_ENTRY Entry;
        KIRQL OldIrql;

        CC_LOCK_ACQUIRE(&Map->BcbLock, &OldIrql);
        for (Entry = Map->BcbList.Flink; Entry != &Map->BcbList; Entry = Entry->Flink)
        {
            PCC_BCB Bcb = CONTAINING_RECORD(Entry, CC_BCB, Link);

            if (Bcb->FileOffset < End && Bcb->BeyondLastByte > Start && Bcb->PinCount != 0)
            {
                Pinned = TRUE;
                break;
            }
        }
        CC_LOCK_RELEASE(&Map->BcbLock, OldIrql);

        if (!Pinned)
            return;
        CC_WAIT_BRIEFLY();
    }
}

ULONG64
CcBcbEnumerateDirty(
    _Inout_ PCC_MAP Map,
    _In_ PCC_DIRTY_BCB_ROUTINE Routine,
    _In_opt_ PVOID Context)
{
    ULONG64 OldestOverall = 0;
    PCC_BCB Previous = NULL;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    CC_LOCK_ACQUIRE(&Map->BcbLock, &OldIrql);
    Entry = Map->BcbList.Flink;

    for (;;)
    {
        PCC_BCB Bcb = NULL;
        ULONG64 FileOffset;
        ULONG64 Oldest;
        ULONG64 Newest;
        ULONG Length;

        for (; Entry != &Map->BcbList; Entry = Entry->Flink)
        {
            PCC_BCB Candidate = CONTAINING_RECORD(Entry, CC_BCB, Link);

            CC_ASSERT(Candidate->Map == Map && Candidate->ReferenceCount >= 0);
            CC_ASSERT(Candidate->ReferenceCount != 0 || Candidate->Dirty);
            CC_ASSERT(Candidate->OldestLsn <= Candidate->NewestLsn);
            if (Candidate->Dirty)
            {
                Bcb = Candidate;
                break;
            }
        }

        if (Bcb == NULL)
            break;

        CC_ASSERT(Bcb->ReferenceCount < 0x7fffffffL);
        Bcb->ReferenceCount++;
        FileOffset = Bcb->FileOffset & ~((ULONG64)PAGE_SIZE - 1);
        CC_ASSERT(Bcb->FileOffset + Bcb->Length + PAGE_SIZE - 1 - FileOffset <= MAXULONG);
        Length = (ULONG)(((Bcb->FileOffset + Bcb->Length + PAGE_SIZE - 1) & ~((ULONG64)PAGE_SIZE - 1)) - FileOffset);
        Oldest = Bcb->OldestLsn;
        Newest = Bcb->NewestLsn;
        CC_LOCK_RELEASE(&Map->BcbLock, OldIrql);

        if (Previous != NULL)
            CcBcbDereference(Previous);
        Previous = Bcb;

        Routine(Context, FileOffset, Length, Oldest, Newest);
        if (Oldest != 0 && (OldestOverall == 0 || Oldest < OldestOverall))
            OldestOverall = Oldest;

        CC_LOCK_ACQUIRE(&Map->BcbLock, &OldIrql);
        CC_ASSERT(Bcb->ReferenceCount > 0);
        Entry = Bcb->Link.Flink;
    }

    CC_LOCK_RELEASE(&Map->BcbLock, OldIrql);

    if (Previous != NULL)
        CcBcbDereference(Previous);

    return OldestOverall;
}

BOOLEAN
CcBcbDirtyLsns(
    _Inout_ PCC_MAP Map,
    _Out_ PULONG64 OldestLsn,
    _Out_ PULONG64 NewestLsn,
    _Out_ PULONG DirtyBcbs)
{
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    *OldestLsn = 0;
    *NewestLsn = 0;
    *DirtyBcbs = 0;

    CC_LOCK_ACQUIRE(&Map->BcbLock, &OldIrql);

    for (Entry = Map->BcbList.Flink; Entry != &Map->BcbList; Entry = Entry->Flink)
    {
        PCC_BCB Bcb = CONTAINING_RECORD(Entry, CC_BCB, Link);

        if (!Bcb->Dirty)
            continue;

        (*DirtyBcbs)++;
        if (Bcb->OldestLsn != 0 && (*OldestLsn == 0 || Bcb->OldestLsn < *OldestLsn))
            *OldestLsn = Bcb->OldestLsn;
        if (Bcb->NewestLsn > *NewestLsn)
            *NewestLsn = Bcb->NewestLsn;
    }

    CC_LOCK_RELEASE(&Map->BcbLock, OldIrql);
    return (*DirtyBcbs != 0);
}
