/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Contract of the queues of cancelable IRPs of ks.sys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <ks.h>

#define QUEUE_IRPS 4

typedef struct _QUEUE_IRP
{
    PIRP Irp;
    ULONG Completions;
    NTSTATUS Status;
} QUEUE_IRP, *PQUEUE_IRP;

typedef struct _QUEUE_MOVE
{
    PIRP Skip;
    PIRP Stop;
    NTSTATUS StopStatus;
    ULONG Calls;
    ULONG NullCalls;
    PIRP Seen[QUEUE_IRPS];
    KIRQL Irql;
} QUEUE_MOVE, *PQUEUE_MOVE;

static DEVICE_OBJECT QueueDevice;
static ULONG QueueCancelCalls;
static PDEVICE_OBJECT QueueCancelDevice;
static KIRQL QueueCancelIrql;

static
NTSTATUS
NTAPI
QueueCompletion(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    PQUEUE_IRP Item = Context;

    UNREFERENCED_PARAMETER(DeviceObject);

    Item->Completions++;
    Item->Status = Irp->IoStatus.Status;
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
VOID
NTAPI
QueueCancel(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    KIRQL OldIrql;

    QueueCancelCalls++;
    QueueCancelDevice = DeviceObject;
    QueueCancelIrql = KeGetCurrentIrql();

    KeAcquireSpinLock(KSQUEUE_SPINLOCK_IRP_STORAGE(Irp), &OldIrql);
    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
    KeReleaseSpinLock(KSQUEUE_SPINLOCK_IRP_STORAGE(Irp), OldIrql);
    IoReleaseCancelSpinLock(Irp->CancelIrql);

    Irp->IoStatus.Status = STATUS_REQUEST_ABORTED;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static
NTSTATUS
NTAPI
QueueMove(
    _In_ PIRP Irp,
    _In_ PVOID Context)
{
    PQUEUE_MOVE Move = Context;

    Move->Irql = KeGetCurrentIrql();
    if (Irp == NULL)
    {
        Move->NullCalls++;
        return STATUS_SUCCESS;
    }
    if (Move->Calls < QUEUE_IRPS)
        Move->Seen[Move->Calls] = Irp;
    Move->Calls++;
    if (Irp == Move->Stop)
        return Move->StopStatus;
    return Irp == Move->Skip ? STATUS_NO_MATCH : STATUS_SUCCESS;
}

static
BOOLEAN
QueueAllocate(
    _Out_writes_(QUEUE_IRPS) PQUEUE_IRP Items)
{
    ULONG i;

    RtlZeroMemory(Items, QUEUE_IRPS * sizeof(*Items));
    for (i = 0; i < QUEUE_IRPS; i++)
    {
        Items[i].Irp = IoAllocateIrp(2, FALSE);
        if (Items[i].Irp == NULL)
            return FALSE;
        IoSetNextIrpStackLocation(Items[i].Irp);
        IoSetCompletionRoutine(Items[i].Irp, QueueCompletion, &Items[i], TRUE, TRUE, TRUE);
        IoGetNextIrpStackLocation(Items[i].Irp)->DeviceObject = &QueueDevice;
        IoSetNextIrpStackLocation(Items[i].Irp);
    }
    return TRUE;
}

static
VOID
QueueFree(
    _Inout_updates_(QUEUE_IRPS) PQUEUE_IRP Items)
{
    ULONG i;

    for (i = 0; i < QUEUE_IRPS; i++)
    {
        if (Items[i].Irp == NULL)
            continue;

        /* A request that nobody has completed is still at the place where the queue got it */
        while (Items[i].Irp->CurrentLocation <= Items[i].Irp->StackCount)
            IoSkipCurrentIrpStackLocation(Items[i].Irp);
        IoFreeIrp(Items[i].Irp);
    }
}

static
PIRP
QueueAt(
    _In_ PLIST_ENTRY Head,
    _In_ ULONG Index)
{
    PLIST_ENTRY Entry = Head->Flink;

    while (Entry != Head && Index-- != 0)
        Entry = Entry->Flink;
    return Entry == Head ? NULL : CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);
}

static
VOID
TestAcquire(VOID)
{
    QUEUE_IRP Items[QUEUE_IRPS];
    KSPIN_LOCK Lock;
    LIST_ENTRY Queue;
    PIRP A, B, C;

    if (skip(QueueAllocate(Items), "No IRPs\n"))
    {
        QueueFree(Items);
        return;
    }
    A = Items[0].Irp;
    B = Items[1].Irp;
    C = Items[2].Irp;
    InitializeListHead(&Queue);
    KeInitializeSpinLock(&Lock);

    ok_eq_pointer(KsRemoveIrpFromCancelableQueue(&Queue, &Lock, KsListEntryHead, KsAcquireOnly), NULL);

    KsAddIrpToCancelableQueue(&Queue, &Lock, A, KsListEntryTail, NULL);
    KsAddIrpToCancelableQueue(&Queue, &Lock, B, KsListEntryTail, NULL);
    KsAddIrpToCancelableQueue(&Queue, &Lock, C, KsListEntryHead, NULL);
    ok_irql(PASSIVE_LEVEL);
    ok_eq_pointer(QueueAt(&Queue, 0), C);
    ok_eq_pointer(QueueAt(&Queue, 1), A);
    ok_eq_pointer(QueueAt(&Queue, 2), B);
    ok_eq_pointer(QueueAt(&Queue, 3), NULL);
    ok_eq_pointer(KSQUEUE_SPINLOCK_IRP_STORAGE(A), &Lock);
    ok(A->CancelRoutine != NULL, "A queued IRP has no cancel routine\n");

    /* An acquired IRP keeps its place and loses its cancel routine */
    ok_eq_pointer(KsRemoveIrpFromCancelableQueue(&Queue, &Lock, KsListEntryHead, KsAcquireOnly), C);
    ok_eq_pointer(C->CancelRoutine, NULL);
    ok_eq_pointer(QueueAt(&Queue, 0), C);

    /* The search goes on past it, unless the caller wants a single item */
    ok_eq_pointer(KsRemoveIrpFromCancelableQueue(&Queue, &Lock, KsListEntryHead, KsAcquireOnlySingleItem), NULL);
    ok_eq_pointer(KsRemoveIrpFromCancelableQueue(&Queue, &Lock, KsListEntryHead, KsAcquireAndRemoveOnlySingleItem), NULL);
    ok_eq_pointer(KsRemoveIrpFromCancelableQueue(&Queue, &Lock, KsListEntryHead, KsAcquireOnly), A);

    KsReleaseIrpOnCancelableQueue(C, NULL);
    ok(C->CancelRoutine != NULL, "A released IRP has no cancel routine\n");
    ok_eq_pointer(KsRemoveIrpFromCancelableQueue(&Queue, &Lock, KsListEntryHead, KsAcquireOnlySingleItem), C);
    KsRemoveSpecificIrpFromCancelableQueue(C);
    ok_eq_pointer(QueueAt(&Queue, 0), A);
    ok_eq_pointer(QueueAt(&Queue, 1), B);

    ok_eq_pointer(KsRemoveIrpFromCancelableQueue(&Queue, &Lock, KsListEntryTail, KsAcquireAndRemove), B);
    ok_eq_pointer(B->CancelRoutine, NULL);
    ok_eq_pointer(QueueAt(&Queue, 1), NULL);
    ok_eq_pointer(KsRemoveIrpFromCancelableQueue(&Queue, &Lock, KsListEntryTail, KsAcquireAndRemove), NULL);
    KsRemoveSpecificIrpFromCancelableQueue(A);
    ok_bool_true(IsListEmpty(&Queue), "Queue empty");
    ok_eq_ulong(Items[0].Completions + Items[1].Completions + Items[2].Completions, 0UL);

    QueueFree(Items);
}

static
VOID
TestCancel(VOID)
{
    QUEUE_IRP Items[QUEUE_IRPS];
    KSPIN_LOCK Lock;
    LIST_ENTRY Queue;
    PIRP A, B, C, D;

    if (skip(QueueAllocate(Items), "No IRPs\n"))
    {
        QueueFree(Items);
        return;
    }
    A = Items[0].Irp;
    B = Items[1].Irp;
    C = Items[2].Irp;
    D = Items[3].Irp;
    InitializeListHead(&Queue);
    KeInitializeSpinLock(&Lock);

    KsAddIrpToCancelableQueue(&Queue, &Lock, A, KsListEntryTail, NULL);
    ok_bool_true(IoCancelIrp(A), "Canceling a queued IRP");
    ok_irql(PASSIVE_LEVEL);
    ok_eq_ulong(Items[0].Completions, 1UL);
    ok_eq_hex(Items[0].Status, STATUS_CANCELLED);
    ok_bool_true(IsListEmpty(&Queue), "Queue empty");

    /* An IRP canceled before it is queued goes to the routine of the driver */
    QueueCancelCalls = 0;
    ok_bool_false(IoCancelIrp(B), "Canceling an IRP without a routine");
    KsAddIrpToCancelableQueue(&Queue, &Lock, B, KsListEntryTail, QueueCancel);
    ok_irql(PASSIVE_LEVEL);
    ok_eq_ulong(QueueCancelCalls, 1UL);
    ok_eq_pointer(QueueCancelDevice, &QueueDevice);
    ok_eq_uint(QueueCancelIrql, DISPATCH_LEVEL);
    ok_eq_ulong(Items[1].Completions, 1UL);
    ok_eq_hex(Items[1].Status, STATUS_REQUEST_ABORTED);
    ok_bool_true(IsListEmpty(&Queue), "Queue empty");

    /* An IRP canceled while acquired completes when it is released */
    KsAddIrpToCancelableQueue(&Queue, &Lock, C, KsListEntryTail, NULL);
    ok_eq_pointer(KsRemoveIrpFromCancelableQueue(&Queue, &Lock, KsListEntryHead, KsAcquireOnly), C);
    ok_bool_false(IoCancelIrp(C), "Canceling an acquired IRP");
    ok_eq_ulong(Items[2].Completions, 0UL);
    KsReleaseIrpOnCancelableQueue(C, NULL);
    ok_irql(PASSIVE_LEVEL);
    ok_eq_ulong(Items[2].Completions, 1UL);
    ok_eq_hex(Items[2].Status, STATUS_CANCELLED);
    ok_bool_true(IsListEmpty(&Queue), "Queue empty");

    KsAddIrpToCancelableQueue(&Queue, &Lock, D, KsListEntryTail, NULL);
    ok_eq_pointer(KsRemoveIrpFromCancelableQueue(&Queue, &Lock, KsListEntryHead, KsAcquireAndRemove), D);

    QueueFree(Items);
}

static
VOID
TestCancelIo(VOID)
{
    QUEUE_IRP Items[QUEUE_IRPS];
    KSPIN_LOCK Lock;
    LIST_ENTRY Queue;
    ULONG i;

    if (skip(QueueAllocate(Items), "No IRPs\n"))
    {
        QueueFree(Items);
        return;
    }
    InitializeListHead(&Queue);
    KeInitializeSpinLock(&Lock);

    KsCancelIo(&Queue, &Lock);
    ok_irql(PASSIVE_LEVEL);

    for (i = 0; i < QUEUE_IRPS; i++)
        KsAddIrpToCancelableQueue(&Queue, &Lock, Items[i].Irp, KsListEntryTail, NULL);
    ok_eq_pointer(KsRemoveIrpFromCancelableQueue(&Queue, &Lock, KsListEntryHead, KsAcquireOnly), Items[0].Irp);

    /* The IRP without a routine is only marked and stays queued */
    KsCancelIo(&Queue, &Lock);
    ok_irql(PASSIVE_LEVEL);
    ok_eq_pointer(QueueAt(&Queue, 0), Items[0].Irp);
    ok_eq_pointer(QueueAt(&Queue, 1), NULL);
    ok_eq_uint(Items[0].Irp->Cancel, TRUE);
    ok_eq_ulong(Items[0].Completions, 0UL);
    for (i = 1; i < QUEUE_IRPS; i++)
    {
        ok_eq_ulong(Items[i].Completions, 1UL);
        ok_eq_hex(Items[i].Status, STATUS_CANCELLED);
    }
    KsRemoveSpecificIrpFromCancelableQueue(Items[0].Irp);
    ok_bool_true(IsListEmpty(&Queue), "Queue empty");

    QueueFree(Items);
}

static
VOID
TestMove(VOID)
{
    QUEUE_IRP Items[QUEUE_IRPS];
    LIST_ENTRY Source, Destination;
    KSPIN_LOCK SourceLock, DestinationLock;
    QUEUE_MOVE Move;
    NTSTATUS Status;
    ULONG i;

    if (skip(QueueAllocate(Items), "No IRPs\n"))
    {
        QueueFree(Items);
        return;
    }
    InitializeListHead(&Source);
    InitializeListHead(&Destination);
    KeInitializeSpinLock(&SourceLock);
    KeInitializeSpinLock(&DestinationLock);

    RtlZeroMemory(&Move, sizeof(Move));
    Status = KsMoveIrpsOnCancelableQueue(&Source, &SourceLock, &Destination, &DestinationLock, KsListEntryHead, QueueMove, &Move);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Move.Calls, 0UL);
    ok_eq_ulong(Move.NullCalls, 1UL);
    ok_eq_uint(Move.Irql, DISPATCH_LEVEL);

    for (i = 0; i < QUEUE_IRPS; i++)
        KsAddIrpToCancelableQueue(&Source, &SourceLock, Items[i].Irp, KsListEntryTail, NULL);

    /* From the head, the order is kept and the IRP takes the lock of its new queue */
    RtlZeroMemory(&Move, sizeof(Move));
    Move.Skip = Items[1].Irp;
    Status = KsMoveIrpsOnCancelableQueue(&Source, &SourceLock, &Destination, &DestinationLock, KsListEntryHead, QueueMove, &Move);
    ok_irql(PASSIVE_LEVEL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Move.Calls, (ULONG)QUEUE_IRPS);
    ok_eq_ulong(Move.NullCalls, 1UL);
    ok_eq_pointer(Move.Seen[0], Items[0].Irp);
    ok_eq_pointer(Move.Seen[3], Items[3].Irp);
    ok_eq_pointer(QueueAt(&Source, 0), Items[1].Irp);
    ok_eq_pointer(QueueAt(&Source, 1), NULL);
    ok_eq_pointer(QueueAt(&Destination, 0), Items[0].Irp);
    ok_eq_pointer(QueueAt(&Destination, 1), Items[2].Irp);
    ok_eq_pointer(QueueAt(&Destination, 2), Items[3].Irp);
    ok_eq_pointer(KSQUEUE_SPINLOCK_IRP_STORAGE(Items[0].Irp), &DestinationLock);
    ok_eq_pointer(KSQUEUE_SPINLOCK_IRP_STORAGE(Items[1].Irp), &SourceLock);

    /* From the tail, the callback ends the walk and its status is returned */
    RtlZeroMemory(&Move, sizeof(Move));
    Move.Stop = Items[0].Irp;
    Move.StopStatus = STATUS_UNSUCCESSFUL;
    Status = KsMoveIrpsOnCancelableQueue(&Destination, &DestinationLock, &Source, &SourceLock, KsListEntryTail, QueueMove, &Move);
    ok_irql(PASSIVE_LEVEL);
    ok_eq_hex(Status, STATUS_UNSUCCESSFUL);
    ok_eq_ulong(Move.Calls, 3UL);
    ok_eq_ulong(Move.NullCalls, 1UL);
    ok_eq_pointer(Move.Seen[0], Items[3].Irp);
    ok_eq_pointer(QueueAt(&Destination, 0), Items[0].Irp);
    ok_eq_pointer(QueueAt(&Destination, 1), NULL);
    ok_eq_pointer(QueueAt(&Source, 0), Items[2].Irp);
    ok_eq_pointer(QueueAt(&Source, 1), Items[3].Irp);
    ok_eq_pointer(QueueAt(&Source, 2), Items[1].Irp);

    /* A moved IRP is canceled on its new queue */
    ok_bool_true(IoCancelIrp(Items[3].Irp), "Canceling a moved IRP");
    ok_eq_ulong(Items[3].Completions, 1UL);
    ok_eq_pointer(QueueAt(&Source, 1), Items[1].Irp);

    KsCancelIo(&Source, &SourceLock);
    KsCancelIo(&Destination, &DestinationLock);
    for (i = 0; i < QUEUE_IRPS; i++)
        ok_eq_ulong(Items[i].Completions, 1UL);
    ok_bool_true(IsListEmpty(&Source), "Source empty");
    ok_bool_true(IsListEmpty(&Destination), "Destination empty");

    QueueFree(Items);
}

/* A driver's cancel routine can let KsCancelRoutine take the IRP off its queue and complete it itself */
static
VOID
TestCancelRoutine(VOID)
{
    QUEUE_IRP Items[QUEUE_IRPS];
    KSPIN_LOCK Lock;
    LIST_ENTRY Queue;
    KIRQL OldIrql;
    ULONG i;

    if (!QueueAllocate(Items))
    {
        QueueFree(Items);
        return;
    }
    KeInitializeSpinLock(&Lock);
    InitializeListHead(&Queue);
    for (i = 0; i < 2; i++)
    {
        KsAddIrpToCancelableQueue(&Queue, &Lock, Items[i].Irp, KsListEntryTail, NULL);
        Items[i].Irp->IoStatus.Status = i == 0 ? STATUS_CANCELLED : STATUS_PENDING;
        IoAcquireCancelSpinLock(&OldIrql);
        Items[i].Irp->CancelIrql = OldIrql;
        IoSetCancelRoutine(Items[i].Irp, NULL);
        KsCancelRoutine(&QueueDevice, Items[i].Irp);
        ok_irql(PASSIVE_LEVEL);
        ok_bool_true(IsListEmpty(&Queue), "Queue empty");
        ok_eq_ulong(Items[i].Completions, i);
    }
    ok_eq_hex(Items[1].Status, STATUS_CANCELLED);
    QueueFree(Items);
}

START_TEST(KsIrpQueue)
{
    TestCancelRoutine();
    TestAcquire();
    TestCancel();
    TestCancelIo();
    TestMove();
}
