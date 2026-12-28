/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Queues of cancelable IRPs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ksp.h"

static
PIRP
KspIrpFromEntry(
    _In_ PLIST_ENTRY Entry)
{
    return CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);
}

static
PLIST_ENTRY
KspStepQueue(
    _In_ PLIST_ENTRY Entry,
    _In_ KSLIST_ENTRY_LOCATION ListLocation)
{
    return ListLocation == KsListEntryHead ? Entry->Flink : Entry->Blink;
}

/* KsMoveIrpsOnCancelableQueue can give the IRP another lock until the lock it names is held */
static
PKSPIN_LOCK
KspLockQueueOfIrp(
    _In_ PIRP Irp,
    _Out_ PKIRQL OldIrql)
{
    PKSPIN_LOCK SpinLock;

    for (;;)
    {
        SpinLock = ReadPointerAcquire((PVOID volatile *)&KSQUEUE_SPINLOCK_IRP_STORAGE(Irp));
        ASSERT(SpinLock != NULL);
        KeAcquireSpinLock(SpinLock, OldIrql);
        if (ReadPointerNoFence((PVOID volatile *)&KSQUEUE_SPINLOCK_IRP_STORAGE(Irp)) == SpinLock)
            return SpinLock;

        KeReleaseSpinLock(SpinLock, *OldIrql);
    }
}

/* Runs with the queue lock held: the IRP cannot be completed before that lock is released */
static
PDRIVER_CANCEL
KspArmCancelRoutine(
    _In_ PIRP Irp,
    _In_opt_ PDRIVER_CANCEL DriverCancel)
{
    PDRIVER_CANCEL Previous;

    Previous = IoSetCancelRoutine(Irp, DriverCancel != NULL ? DriverCancel : KsCancelRoutine);
    ASSERT(Previous == NULL);
    UNREFERENCED_PARAMETER(Previous);

    return Irp->Cancel ? IoSetCancelRoutine(Irp, NULL) : NULL;
}

static
VOID
KspCallCancelRoutine(
    _In_ PIRP Irp,
    _In_ PDRIVER_CANCEL DriverCancel)
{
    KIRQL CancelIrql;

    ASSERT(Irp->Cancel);
    IoAcquireCancelSpinLock(&CancelIrql);
    Irp->CancelIrql = CancelIrql;
    DriverCancel(IoGetCurrentIrpStackLocation(Irp)->DeviceObject, Irp);
}

VOID
NTAPI
KsCancelRoutine(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PKSPIN_LOCK SpinLock;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    SpinLock = KspLockQueueOfIrp(Irp, &OldIrql);
    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
    KeReleaseSpinLock(SpinLock, OldIrql);
    IoReleaseCancelSpinLock(Irp->CancelIrql);

    /* A cancel routine that set this status completes the IRP itself */
    if (Irp->IoStatus.Status == STATUS_CANCELLED)
        return;
    Irp->IoStatus.Status = STATUS_CANCELLED;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

VOID
NTAPI
KsAddIrpToCancelableQueue(
    _Inout_ PLIST_ENTRY QueueHead,
    _In_ PKSPIN_LOCK SpinLock,
    _In_ PIRP Irp,
    _In_ KSLIST_ENTRY_LOCATION ListLocation,
    _In_opt_ PDRIVER_CANCEL DriverCancel)
{
    PDRIVER_CANCEL Pending;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    KeAcquireSpinLock(SpinLock, &OldIrql);
    KSQUEUE_SPINLOCK_IRP_STORAGE(Irp) = SpinLock;
    if (ListLocation == KsListEntryHead)
        InsertHeadList(QueueHead, &Irp->Tail.Overlay.ListEntry);
    else
        InsertTailList(QueueHead, &Irp->Tail.Overlay.ListEntry);
    Pending = KspArmCancelRoutine(Irp, DriverCancel);
    KeReleaseSpinLock(SpinLock, OldIrql);

    if (Pending != NULL)
        KspCallCancelRoutine(Irp, Pending);
}

VOID
NTAPI
KsReleaseIrpOnCancelableQueue(
    _In_ PIRP Irp,
    _In_opt_ PDRIVER_CANCEL DriverCancel)
{
    PDRIVER_CANCEL Pending;
    PKSPIN_LOCK SpinLock;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    SpinLock = KspLockQueueOfIrp(Irp, &OldIrql);
    Pending = KspArmCancelRoutine(Irp, DriverCancel);
    KeReleaseSpinLock(SpinLock, OldIrql);

    if (Pending != NULL)
        KspCallCancelRoutine(Irp, Pending);
}

PIRP
NTAPI
KsRemoveIrpFromCancelableQueue(
    _Inout_ PLIST_ENTRY QueueHead,
    _In_ PKSPIN_LOCK SpinLock,
    _In_ KSLIST_ENTRY_LOCATION ListLocation,
    _In_ KSIRP_REMOVAL_OPERATION RemovalOperation)
{
    BOOLEAN SingleItem, Unlink;
    PLIST_ENTRY Entry;
    PIRP Irp, Found = NULL;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    SingleItem = RemovalOperation == KsAcquireOnlySingleItem ||
                 RemovalOperation == KsAcquireAndRemoveOnlySingleItem;
    Unlink = RemovalOperation == KsAcquireAndRemove ||
             RemovalOperation == KsAcquireAndRemoveOnlySingleItem;

    KeAcquireSpinLock(SpinLock, &OldIrql);
    for (Entry = KspStepQueue(QueueHead, ListLocation);
         Entry != QueueHead && Found == NULL;
         Entry = SingleItem ? QueueHead : KspStepQueue(Entry, ListLocation))
    {
        Irp = KspIrpFromEntry(Entry);
        if (IoSetCancelRoutine(Irp, NULL) != NULL)
            Found = Irp;
    }
    if (Found != NULL && Unlink)
        RemoveEntryList(&Found->Tail.Overlay.ListEntry);
    KeReleaseSpinLock(SpinLock, OldIrql);

    return Found;
}

VOID
NTAPI
KsRemoveSpecificIrpFromCancelableQueue(
    _In_ PIRP Irp)
{
    PKSPIN_LOCK SpinLock;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    SpinLock = KspLockQueueOfIrp(Irp, &OldIrql);
    ASSERT(Irp->CancelRoutine == NULL);
    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
    KeReleaseSpinLock(SpinLock, OldIrql);
}

NTSTATUS
NTAPI
KsMoveIrpsOnCancelableQueue(
    _Inout_ PLIST_ENTRY SourceList,
    _In_ PKSPIN_LOCK SourceLock,
    _Inout_ PLIST_ENTRY DestinationList,
    _In_opt_ PKSPIN_LOCK DestinationLock,
    _In_ KSLIST_ENTRY_LOCATION ListLocation,
    _In_ PFNKSIRPLISTCALLBACK ListCallback,
    _In_opt_ PVOID Context)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PLIST_ENTRY Entry, Next;
    KIRQL OldIrql;
    PIRP Irp;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(SourceLock != DestinationLock);

    if (DestinationLock != NULL)
    {
        IoAcquireCancelSpinLock(&OldIrql);
        KeAcquireSpinLockAtDpcLevel(SourceLock);
        KeAcquireSpinLockAtDpcLevel(DestinationLock);
    }
    else
    {
        KeAcquireSpinLock(SourceLock, &OldIrql);
    }

    for (Entry = KspStepQueue(SourceList, ListLocation); Entry != SourceList; Entry = Next)
    {
        Next = KspStepQueue(Entry, ListLocation);
        Irp = KspIrpFromEntry(Entry);

        Status = ListCallback(Irp, Context);
        if (Status == STATUS_NO_MATCH)
        {
            Status = STATUS_SUCCESS;
            continue;
        }
        if (Status != STATUS_SUCCESS)
            break;

        RemoveEntryList(Entry);
        if (ListLocation == KsListEntryHead)
            InsertTailList(DestinationList, Entry);
        else
            InsertHeadList(DestinationList, Entry);
        if (DestinationLock != NULL)
            WritePointerRelease((PVOID volatile *)&KSQUEUE_SPINLOCK_IRP_STORAGE(Irp), DestinationLock);
    }
    ListCallback(NULL, Context);

    if (DestinationLock != NULL)
    {
        KeReleaseSpinLockFromDpcLevel(DestinationLock);
        KeReleaseSpinLockFromDpcLevel(SourceLock);
        IoReleaseCancelSpinLock(OldIrql);
    }
    else
    {
        KeReleaseSpinLock(SourceLock, OldIrql);
    }

    return Status;
}

VOID
NTAPI
KsCancelIo(
    _Inout_ PLIST_ENTRY QueueHead,
    _In_ PKSPIN_LOCK SpinLock)
{
    PDRIVER_CANCEL DriverCancel;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    PIRP Irp;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    KeAcquireSpinLock(SpinLock, &OldIrql);
    for (Entry = QueueHead->Flink; Entry != QueueHead; Entry = Entry->Flink)
    {
        Irp = KspIrpFromEntry(Entry);
        if (Irp->Cancel)
            continue;

        Irp->Cancel = TRUE;
        DriverCancel = IoSetCancelRoutine(Irp, NULL);
        if (DriverCancel == NULL)
            continue;

        KeReleaseSpinLock(SpinLock, OldIrql);
        KspCallCancelRoutine(Irp, DriverCancel);
        KeAcquireSpinLock(SpinLock, &OldIrql);
        Entry = QueueHead;
    }
    KeReleaseSpinLock(SpinLock, OldIrql);
}
