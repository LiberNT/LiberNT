/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Cancel-safe queue: a cancelled IRP is completed once, without the queue lock and after its context is released
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sdk/lib/drivers/csq/csq.c"
#include <hostrt.h>
#include <hostcheck.h>

static IO_CSQ Csq;
static KSPIN_LOCK QueueLock;
static LIST_ENTRY Queue;
static NTSTATUS InsertStatus;
static BOOLEAN CancelAfterInsert, WatchContext;
static PVOID SeenInsertContext, SeenPeekContext;
static ULONG Inserts, Removes, Completions, LockedCompletions;
static PIO_CSQ_IRP_CONTEXT Owned;
static PIRP Completed, ContextIrpAtCompletion, ContextIrpAtLock;
static PVOID DriverContextAtCompletion;

static VOID NTAPI Acquire(PIO_CSQ Queue_, PKIRQL Irql)
{
    HOST_CHECK(Queue_ == &Csq);
    if (WatchContext)
        ContextIrpAtLock = Owned->Irp;
    KeAcquireSpinLock(&QueueLock, Irql);
}

static VOID NTAPI Release(PIO_CSQ Queue_, KIRQL Irql)
{
    HOST_CHECK(Queue_ == &Csq);
    KeReleaseSpinLock(&QueueLock, Irql);
}

static VOID Link(PIRP Irp)
{
    HOST_CHECK(QueueLock != 0);
    Inserts++;
    InsertTailList(&Queue, &Irp->Tail.Overlay.ListEntry);
    if (CancelAfterInsert)
        Irp->Cancel = TRUE;
}

static VOID NTAPI Insert(PIO_CSQ Queue_, PIRP Irp)
{
    HOST_CHECK(Queue_ == &Csq);
    Link(Irp);
}

static NTSTATUS NTAPI InsertEx(PIO_CSQ Queue_, PIRP Irp, PVOID InsertContext)
{
    HOST_CHECK(Queue_ == &Csq);
    SeenInsertContext = InsertContext;
    if (NT_SUCCESS(InsertStatus))
        Link(Irp);
    return InsertStatus;
}

static VOID NTAPI Remove(PIO_CSQ Queue_, PIRP Irp)
{
    HOST_CHECK(Queue_ == &Csq && QueueLock != 0);
    Removes++;
    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
}

static PIRP NTAPI Peek(PIO_CSQ Queue_, PIRP Irp, PVOID PeekContext)
{
    PLIST_ENTRY Entry = Irp ? Irp->Tail.Overlay.ListEntry.Flink : Queue.Flink;

    HOST_CHECK(Queue_ == &Csq && QueueLock != 0);
    SeenPeekContext = PeekContext;
    return Entry == &Queue ? NULL : CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);
}

/* The driver completes the IRP here, and the memory that holds its context goes with it */
static VOID NTAPI CompleteCanceled(PIO_CSQ Queue_, PIRP Irp)
{
    HOST_CHECK(Queue_ == &Csq);
    Completions++;
    Completed = Irp;
    LockedCompletions += QueueLock != 0;
    DriverContextAtCompletion = Irp->Tail.Overlay.DriverContext[3];
    if (Owned)
    {
        ContextIrpAtCompletion = Owned->Irp;
        memset(Owned, 0xDD, sizeof(*Owned));
    }
}

static VOID Reset(BOOLEAN Extended)
{
    HOST_CHECK(QueueLock == 0 && KeGetCurrentIrql() == PASSIVE_LEVEL);
    InitializeListHead(&Queue);
    InsertStatus = STATUS_SUCCESS;
    CancelAfterInsert = WatchContext = FALSE;
    SeenInsertContext = SeenPeekContext = NULL;
    Inserts = Removes = Completions = LockedCompletions = 0;
    Owned = NULL;
    Completed = ContextIrpAtCompletion = ContextIrpAtLock = NULL;
    memset(&Csq, 0xCC, sizeof(Csq));
    HOST_CHECK((Extended ? IoCsqInitializeEx(&Csq, InsertEx, Remove, Peek, Acquire, Release, CompleteCanceled)
                         : IoCsqInitialize(&Csq, Insert, Remove, Peek, Acquire, Release, CompleteCanceled)) == STATUS_SUCCESS);
    HOST_CHECK(Csq.Type == (Extended ? IO_TYPE_CSQ_EX : IO_TYPE_CSQ) && Csq.ReservePointer == NULL);
}

static BOOLEAN Pending(PIRP Irp)
{
    return (IoGetCurrentIrpStackLocation(Irp)->Control & SL_PENDING_RETURNED) != 0;
}

static VOID TestQueueAndRemove(VOID)
{
    IO_CSQ_IRP_CONTEXT Context = { 0 };
    PIRP First, Second, Third;

    Reset(FALSE);
    First = HostAllocateIrp(1);
    Second = HostAllocateIrp(1);
    Third = HostAllocateIrp(1);
    IoCsqInsertIrp(&Csq, First, NULL);
    IoCsqInsertIrp(&Csq, Second, &Context);
    IoCsqInsertIrp(&Csq, Third, NULL);
    HOST_CHECK(Inserts == 3 && Pending(First) && Pending(Second) && Pending(Third));
    HOST_CHECK(First->CancelRoutine && Second->CancelRoutine && Third->CancelRoutine);
    HOST_CHECK(First->Tail.Overlay.DriverContext[3] == &Csq);
    HOST_CHECK(Second->Tail.Overlay.DriverContext[3] == &Context);
    HOST_CHECK(Context.Type == IO_TYPE_CSQ_IRP_CONTEXT && Context.Irp == Second && Context.Csq == &Csq);
    HOST_CHECK(IoCsqRemoveIrp(&Csq, &Context) == Second);
    HOST_CHECK(Context.Irp == NULL && !Second->CancelRoutine && !Second->Tail.Overlay.DriverContext[3]);
    HOST_CHECK(IoCsqRemoveIrp(&Csq, &Context) == NULL);
    HOST_CHECK(IoCsqRemoveNextIrp(&Csq, &Context) == First && SeenPeekContext == &Context);
    HOST_CHECK(!First->CancelRoutine && !First->Tail.Overlay.DriverContext[3]);
    IoCsqInsertIrp(&Csq, First, &Context);
    HOST_CHECK(IoCsqRemoveNextIrp(&Csq, NULL) == Third && Context.Irp == First);
    HOST_CHECK(IoCsqRemoveNextIrp(&Csq, NULL) == First && Context.Irp == NULL);
    HOST_CHECK(IoCsqRemoveNextIrp(&Csq, NULL) == NULL);
    HOST_CHECK(Removes == 4 && Completions == 0);
}

static VOID TestInsertStatus(VOID)
{
    IO_CSQ_IRP_CONTEXT Context = { 0 };
    PIRP Irp;

    Reset(TRUE);
    Irp = HostAllocateIrp(1);
    HOST_CHECK(IoCsqInsertIrpEx(&Csq, Irp, NULL, &Context) == STATUS_SUCCESS && SeenInsertContext == &Context);
    HOST_CHECK(Pending(Irp) && Irp->CancelRoutine && IoCsqRemoveNextIrp(&Csq, NULL) == Irp);

    Irp = HostAllocateIrp(1);
    InsertStatus = STATUS_DEVICE_REMOVED;
    HOST_CHECK(IoCsqInsertIrpEx(&Csq, Irp, NULL, NULL) == STATUS_DEVICE_REMOVED);
    HOST_CHECK(!Irp->CancelRoutine && Completions == 0 && IoCsqRemoveNextIrp(&Csq, NULL) == NULL);
    HOST_CHECK_MSG(!Pending(Irp), "an IRP that the driver refused is marked pending");

    Irp = HostAllocateIrp(1);
    InsertStatus = STATUS_PENDING;
    HOST_CHECK(IoCsqInsertIrpEx(&Csq, Irp, NULL, NULL) == STATUS_PENDING);
    HOST_CHECK_MSG(Irp->CancelRoutine != NULL, "a queued IRP cannot be cancelled");
    HOST_CHECK(Pending(Irp) && IoCsqRemoveNextIrp(&Csq, NULL) == Irp);
}

static VOID TestCancelledBeforeInsert(BOOLEAN WithContext, BOOLEAN DuringInsert)
{
    IO_CSQ_IRP_CONTEXT Context = { 0 }, Dead;
    PIRP Irp;

    memset(&Dead, 0xDD, sizeof(Dead));
    Reset(FALSE);
    Irp = HostAllocateIrp(1);
    Irp->Cancel = !DuringInsert;
    CancelAfterInsert = DuringInsert;
    Owned = WithContext ? &Context : NULL;
    IoCsqInsertIrp(&Csq, Irp, Owned);
    HOST_CHECK(Completions == 1 && Completed == Irp && Removes == 1 && IsListEmpty(&Queue));
    HOST_CHECK_MSG(LockedCompletions == 0, "the IRP was completed with the queue lock held");
    HOST_CHECK(Pending(Irp) && !Irp->CancelRoutine && !DriverContextAtCompletion);
    if (WithContext)
    {
        HOST_CHECK_MSG(!ContextIrpAtCompletion, "the context still names the IRP when it is completed");
        HOST_CHECK_MSG(!memcmp(&Context, &Dead, sizeof(Dead)), "the context was written after the IRP was completed");
    }
}

static VOID TestCancelQueued(BOOLEAN WithContext)
{
    IO_CSQ_IRP_CONTEXT Context = { 0 }, Dead;
    PIRP Irp, Other;

    memset(&Dead, 0xDD, sizeof(Dead));
    Reset(FALSE);
    Irp = HostAllocateIrp(1);
    Other = HostAllocateIrp(1);
    IoCsqInsertIrp(&Csq, Irp, WithContext ? &Context : NULL);
    IoCsqInsertIrp(&Csq, Other, NULL);
    Owned = WithContext ? &Context : NULL;
    WatchContext = WithContext;
    HOST_CHECK(IoCancelIrp(Irp));
    WatchContext = FALSE;
    HOST_CHECK(Completions == 1 && Completed == Irp && LockedCompletions == 0 && Removes == 1);
    if (WithContext)
    {
        HOST_CHECK_MSG(ContextIrpAtLock == Irp, "the context was changed without the queue lock");
        HOST_CHECK(!ContextIrpAtCompletion && !DriverContextAtCompletion && !memcmp(&Context, &Dead, sizeof(Dead)));
    }
    HOST_CHECK(!IoCancelIrp(Irp) && Completions == 1);
    Owned = NULL;
    HOST_CHECK(IoCsqRemoveNextIrp(&Csq, NULL) == Other && IoCsqRemoveNextIrp(&Csq, NULL) == NULL);
}

/* The I/O manager has taken the cancel routine, which waits for the queue lock */
static VOID TestCancelUnderWay(VOID)
{
    IO_CSQ_IRP_CONTEXT Context = { 0 };
    PIRP Irp, Other;
    PDRIVER_CANCEL Routine;

    Reset(FALSE);
    Irp = HostAllocateIrp(1);
    Other = HostAllocateIrp(1);
    IoCsqInsertIrp(&Csq, Irp, &Context);
    IoCsqInsertIrp(&Csq, Other, NULL);
    IoAcquireCancelSpinLock(&Irp->CancelIrql);
    Irp->Cancel = TRUE;
    Routine = IoSetCancelRoutine(Irp, NULL);
    IoReleaseCancelSpinLock(Irp->CancelIrql);
    HOST_CHECK(IoCsqRemoveIrp(&Csq, &Context) == NULL);
    HOST_CHECK(Context.Irp == Irp && Context.Csq == &Csq && Irp->Tail.Overlay.DriverContext[3] == &Context);
    HOST_CHECK(IoCsqRemoveNextIrp(&Csq, NULL) == Other && Removes == 1);
    IoAcquireCancelSpinLock(&Irp->CancelIrql);
    Routine(NULL, Irp);
    HOST_CHECK(Completions == 1 && Completed == Irp && Removes == 2 && Context.Irp == NULL && IsListEmpty(&Queue));
}

int main(void)
{
    TestQueueAndRemove();
    TestInsertStatus();
    TestCancelledBeforeInsert(FALSE, FALSE);
    TestCancelledBeforeInsert(FALSE, TRUE);
    TestCancelledBeforeInsert(TRUE, FALSE);
    TestCancelledBeforeInsert(TRUE, TRUE);
    TestCancelQueued(FALSE);
    TestCancelQueued(TRUE);
    TestCancelUnderWay();
    return HOST_CHECK_DONE();
}
