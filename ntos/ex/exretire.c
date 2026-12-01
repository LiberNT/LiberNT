/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Owner retirement queues for objects whose cleanup must run in their owner's context
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

#ifndef ExpRetireTestPoint
#define ExpRetireTestPoint(Queue, Point) ((VOID)0)
#endif

static
VOID
ExpAssertRetireQueueLocked(
    _In_ PEX_RETIRE_QUEUE Queue)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(ReadAcquire(&Queue->References) > 0);
    ASSERT(Queue->Outstanding <= 1);
    ASSERT(Queue->Outstanding == (ULONG)(Queue->Scheduled + Queue->Running));
    ASSERT(!(Queue->Scheduled && Queue->Running));
    ASSERT(!Queue->Draining || Queue->TransferRequested);
    ASSERT(!Queue->Sealed || Queue->Draining);
    ASSERT(!Queue->Sealed || (IsListEmpty(&Queue->List) && IsListEmpty(&Queue->Parked) &&
                              IsListEmpty(&Queue->DrainOwned)));
}

static
VOID
ExpRetireQueueProgressLocked(
    _In_ PEX_RETIRE_QUEUE Queue)
{
    Queue->InsertGeneration++;
    KeSetEvent(&Queue->InsertEvent, IO_NO_INCREMENT, FALSE);
}

static
BOOLEAN
ExpScheduleRetireQueueLocked(
    _In_ PEX_RETIRE_QUEUE Queue)
{
    if (Queue->Scheduled || Queue->Running || Queue->TransferRequested || IsListEmpty(&Queue->List))
        return FALSE;
    Queue->Scheduled = TRUE;
    Queue->Outstanding++;
    ExReferenceRetireQueue(Queue);
    return TRUE;
}

static
VOID
ExpRetireQueueRelease(
    _In_ PEX_RETIRE_QUEUE Queue)
{
    ASSERT(Queue->Outstanding == 1);

    Queue->Outstanding--;
    if (Queue->Outstanding == 0 && Queue->TransferRequested)
    {
        Queue->FenceGeneration++;
        KeSetEvent(&Queue->FenceEvent, IO_NO_INCREMENT, FALSE);
    }
    ExpRetireQueueProgressLocked(Queue);
}

static
BOOLEAN
ExpFinishRetireEntryLocked(
    _In_ PEX_RETIRE_QUEUE Queue,
    _Inout_ PEX_RETIRE_ENTRY Entry)
{
    ASSERT(Entry->State == ExRetireEntryRunning || Entry->State == ExRetireEntryParked ||
           Entry->State == ExRetireEntryRunnable || Entry->State == ExRetireEntryDrainOwned);
    if (Entry->State != ExRetireEntryRunning)
        return FALSE;
    Entry->State = ExRetireEntryIdle;
    ExpRetireQueueProgressLocked(Queue);
    return TRUE;
}

static
VOID
NTAPI
ExpRetireQueueWorker(
    _In_ PVOID Parameter)
{
    PEX_RETIRE_QUEUE Queue = Parameter;
    PEX_RETIRE_ENTRY Entry;
    BOOLEAN Completed;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    KeAcquireSpinLock(Queue->Lock, &OldIrql);
    ExpAssertRetireQueueLocked(Queue);
    ASSERT(Queue->Scheduled);
    ASSERT(!Queue->Running);
    Queue->Scheduled = FALSE;
    Queue->Running = TRUE;

    for (;;)
    {
        ExpAssertRetireQueueLocked(Queue);
        ASSERT(Queue->Running);

        if (Queue->TransferRequested || IsListEmpty(&Queue->List))
        {
            Queue->Running = FALSE;
            ExpRetireQueueRelease(Queue);
            break;
        }

        Entry = CONTAINING_RECORD(RemoveHeadList(&Queue->List), EX_RETIRE_ENTRY, Link);
        InitializeListHead(&Entry->Link);
        ASSERT(Entry->State == ExRetireEntryRunnable);
        Entry->State = ExRetireEntryRunning;
        KeReleaseSpinLock(Queue->Lock, OldIrql);

        Queue->Routine(Queue, Entry, FALSE);

        KeAcquireSpinLock(Queue->Lock, &OldIrql);
        Completed = ExpFinishRetireEntryLocked(Queue, Entry);
        if (Completed)
        {
            KeReleaseSpinLock(Queue->Lock, OldIrql);
            Queue->Complete(Queue, Entry);
            ExDereferenceRetireQueue(Queue);
            KeAcquireSpinLock(Queue->Lock, &OldIrql);
        }
    }

    KeReleaseSpinLock(Queue->Lock, OldIrql);
    ExDereferenceRetireQueue(Queue);
}

static
VOID
NTAPI
ExpRetireQueueWakeWorker(
    _In_ PVOID Parameter)
{
    PEX_RETIRE_QUEUE Queue = Parameter;
    PLIST_ENTRY Link, Next;
    BOOLEAN Schedule;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ExpRetireTestPoint(Queue, 1);
    if (InterlockedCompareExchange(&Queue->WakeQueued, ExRetireWakeRunning, ExRetireWakeQueued) != ExRetireWakeQueued)
        ASSERT(FALSE);

Again:
    KeAcquireSpinLock(Queue->Lock, &OldIrql);
    ExpAssertRetireQueueLocked(Queue);
    for (Link = Queue->Parked.Flink; Link != &Queue->Parked; Link = Next)
    {
        PEX_RETIRE_ENTRY Entry = CONTAINING_RECORD(Link, EX_RETIRE_ENTRY, Link);

        Next = Link->Flink;
        ASSERT(Entry->State == ExRetireEntryParked);
        if (!InterlockedExchange(&Entry->WakeFired, 0))
            continue;
        RemoveEntryList(&Entry->Link);
        if (Queue->TransferRequested)
        {
            Entry->State = ExRetireEntryDrainOwned;
            InsertTailList(&Queue->DrainOwned, &Entry->Link);
        }
        else
        {
            Entry->State = ExRetireEntryRunnable;
            InsertTailList(&Queue->List, &Entry->Link);
        }
    }
    Schedule = ExpScheduleRetireQueueLocked(Queue);
    ExpRetireQueueProgressLocked(Queue);
    KeReleaseSpinLock(Queue->Lock, OldIrql);
    if (Schedule)
        ExQueueWorkItem(&Queue->WorkItem, DelayedWorkQueue);

    if (InterlockedCompareExchange(&Queue->WakeQueued, ExRetireWakeRunning, ExRetireWakeRerun) == ExRetireWakeRerun)
        goto Again;

    ExpRetireTestPoint(Queue, 2);
    KeAcquireSpinLock(Queue->Lock, &OldIrql);
    if (InterlockedCompareExchange(&Queue->WakeQueued, ExRetireWakeIdle, ExRetireWakeRunning) != ExRetireWakeRunning)
    {
        KeReleaseSpinLock(Queue->Lock, OldIrql);
        if (InterlockedCompareExchange(&Queue->WakeQueued, ExRetireWakeRunning, ExRetireWakeRerun) != ExRetireWakeRerun)
            ASSERT(FALSE);
        goto Again;
    }
    ExpRetireQueueProgressLocked(Queue);
    KeReleaseSpinLock(Queue->Lock, OldIrql);
    ExDereferenceRetireQueue(Queue);
}

VOID
NTAPI
ExInitializeRetireQueue(
    _Out_ PEX_RETIRE_QUEUE Queue,
    _In_ PEX_RETIRE_ROUTINE Routine,
    _In_ PEX_RETIRE_CANCEL_PARK CancelPark,
    _In_ PEX_RETIRE_JOIN Join,
    _In_ PEX_RETIRE_COMPLETE Complete,
    _In_ PEX_RETIRE_QUEUE_FREE Free)
{
    ASSERT(Routine != NULL);
    ASSERT(CancelPark != NULL && Join != NULL && Complete != NULL);
    ASSERT(Free != NULL);

    RtlZeroMemory(Queue, sizeof(*Queue));
    KeInitializeSpinLock(&Queue->OwnLock);
    Queue->Lock = &Queue->OwnLock;
    InitializeListHead(&Queue->List);
    InitializeListHead(&Queue->Parked);
    InitializeListHead(&Queue->DrainOwned);
    Queue->References = 1;
    KeInitializeEvent(&Queue->FenceEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&Queue->InsertEvent, NotificationEvent, FALSE);
    ExInitializeWorkItem(&Queue->WorkItem, ExpRetireQueueWorker, Queue);
    ExInitializeWorkItem(&Queue->WakeItem, ExpRetireQueueWakeWorker, Queue);
    Queue->Routine = Routine;
    Queue->CancelPark = CancelPark;
    Queue->Join = Join;
    Queue->Complete = Complete;
    Queue->Free = Free;
}

/* An embedded queue takes its owner's lock and turns every reference it takes into a reference on its owner */
VOID
NTAPI
ExShareRetireQueueLock(
    _Inout_ PEX_RETIRE_QUEUE Queue,
    _In_ PKSPIN_LOCK Lock,
    _In_ PEX_RETIRE_QUEUE_OWNER Owner)
{
    ASSERT(Queue->Lock == &Queue->OwnLock && Queue->Owner == NULL && Queue->References == 1);
    ASSERT(IsListEmpty(&Queue->List) && Queue->Outstanding == 0);
    ASSERT(Lock != NULL && Owner != NULL);
    Queue->Lock = Lock;
    Queue->Owner = Owner;
}

VOID
NTAPI
ExReferenceRetireQueue(
    _In_ PEX_RETIRE_QUEUE Queue)
{
    LONG References = InterlockedIncrement(&Queue->References);

    ASSERT(References > 1);
    if (Queue->Owner != NULL)
        Queue->Owner(Queue, TRUE);
}

VOID
NTAPI
ExDereferenceRetireQueue(
    _In_ PEX_RETIRE_QUEUE Queue)
{
    PEX_RETIRE_QUEUE_OWNER Owner = Queue->Owner;
    LONG References = InterlockedDecrement(&Queue->References);

    ASSERT(References >= 0);
    if (Owner != NULL)
    {
        ASSERT(References > 0);
        Owner(Queue, FALSE);
        return;
    }
    if (References == 0)
    {
        ASSERT(IsListEmpty(&Queue->List) && IsListEmpty(&Queue->Parked) && IsListEmpty(&Queue->DrainOwned));
        ASSERT(Queue->Outstanding == 0 && Queue->WakeQueued == ExRetireWakeIdle);
        Queue->Free(Queue);
    }
}

BOOLEAN
NTAPI
ExInsertRetireQueueLocked(
    _In_ PEX_RETIRE_QUEUE Queue,
    _Inout_ PEX_RETIRE_ENTRY Entry,
    _Out_ PBOOLEAN Schedule)
{
    ExpAssertRetireQueueLocked(Queue);
    *Schedule = FALSE;
    if (Queue->Sealed)
    {
        ExpRetireQueueProgressLocked(Queue);
        return FALSE;
    }
    ASSERT(Entry->State == ExRetireEntryIdle);
    ExReferenceRetireQueue(Queue);
    Entry->State = ExRetireEntryRunnable;
    Entry->WakeFired = 0;
    InsertTailList(&Queue->List, &Entry->Link);
    ExpRetireQueueProgressLocked(Queue);
    *Schedule = ExpScheduleRetireQueueLocked(Queue);
    ExpAssertRetireQueueLocked(Queue);
    return TRUE;
}

VOID
NTAPI
ExScheduleRetireQueue(
    _In_ PEX_RETIRE_QUEUE Queue)
{
    ExQueueWorkItem(&Queue->WorkItem, DelayedWorkQueue);
}

BOOLEAN
NTAPI
ExInsertRetireQueue(
    _In_ PEX_RETIRE_QUEUE Queue,
    _Inout_ PEX_RETIRE_ENTRY Entry)
{
    BOOLEAN Schedule, Inserted;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    KeAcquireSpinLock(Queue->Lock, &OldIrql);
    Inserted = ExInsertRetireQueueLocked(Queue, Entry, &Schedule);
    KeReleaseSpinLock(Queue->Lock, OldIrql);
    if (Schedule)
        ExScheduleRetireQueue(Queue);
    return Inserted;
}

VOID
NTAPI
ExParkRetireEntry(
    _In_ PEX_RETIRE_QUEUE Queue,
    _Inout_ PEX_RETIRE_ENTRY Entry)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(Queue->Lock, &OldIrql);
    ExpAssertRetireQueueLocked(Queue);
    ASSERT(Entry->State == ExRetireEntryRunning && Queue->Running);
    Entry->State = ExRetireEntryParked;
    Entry->WakeFired = 0;
    InsertTailList(&Queue->Parked, &Entry->Link);
    ExpRetireQueueProgressLocked(Queue);
    KeReleaseSpinLock(Queue->Lock, OldIrql);
}

VOID
NTAPI
ExResumeRetireEntry(
    _In_ PEX_RETIRE_QUEUE Queue,
    _Inout_ PEX_RETIRE_ENTRY Entry)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(Queue->Lock, &OldIrql);
    ExpAssertRetireQueueLocked(Queue);
    ASSERT(Entry->State == ExRetireEntryParked && Entry->WakeFired == 0);
    RemoveEntryList(&Entry->Link);
    InitializeListHead(&Entry->Link);
    Entry->State = ExRetireEntryRunning;
    ExpRetireQueueProgressLocked(Queue);
    KeReleaseSpinLock(Queue->Lock, OldIrql);
}

VOID
NTAPI
ExGiveRetireEntryToDrain(
    _In_ PEX_RETIRE_QUEUE Queue,
    _Inout_ PEX_RETIRE_ENTRY Entry)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(Queue->Lock, &OldIrql);
    ExpAssertRetireQueueLocked(Queue);
    ASSERT(Entry->State == ExRetireEntryRunning && Queue->Running);
    Entry->State = ExRetireEntryDrainOwned;
    InsertTailList(&Queue->DrainOwned, &Entry->Link);
    ExpRetireQueueProgressLocked(Queue);
    KeReleaseSpinLock(Queue->Lock, OldIrql);
}

/* Called from a session target wait routine, under MiSessionLock: it takes no queue lock */
VOID
NTAPI
ExSignalRetireWake(
    _In_ PEX_RETIRE_QUEUE Queue,
    _Inout_ PEX_RETIRE_ENTRY Entry)
{
    LONG State;

    InterlockedExchange(&Entry->WakeFired, 1);
    ExpRetireTestPoint(Queue, 3);
    for (;;)
    {
        State = ReadAcquire(&Queue->WakeQueued);
        if (State == ExRetireWakeQueued || State == ExRetireWakeRerun)
            return;
        if (State == ExRetireWakeRunning)
        {
            if (InterlockedCompareExchange(&Queue->WakeQueued, ExRetireWakeRerun, ExRetireWakeRunning) ==
                ExRetireWakeRunning)
                return;
            continue;
        }
        ASSERT(State == ExRetireWakeIdle);
        if (InterlockedCompareExchange(&Queue->WakeQueued, ExRetireWakeQueued, ExRetireWakeIdle) == ExRetireWakeIdle)
        {
            ExReferenceRetireQueue(Queue);
            ExQueueWorkItem(&Queue->WakeItem, DelayedWorkQueue);
            return;
        }
    }
}

ULONG
NTAPI
ExQueryRetireQueueGeneration(
    _In_ PEX_RETIRE_QUEUE Queue)
{
    ULONG Generation;
    KIRQL OldIrql;

    KeAcquireSpinLock(Queue->Lock, &OldIrql);
    ExpAssertRetireQueueLocked(Queue);
    Generation = Queue->InsertGeneration;
    KeClearEvent(&Queue->InsertEvent);
    KeReleaseSpinLock(Queue->Lock, OldIrql);
    return Generation;
}

VOID
NTAPI
ExWaitRetireQueueGeneration(
    _In_ PEX_RETIRE_QUEUE Queue,
    _In_ ULONG Seen)
{
    KIRQL OldIrql;

    PAGED_CODE();
    for (;;)
    {
        KeAcquireSpinLock(Queue->Lock, &OldIrql);
        ExpAssertRetireQueueLocked(Queue);
        if (Queue->InsertGeneration != Seen)
        {
            KeReleaseSpinLock(Queue->Lock, OldIrql);
            return;
        }
        KeClearEvent(&Queue->InsertEvent);
        KeReleaseSpinLock(Queue->Lock, OldIrql);
        KeWaitForSingleObject(&Queue->InsertEvent, Executive, KernelMode, FALSE, NULL);
    }
}

VOID
NTAPI
ExFenceRetireQueue(
    _In_ PEX_RETIRE_QUEUE Queue)
{
    PEX_RETIRE_ENTRY Entry;
    BOOLEAN Cancelled;
    KIRQL OldIrql;

    PAGED_CODE();

    KeAcquireSpinLock(Queue->Lock, &OldIrql);
    ExpAssertRetireQueueLocked(Queue);
    ASSERT(!Queue->TransferRequested);
    Queue->TransferRequested = TRUE;
    while (Queue->Outstanding != 0)
    {
        KeClearEvent(&Queue->FenceEvent);
        KeReleaseSpinLock(Queue->Lock, OldIrql);
        KeWaitForSingleObject(&Queue->FenceEvent, Executive, KernelMode, FALSE, NULL);
        KeAcquireSpinLock(Queue->Lock, &OldIrql);
        ExpAssertRetireQueueLocked(Queue);
    }
    ASSERT(!Queue->Scheduled && !Queue->Running);
    Queue->Draining = TRUE;

    while (!IsListEmpty(&Queue->Parked))
    {
        Entry = CONTAINING_RECORD(Queue->Parked.Flink, EX_RETIRE_ENTRY, Link);
        ASSERT(Entry->State == ExRetireEntryParked);
        KeReleaseSpinLock(Queue->Lock, OldIrql);
        Cancelled = Queue->CancelPark(Queue, Entry);
        KeAcquireSpinLock(Queue->Lock, &OldIrql);
        ExpAssertRetireQueueLocked(Queue);
        if (Entry->State != ExRetireEntryParked)
            continue;
        ASSERT(Cancelled || Entry->WakeFired);
        RemoveEntryList(&Entry->Link);
        Entry->WakeFired = 0;
        Entry->State = ExRetireEntryDrainOwned;
        InsertTailList(&Queue->DrainOwned, &Entry->Link);
        ExpRetireQueueProgressLocked(Queue);
    }
    KeReleaseSpinLock(Queue->Lock, OldIrql);

    Queue->Join(Queue);
    for (;;)
    {
        ULONG Seen;

        KeAcquireSpinLock(Queue->Lock, &OldIrql);
        ExpAssertRetireQueueLocked(Queue);
        if (ReadAcquire(&Queue->WakeQueued) == ExRetireWakeIdle)
        {
            KeReleaseSpinLock(Queue->Lock, OldIrql);
            break;
        }
        Seen = Queue->InsertGeneration;
        KeClearEvent(&Queue->InsertEvent);
        KeReleaseSpinLock(Queue->Lock, OldIrql);
        ExWaitRetireQueueGeneration(Queue, Seen);
    }
}

ULONG
NTAPI
ExDrainRetireQueue(
    _In_ PEX_RETIRE_QUEUE Queue)
{
    PEX_RETIRE_ENTRY Entry;
    PLIST_ENTRY Link;
    ULONG Count = 0, Seen;
    BOOLEAN Completed;
    KIRQL OldIrql;

    PAGED_CODE();
    for (;;)
    {
        KeAcquireSpinLock(Queue->Lock, &OldIrql);
        ExpAssertRetireQueueLocked(Queue);
        ASSERT(Queue->Draining);
        ASSERT(Queue->Outstanding == 0);
        ASSERT(IsListEmpty(&Queue->Parked));
        if (!IsListEmpty(&Queue->List))
            Link = RemoveHeadList(&Queue->List);
        else if (!IsListEmpty(&Queue->DrainOwned))
            Link = RemoveHeadList(&Queue->DrainOwned);
        else if (Queue->WakeQueued != ExRetireWakeIdle)
        {
            Seen = Queue->InsertGeneration;
            KeClearEvent(&Queue->InsertEvent);
            KeReleaseSpinLock(Queue->Lock, OldIrql);
            ExWaitRetireQueueGeneration(Queue, Seen);
            continue;
        }
        else
        {
            KeReleaseSpinLock(Queue->Lock, OldIrql);
            return Count;
        }
        Entry = CONTAINING_RECORD(Link, EX_RETIRE_ENTRY, Link);
        InitializeListHead(&Entry->Link);
        ASSERT(Entry->State == ExRetireEntryRunnable || Entry->State == ExRetireEntryDrainOwned);
        Entry->State = ExRetireEntryRunning;
        KeReleaseSpinLock(Queue->Lock, OldIrql);

        Queue->Routine(Queue, Entry, TRUE);

        KeAcquireSpinLock(Queue->Lock, &OldIrql);
        ASSERT(Entry->State == ExRetireEntryRunning);
        Completed = ExpFinishRetireEntryLocked(Queue, Entry);
        KeReleaseSpinLock(Queue->Lock, OldIrql);
        ASSERT(Completed);
        Queue->Complete(Queue, Entry);
        ExDereferenceRetireQueue(Queue);
        Count++;
    }
}

BOOLEAN
NTAPI
ExSealRetireQueueLocked(
    _In_ PEX_RETIRE_QUEUE Queue)
{
    ExpAssertRetireQueueLocked(Queue);
    ASSERT(Queue->Draining);
    if (Queue->Outstanding != 0 || Queue->WakeQueued != ExRetireWakeIdle || !IsListEmpty(&Queue->List) ||
        !IsListEmpty(&Queue->Parked) || !IsListEmpty(&Queue->DrainOwned))
        return FALSE;
    Queue->Sealed = TRUE;
    ExpRetireQueueProgressLocked(Queue);
    ExpAssertRetireQueueLocked(Queue);
    return TRUE;
}

BOOLEAN
NTAPI
ExSealRetireQueue(
    _In_ PEX_RETIRE_QUEUE Queue)
{
    BOOLEAN Sealed;
    KIRQL OldIrql;

    PAGED_CODE();
    KeAcquireSpinLock(Queue->Lock, &OldIrql);
    Sealed = ExSealRetireQueueLocked(Queue);
    KeReleaseSpinLock(Queue->Lock, OldIrql);
    return Sealed;
}
