/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stream request ownership, cancellation and completion
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "stream.h"

PSTREAM_REQUEST
StreamRequest(PCONNECTION_ENDPOINT Owner, PTCP_COMPLETION_ROUTINE Complete, PVOID Context)
{
    PSTREAM_REQUEST Request;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(Complete);
    Request = ExAllocatePoolZero(NonPagedPool, sizeof(*Request), TDI_BUCKET_TAG);
    if (!Request)
        return NULL;
    Request->Work = IoAllocateWorkItem(TCPDeviceObject);
    if (!Request->Work)
    {
        ExFreePoolWithTag(Request, TDI_BUCKET_TAG);
        return NULL;
    }
    ReferenceObject(Owner);
    Request->Owner = Owner;
    Request->Complete = Complete;
    Request->Context = Context;
    return Request;
}

VOID
StreamDiscard(PSTREAM_REQUEST Request)
{
    ASSERT(Request->Work);
    IoFreeWorkItem(Request->Work);
    if (Request->QueueOwner && Request->QueueOwner != Request->Owner)
        DereferenceObject(Request->QueueOwner);
    DereferenceObject(Request->Owner);
    ExFreePoolWithTag(Request, TDI_BUCKET_TAG);
}

static VOID NTAPI
CompleteRequest(PDEVICE_OBJECT Device, PVOID Context)
{
    PSTREAM_REQUEST Request = Context;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Device == TCPDeviceObject);
    ASSERT(Request->Status != STATUS_PENDING);
    Request->Complete(Request->Context, Request->Status, Request->Count);
    StreamDiscard(Request);
}

static VOID NTAPI
CancelRequest(PDEVICE_OBJECT Device, PVOID Context)
{
    PSTREAM_REQUEST Request = Context;
    PCONNECTION_ENDPOINT QueueOwner = Request->QueueOwner;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    LockObject(QueueOwner);
    if (Request->Status == STATUS_PENDING)
    {
        RemoveEntryList(&Request->Link);
        Request->Status = STATUS_CANCELLED;
    }
    UnlockObject(QueueOwner);
    CompleteRequest(Device, Request);
}

static VOID NTAPI
CancelStream(PDEVICE_OBJECT Device, PIRP Irp)
{
    PSTREAM_REQUEST Request = Irp->Tail.Overlay.DriverContext[0];

    UNREFERENCED_PARAMETER(Device);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Request->Context == Irp);
    Irp->Tail.Overlay.DriverContext[0] = Request->SavedContext;
    IoReleaseCancelSpinLock(Irp->CancelIrql);
    IoQueueWorkItem(Request->Work, CancelRequest, DelayedWorkQueue, Request);
}

NTSTATUS
StreamQueue(PCONNECTION_ENDPOINT QueueOwner, PLIST_ENTRY Queue, PSTREAM_REQUEST Request)
{
    PIRP Irp = Request->Context;
    PTRANSPORT_CONTEXT Transport;
    KIRQL Irql;

    ASSERT_TCPIP_OBJECT_LOCKED(QueueOwner);
    ASSERT(!Request->QueueOwner);
    ASSERT(Irp);
    IoAcquireCancelSpinLock(&Irql);
    Transport = IoGetCurrentIrpStackLocation(Irp)->FileObject->FsContext;
    if (Irp->Cancel || !Transport || Transport->CancelIrps)
    {
        IoReleaseCancelSpinLock(Irql);
        return STATUS_CANCELLED;
    }
    ASSERT(!Irp->CancelRoutine);
    if (QueueOwner != Request->Owner)
        ReferenceObject(QueueOwner);
    Request->QueueOwner = QueueOwner;
    Request->Status = STATUS_PENDING;
    Request->SavedContext = Irp->Tail.Overlay.DriverContext[0];
    Irp->Tail.Overlay.DriverContext[0] = Request;
    IoMarkIrpPending(Irp);
    InsertTailList(Queue, &Request->Link);
    IoSetCancelRoutine(Irp, CancelStream);
    IoReleaseCancelSpinLock(Irql);
    return STATUS_PENDING;
}

static VOID
ScheduleCompletion(PVOID Context)
{
    PSTREAM_REQUEST Request = Context;

    IoQueueWorkItem(Request->Work, CompleteRequest, DelayedWorkQueue, Request);
}

VOID
StreamFinish(PSTREAM_REQUEST Request, NTSTATUS Status, ULONG Count)
{
    ASSERT(Status != STATUS_PENDING);
    Request->Status = Status;
    Request->Count = Count;
    if (Request->QueueOwner)
    {
        PIRP Irp = Request->Context;
        PDRIVER_CANCEL Routine;
        KIRQL Irql;

        ASSERT_TCPIP_OBJECT_LOCKED(Request->QueueOwner);
        IoAcquireCancelSpinLock(&Irql);
        Routine = IoSetCancelRoutine(Irp, NULL);
        if (Routine)
        {
            ASSERT(Routine == CancelStream);
            Irp->Tail.Overlay.DriverContext[0] = Request->SavedContext;
        }
        IoReleaseCancelSpinLock(Irql);
        if (!Routine)
            return;
    }
    if (Request->Defer && tcpip_try_callback(ScheduleCompletion, Request) == ERR_OK)
        return;
    ScheduleCompletion(Request);
}

VOID
StreamFlush(PLIST_ENTRY Queue, NTSTATUS Status)
{
    while (!IsListEmpty(Queue))
    {
        PLIST_ENTRY Link = RemoveHeadList(Queue);
        PSTREAM_REQUEST Request = CONTAINING_RECORD(Link, STREAM_REQUEST, Link);

        StreamFinish(Request, Status, 0);
    }
}

VOID
StreamCancelListens(PCONNECTION_ENDPOINT Listener, PCONNECTION_ENDPOINT Target)
{
    PLIST_ENTRY Link, Next;

    ASSERT(LibTCPCoreHeld());
    ASSERT(Listener != Target);
    LockObject(Listener);
    for (Link = Listener->ListenRequest.Flink; Link != &Listener->ListenRequest; Link = Next)
    {
        PSTREAM_REQUEST Request = CONTAINING_RECORD(Link, STREAM_REQUEST, Link);

        Next = Link->Flink;
        if (Request->Owner == Target)
        {
            RemoveEntryList(Link);
            StreamFinish(Request, STATUS_CANCELLED, 0);
        }
    }
    UnlockObject(Listener);
}
