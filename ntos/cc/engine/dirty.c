/*
 * PROJECT:     LiberNT Cache Manager
 * FILE:        ntoskrnl/cc/engine/dirty.c
 * PURPOSE:     Dirty cached-data tracking
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "../include/ccengine.h"

PCC_SLOT CcMapSlot(_Inout_ PCC_MAP Map, _In_ ULONG64 SlotNumber, _In_ BOOLEAN Create);

FORCEINLINE
ULONG64
CcDirtyBits(
    _In_ ULONG FirstPage,
    _In_ ULONG LastPage)
{
    ULONG Count = LastPage - FirstPage + 1;
    ULONG64 Bits = (Count >= 64) ? ~(ULONG64)0 : (((ULONG64)1 << Count) - 1);

    return Bits << FirstPage;
}

static
ULONG64
CcDirtySlotBits(
    _In_ ULONG64 SlotNumber,
    _In_ ULONG64 Start,
    _In_ ULONG64 End)
{
    ULONG64 SlotStart = SlotNumber << CC_VIEW_SHIFT;
    ULONG64 SlotEnd = SlotStart + CC_VIEW_SIZE;
    ULONG64 From = (Start > SlotStart) ? Start : SlotStart;
    ULONG64 To = (End < SlotEnd) ? End : SlotEnd;

    if (From >= To)
        return 0;

    return CcDirtyBits((ULONG)((From - SlotStart) >> PAGE_SHIFT),
                       (ULONG)((To - 1 - SlotStart) >> PAGE_SHIFT));
}

static
LONG64
CcDirtyCount(
    _Inout_ PCC_MAP Map,
    _In_ LONG64 Pages)
{
    LONG64 Before = CC_ATOMIC_ADD64(&Map->DirtyPages, Pages);

    CC_ATOMIC_ADD64(&Map->Cache->TotalDirtyPages, Pages);
    return Before;
}

VOID
CcDirtyPublish(
    _Inout_ PCC_MAP Map,
    _In_ LONG64 Before,
    _In_ LONG64 Pages)
{
    PCC_CACHE Cache = Map->Cache;
    LONG64 Now;
    KIRQL OldIrql;

    if ((Before > 0) == (Before + Pages > 0))
        return;

    CC_LOCK_ACQUIRE(&Cache->DirtyLock, &OldIrql);
    Now = CC_ATOMIC_READ64(&Map->DirtyPages);
    if (Now > 0 && !Map->OnDirtyList)
    {
        InsertTailList(&Cache->DirtyMaps, &Map->DirtyLink);
        Map->OnDirtyList = TRUE;
    }
    else if (Now <= 0 && Map->OnDirtyList)
    {
        RemoveEntryList(&Map->DirtyLink);
        Map->OnDirtyList = FALSE;
    }
    CC_LOCK_RELEASE(&Cache->DirtyLock, OldIrql);
}

NTSTATUS
CcDirtyMarkPrepare(
    _Inout_ PCC_MAP Map,
    _In_ ULONG64 FileOffset,
    _In_ ULONG Length)
{
    ULONG64 Number;
    ULONG64 Last;
    KIRQL OldIrql;

    if (Length == 0)
        return STATUS_SUCCESS;

    Last = (FileOffset + Length - 1) >> CC_VIEW_SHIFT;

    CC_LOCK_ACQUIRE(&Map->IndexLock, &OldIrql);
    for (Number = FileOffset >> CC_VIEW_SHIFT; Number <= Last; Number++)
    {
        if (CcMapSlot(Map, Number, TRUE) == NULL)
        {
            CC_LOCK_RELEASE(&Map->IndexLock, OldIrql);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
    }
    CC_LOCK_RELEASE(&Map->IndexLock, OldIrql);

    return Map->Ops.MarkDirty(Map->Context, FileOffset, Length);
}

LONG64
CcDirtyMarkBits(
    _Inout_ PCC_MAP Map,
    _In_ ULONG64 FileOffset,
    _In_ ULONG Length,
    _Out_ LONG64 *Before)
{
    ULONG64 End = FileOffset + Length;
    ULONG64 Number;
    LONG64 Added = 0;
    KIRQL OldIrql;

    *Before = 0;
    if (Length == 0)
        return 0;

    CC_LOCK_ACQUIRE(&Map->IndexLock, &OldIrql);

    for (Number = FileOffset >> CC_VIEW_SHIFT; Number <= ((End - 1) >> CC_VIEW_SHIFT); Number++)
    {
        PCC_SLOT Slot = CcMapSlot(Map, Number, FALSE);
        ULONG64 Bits;

        CC_ASSERT(Slot != NULL);
        Bits = CcDirtySlotBits(Number, FileOffset, End) & ~Slot->DirtyMap;
        Slot->DirtyMap |= Bits;
        Added += CC_POPCOUNT64(Bits);
    }

    if (Added != 0)
        *Before = CcDirtyCount(Map, Added);
    CC_LOCK_RELEASE(&Map->IndexLock, OldIrql);

    return Added;
}

NTSTATUS
CcDirtyMark(
    _Inout_ PCC_MAP Map,
    _In_ ULONG64 FileOffset,
    _In_ ULONG Length)
{
    NTSTATUS Status = CcDirtyMarkPrepare(Map, FileOffset, Length);
    LONG64 Before;
    LONG64 Added;

    if (!NT_SUCCESS(Status))
        return Status;

    Added = CcDirtyMarkBits(Map, FileOffset, Length, &Before);
    CcDirtyPublish(Map, Before, Added);
    return STATUS_SUCCESS;
}

BOOLEAN
CcDirtyRangeMarked(
    _Inout_ PCC_MAP Map,
    _In_ ULONG64 Start,
    _In_ ULONG64 End)
{
    ULONG64 Number;
    BOOLEAN Marked = TRUE;
    KIRQL OldIrql;

    CC_ASSERT(Start < End);
    CC_LOCK_ACQUIRE(&Map->IndexLock, &OldIrql);
    for (Number = Start >> CC_VIEW_SHIFT; Number <= ((End - 1) >> CC_VIEW_SHIFT); Number++)
    {
        PCC_SLOT Slot = CcMapSlot(Map, Number, FALSE);
        ULONG64 Bits = CcDirtySlotBits(Number, Start, End);

        if (Slot == NULL || (Slot->DirtyMap & Bits) != Bits)
        {
            Marked = FALSE;
            break;
        }
    }
    CC_LOCK_RELEASE(&Map->IndexLock, OldIrql);
    return Marked;
}

static
ULONG64
CcDirtyTake(
    _Inout_ PCC_MAP Map,
    _In_ ULONG64 Number,
    _In_ ULONG64 Start,
    _In_ ULONG64 End,
    _In_ ULONG MaximumPages,
    _Out_opt_ PBOOLEAN SlotPresent,
    _Inout_opt_ NTSTATUS *PinStatus)
{
    PCC_SLOT Slot;
    ULONG64 Bits = 0;
    KIRQL BcbIrql = 0;
    LONG64 Taken = 0;
    LONG64 Before = 0;
    KIRQL OldIrql;

    if (PinStatus != NULL)
        CC_LOCK_ACQUIRE(&Map->BcbLock, &BcbIrql);
    CC_LOCK_ACQUIRE(&Map->IndexLock, &OldIrql);

    Slot = CcMapSlot(Map, Number, FALSE);
    if (Slot != NULL)
    {
        Bits = Slot->DirtyMap & CcDirtySlotBits(Number, Start, End);

        if (PinStatus != NULL && CC_POPCOUNT64(Bits) > MaximumPages)
        {
            PLIST_ENTRY Entry;

            for (Entry = Map->BcbList.Flink; Entry != &Map->BcbList; Entry = Entry->Flink)
            {
                PCC_BCB Bcb = CONTAINING_RECORD(Entry, CC_BCB, Link);
                ULONG64 Pinned;

                if (Bcb->PinCount == 0)
                    continue;
                Pinned = Bits & CcDirtySlotBits(Number, Bcb->FileOffset, Bcb->BeyondLastByte);
                if (Pinned != 0 && NT_SUCCESS(*PinStatus))
                    *PinStatus = STATUS_CANT_WAIT;
                Bits &= ~Pinned;
            }
        }

        while (CC_POPCOUNT64(Bits) > MaximumPages)
            Bits &= Bits - 1;

        Slot->DirtyMap &= ~Bits;
        Taken = (LONG64)CC_POPCOUNT64(Bits);
        if (Taken != 0)
            Before = CcDirtyCount(Map, -Taken);
    }

    CC_LOCK_RELEASE(&Map->IndexLock, OldIrql);

    if (PinStatus != NULL)
        CC_LOCK_RELEASE(&Map->BcbLock, BcbIrql);

    if (SlotPresent != NULL)
        *SlotPresent = (Slot != NULL);
    if (Taken != 0)
        CcDirtyPublish(Map, Before, -Taken);

    return Bits;
}

static
VOID
CcDirtyRestore(
    _Inout_ PCC_MAP Map,
    _In_ ULONG64 Number,
    _In_ ULONG64 Bits)
{
    PCC_SLOT Slot;
    ULONG64 Restored = 0;
    LONG64 Before = 0;
    KIRQL OldIrql;

    CC_LOCK_ACQUIRE(&Map->IndexLock, &OldIrql);
    Slot = CcMapSlot(Map, Number, FALSE);
    if (Slot != NULL)
    {
        Restored = Bits & ~Slot->DirtyMap;
        Slot->DirtyMap |= Restored;
        if (Restored != 0)
            Before = CcDirtyCount(Map, (LONG64)CC_POPCOUNT64(Restored));
    }
    CC_LOCK_RELEASE(&Map->IndexLock, OldIrql);

    if (Restored != 0)
        CcDirtyPublish(Map, Before, (LONG64)CC_POPCOUNT64(Restored));
}

static
ULONG64
CcDirtySlotLimit(
    _In_ PCC_MAP Map,
    _In_ ULONG64 End)
{
    ULONG64 Limit = (ULONG64)(ULONG)CC_ATOMIC_READ32(&Map->LeafCount) << CC_LEAF_SHIFT;
    ULONG64 Wanted = (End == (ULONG64)-1) ? Limit : ((End + CC_VIEW_MASK) >> CC_VIEW_SHIFT);

    return (Wanted < Limit) ? Wanted : Limit;
}

#define CC_FLUSH_BATCH_VIEWS 4

typedef struct _CC_FLUSH_BATCH
{
    ULONG Count;
    ULONG Pages;
    ULONG64 End;
    ULONG64 Number[CC_FLUSH_BATCH_VIEWS];
    ULONG64 Bits[CC_FLUSH_BATCH_VIEWS];
    CC_VIEW_RANGE Range[CC_FLUSH_BATCH_VIEWS];
    PCC_FLUSH_LOG_ROUTINE LogRoutine;
    PVOID LogContext;
    ULONG64 LoggedLsn;
    ULONG64 WaitStart;
    ULONG64 WaitEnd;
    BOOLEAN WaitForPins;
} CC_FLUSH_BATCH, *PCC_FLUSH_BATCH;

static
VOID
CcDirtyFlushBatch(
    _Inout_ PCC_MAP Map,
    _Inout_ PCC_FLUSH_BATCH Batch,
    _Inout_ PULONG Flushed,
    _Inout_ NTSTATUS *FirstError)
{
    PCC_CACHE Cache = Map->Cache;
    ULONG64 Start;
    NTSTATUS Status;
    ULONG i;

    if (Batch->Count == 0)
        return;

    CC_ASSERT(Batch->Count <= CC_FLUSH_BATCH_VIEWS);
    Start = Batch->Range[0].FileOffset;
    CC_ASSERT(Batch->End > Start && Batch->End - Start <= (ULONG64)CC_FLUSH_BATCH_VIEWS * CC_VIEW_SIZE);
    CC_ASSERT(Batch->End - Start == (ULONG64)Batch->Pages << PAGE_SHIFT);

    while (Start < Batch->End)
    {
        ULONG64 End = Batch->End;
        ULONG Pages;

        Status = STATUS_SUCCESS;
        if (Batch->LogRoutine != NULL)
            Status = CcBcbBeginWrite(Map, Start, &End, Batch->LogRoutine, Batch->LogContext, &Batch->LoggedLsn,
                                     Batch->WaitForPins);

        if (Status == STATUS_CANT_WAIT && Batch->WaitForPins)
        {
            for (i = 0; i < Batch->Count; i++)
            {
                ULONG64 Bits = Batch->Bits[i] & CcDirtySlotBits(Batch->Number[i], Start, Batch->End);

                if (Bits != 0)
                    CcDirtyRestore(Map, Batch->Number[i], Bits);
            }
            if (Batch->WaitEnd == 0 || Start < Batch->WaitStart)
                Batch->WaitStart = Start;
            if (Batch->End > Batch->WaitEnd)
                Batch->WaitEnd = Batch->End;
            break;
        }

        CC_ASSERT(Start < End && End <= Batch->End && (End & (PAGE_SIZE - 1)) == 0);
        Pages = (ULONG)((End - Start) >> PAGE_SHIFT);
        if (NT_SUCCESS(Status))
        {
            Status = Map->Ops.Flush(Map->Context, Start, (ULONG)(End - Start));
            if (Batch->LogRoutine != NULL)
                CcBcbEndWrite(Map);
            CC_ATOMIC_ADD64(&Cache->FlushCalls, 1);
        }

        if (!NT_SUCCESS(Status))
        {
            for (i = 0; i < Batch->Count; i++)
            {
                ULONG64 Bits = Batch->Bits[i] & CcDirtySlotBits(Batch->Number[i], Start, End);

                if (Bits != 0)
                    CcDirtyRestore(Map, Batch->Number[i], Bits);
            }
            if (NT_SUCCESS(*FirstError) || *FirstError == STATUS_CANT_WAIT)
                *FirstError = Status;
        }
        else
        {
            *Flushed += Pages;
            CC_ATOMIC_ADD64(&Cache->PagesFlushed, Pages);
        }
        Start = End;
    }

    for (i = Batch->Count; i-- > 0;)
    {
        CC_RESOURCE_RELEASE(&Batch->Range[i].View->IoResource);
        CcViewRelease(&Batch->Range[i]);
    }

    Batch->Count = 0;
    Batch->Pages = 0;
}

static
NTSTATUS
CcDirtyFlushHeld(
    _Inout_ PCC_MAP Map,
    _In_ ULONG64 FileOffset,
    _In_ ULONG64 Length,
    _In_ ULONG MaximumPages,
    _In_opt_ PCC_FLUSH_LOG_ROUTINE LogRoutine,
    _In_opt_ PVOID LogContext,
    _Inout_opt_ PULONG64 LoggedLsn,
    _Out_opt_ PULONG PagesFlushed,
    _Out_opt_ PULONG64 WaitStart,
    _Out_opt_ PULONG64 WaitEnd)
{
    PCC_CACHE Cache = Map->Cache;
    ULONG64 End = (Length == (ULONG64)-1 || FileOffset + Length < FileOffset) ? (ULONG64)-1
                                                                              : FileOffset + Length;
    NTSTATUS FirstError = STATUS_SUCCESS;
    CC_FLUSH_BATCH Batch;
    ULONG Flushed = 0;
    ULONG64 Limit;
    ULONG64 Number;

    Batch.Count = 0;
    Batch.Pages = 0;
    Batch.End = 0;
    Batch.LogRoutine = LogRoutine;
    Batch.LogContext = LogContext;
    Batch.LoggedLsn = (LoggedLsn != NULL) ? *LoggedLsn : 0;
    Batch.WaitStart = 0;
    Batch.WaitEnd = 0;
    Batch.WaitForPins = (MaximumPages == ~0u);

    CC_ATOMIC_ADD32(&Map->FlushesInProgress, 1);

    Limit = CcDirtySlotLimit(Map, End);
    for (Number = FileOffset >> CC_VIEW_SHIFT;
         Number < Limit && Flushed + Batch.Pages < MaximumPages && CC_ATOMIC_READ64(&Map->DirtyPages) > 0;
         Number++)
    {
        BOOLEAN Present;
        ULONG Remaining = MaximumPages - Flushed - Batch.Pages;
        ULONG64 Bits = CcDirtyTake(Map, Number, FileOffset, End, Remaining, &Present,
                                   LogRoutine != NULL && Remaining < CC_VIEW_PAGES ? &FirstError : NULL);
        ULONG Page = 0;

        if (!Present)
        {
            Number |= CC_LEAF_MASK;
            continue;
        }

        if (Bits == 0)
            continue;

        while (Page < CC_VIEW_PAGES)
        {
            ULONG First;
            ULONG64 RunBits;
            ULONG64 RunOffset;
            ULONG RunLength;
            CC_VIEW_RANGE Range;
            NTSTATUS Status;

            if (((Bits >> Page) & 1) == 0)
            {
                Page++;
                continue;
            }

            First = Page;
            while (Page < CC_VIEW_PAGES && ((Bits >> Page) & 1))
                Page++;

            RunBits = CcDirtyBits(First, Page - 1);
            RunOffset = (Number << CC_VIEW_SHIFT) + ((ULONG64)First << PAGE_SHIFT);
            RunLength = (Page - First) << PAGE_SHIFT;

            if (Batch.Count != 0 && (RunOffset != Batch.End || Batch.Count == CC_FLUSH_BATCH_VIEWS))
                CcDirtyFlushBatch(Map, &Batch, &Flushed, &FirstError);

            Status = CcViewAcquire(Map, RunOffset, RunLength, &Range);
            if (!NT_SUCCESS(Status) && Batch.Count != 0)
            {
                CcDirtyFlushBatch(Map, &Batch, &Flushed, &FirstError);
                Status = CcViewAcquire(Map, RunOffset, RunLength, &Range);
            }

            if (!NT_SUCCESS(Status))
            {
                CC_ATOMIC_ADD64(&Cache->FlushCalls, 1);
                CcDirtyRestore(Map, Number, RunBits);
                if (NT_SUCCESS(FirstError) || FirstError == STATUS_CANT_WAIT)
                    FirstError = Status;
                continue;
            }

            CC_ASSERT(Range.FileOffset == RunOffset && Range.Length == RunLength);
            CC_RESOURCE_ACQUIRE_EXCLUSIVE(&Range.View->IoResource);
            Batch.Number[Batch.Count] = Number;
            Batch.Bits[Batch.Count] = RunBits;
            Batch.Range[Batch.Count] = Range;
            Batch.Count++;
            Batch.Pages += Page - First;
            Batch.End = RunOffset + RunLength;

            if (Page < CC_VIEW_PAGES)
                CcDirtyFlushBatch(Map, &Batch, &Flushed, &FirstError);
        }
    }

    CcDirtyFlushBatch(Map, &Batch, &Flushed, &FirstError);
    CC_ASSERT(Batch.Count == 0);

    CC_ATOMIC_ADD32(&Map->FlushesInProgress, -1);

    if (PagesFlushed != NULL)
        *PagesFlushed = Flushed;

    if (LoggedLsn != NULL)
        *LoggedLsn = Batch.LoggedLsn;
    if (WaitStart != NULL)
        *WaitStart = Batch.WaitStart;
    if (WaitEnd != NULL)
        *WaitEnd = Batch.WaitEnd;
    return FirstError;
}

NTSTATUS
CcDirtyFlush(
    _Inout_ PCC_MAP Map,
    _In_ ULONG64 FileOffset,
    _In_ ULONG64 Length,
    _In_ ULONG MaximumPages,
    _Out_opt_ PULONG PagesFlushed)
{
    NTSTATUS Status;

    CC_RESOURCE_ACQUIRE_EXCLUSIVE(&Map->FlushResource);
    Status = CcDirtyFlushHeld(Map, FileOffset, Length, MaximumPages, NULL, NULL, NULL, PagesFlushed, NULL, NULL);
    CC_RESOURCE_RELEASE(&Map->FlushResource);
    return Status;
}

NTSTATUS
CcMapFlush(
    _Inout_ PCC_MAP Map,
    _In_ ULONG64 FileOffset,
    _In_ ULONG64 Length,
    _In_ ULONG MaximumPages,
    _In_opt_ PCC_FLUSH_LOG_ROUTINE LogRoutine,
    _In_opt_ PVOID LogContext,
    _Out_opt_ PULONG PagesFlushed)
{
    ULONG64 End = (Length == (ULONG64)-1 || FileOffset + Length < FileOffset) ? (ULONG64)-1
                                                                              : FileOffset + Length;
    ULONG64 Generation;
    ULONG64 LoggedLsn = 0;
    ULONG64 WaitStart;
    ULONG64 WaitEnd;
    ULONG Flushed = 0;
    ULONG Pass;
    NTSTATUS Status;

    CC_RESOURCE_ACQUIRE_EXCLUSIVE(&Map->FlushResource);
    for (;;)
    {
        Generation = CcBcbBeginFlush(Map);
        Status = CcDirtyFlushHeld(Map, FileOffset, Length, MaximumPages, LogRoutine, LogContext, &LoggedLsn, &Pass,
                                  &WaitStart, &WaitEnd);
        Flushed += Pass;
        if (WaitEnd == 0 || !NT_SUCCESS(Status))
            break;

        if (Pass != 0)
            CcBcbRetireWritten(Map, Generation);
        CC_ATOMIC_ADD32(&Map->FlushWaiters, 1);
        CC_RESOURCE_RELEASE(&Map->FlushResource);
        CcBcbWaitUnpinned(Map, WaitStart, WaitEnd);
        CC_RESOURCE_ACQUIRE_EXCLUSIVE(&Map->FlushResource);
        CC_ATOMIC_ADD32(&Map->FlushWaiters, -1);
    }

    if (NT_SUCCESS(Status) && MaximumPages == ~0u)
    {
        CcBcbCompleteFlush(Map, FileOffset, End, Generation);
    }
    else
    {
        if (Flushed != 0)
            CcBcbRetireWritten(Map, Generation);
        if (!NT_SUCCESS(Status) && MaximumPages == ~0u && LogRoutine != NULL)
            CcBcbFailFlush(Map, FileOffset, End, Generation, LoggedLsn);
    }
    CC_RESOURCE_RELEASE(&Map->FlushResource);

    if (PagesFlushed != NULL)
        *PagesFlushed = Flushed;

    return Status;
}

VOID
CcDirtyDiscard(
    _Inout_ PCC_MAP Map,
    _In_ ULONG64 FileOffset,
    _In_ ULONG64 Length)
{
    ULONG64 End = (Length == (ULONG64)-1 || FileOffset + Length < FileOffset) ? (ULONG64)-1
                                                                              : FileOffset + Length;
    ULONG64 Start = (FileOffset + PAGE_SIZE - 1) & ~((ULONG64)PAGE_SIZE - 1);
    ULONG64 Limit = CcDirtySlotLimit(Map, End);
    ULONG64 Number;

    for (Number = Start >> CC_VIEW_SHIFT;
         Number < Limit && CC_ATOMIC_READ64(&Map->DirtyPages) > 0;
         Number++)
    {
        BOOLEAN Present;

        CcDirtyTake(Map, Number, Start, End, 64, &Present, NULL);
        if (!Present)
            Number |= CC_LEAF_MASK;
    }
}

BOOLEAN
CcDirtyQuery(
    _In_ PCC_MAP Map,
    _In_ ULONG64 FileOffset,
    _In_ ULONG64 Length)
{
    ULONG64 End = (Length == (ULONG64)-1 || FileOffset + Length < FileOffset) ? (ULONG64)-1
                                                                              : FileOffset + Length;
    BOOLEAN Dirty = FALSE;
    ULONG64 Number;
    KIRQL OldIrql;

    if (CC_ATOMIC_READ64(&Map->DirtyPages) <= 0)
        return FALSE;

    CC_LOCK_ACQUIRE(&Map->IndexLock, &OldIrql);

    for (Number = FileOffset >> CC_VIEW_SHIFT; Number < CcDirtySlotLimit(Map, End) && !Dirty; Number++)
    {
        PCC_SLOT Slot = CcMapSlot(Map, Number, FALSE);

        if (Slot == NULL)
        {
            Number |= CC_LEAF_MASK;
            continue;
        }

        Dirty = (Slot->DirtyMap & CcDirtySlotBits(Number, FileOffset, End)) != 0;
    }

    CC_LOCK_RELEASE(&Map->IndexLock, OldIrql);
    return Dirty;
}

BOOLEAN
CcDirtyCanWrite(
    _In_ PCC_CACHE Cache,
    _In_opt_ PCC_MAP Map,
    _In_ ULONG BytesToWrite)
{
    LONG64 Pages = ((LONG64)BytesToWrite + PAGE_SIZE - 1) >> PAGE_SHIFT;

    if (CC_ATOMIC_READ64(&Cache->TotalDirtyPages) + min(Pages, Cache->DirtyPageThreshold) > Cache->DirtyPageThreshold)
        return FALSE;

    if (Map != NULL && Map->DirtyPageThreshold != 0 &&
        CC_ATOMIC_READ64(&Map->DirtyPages) + min(Pages, Map->DirtyPageThreshold) > Map->DirtyPageThreshold)
    {
        return FALSE;
    }

    return TRUE;
}

PCC_MAP
CcDirtyNextMap(
    _Inout_ PCC_CACHE Cache)
{
    PCC_MAP Map = NULL;
    KIRQL OldIrql;

    CC_LOCK_ACQUIRE(&Cache->DirtyLock, &OldIrql);
    if (!IsListEmpty(&Cache->DirtyMaps))
    {
        Map = CONTAINING_RECORD(Cache->DirtyMaps.Flink, CC_MAP, DirtyLink);
        RemoveEntryList(&Map->DirtyLink);
        InsertTailList(&Cache->DirtyMaps, &Map->DirtyLink);
    }
    CC_LOCK_RELEASE(&Cache->DirtyLock, OldIrql);
    return Map;
}

PCC_MAP
CcDirtyNextMapAccept(
    _Inout_ PCC_CACHE Cache,
    _In_ BOOLEAN (*Accept)(_In_ PCC_MAP Map),
    _Out_ PBOOLEAN Accepted)
{
    PCC_MAP Map = NULL;
    KIRQL OldIrql;

    *Accepted = FALSE;
    CC_LOCK_ACQUIRE(&Cache->DirtyLock, &OldIrql);
    if (!IsListEmpty(&Cache->DirtyMaps))
    {
        Map = CONTAINING_RECORD(Cache->DirtyMaps.Flink, CC_MAP, DirtyLink);
        RemoveEntryList(&Map->DirtyLink);
        InsertTailList(&Cache->DirtyMaps, &Map->DirtyLink);
        *Accepted = Accept(Map);
    }
    CC_LOCK_RELEASE(&Cache->DirtyLock, OldIrql);
    return Map;
}

ULONG
CcDirtyLazyTarget(
    _In_ PCC_CACHE Cache)
{
    LONG64 Total = CC_ATOMIC_READ64(&Cache->TotalDirtyPages);

    if (Total <= 0)
        return 0;

    return (ULONG)min(Total, (LONG64)MAXULONG);
}
