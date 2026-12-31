/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS kernel
 * FILE:             drivers/net/afd/afd/listen.c
 * PURPOSE:          Ancillary functions driver
 * PROGRAMMER:       Art Yerkes (ayerkes@speakeasy.net)
 * UPDATE HISTORY:
 * 20040708 Created
 * COPYRIGHT:        Copyright 2026 LiberNT
 */

#include "afd.h"
#include "accept.h"
#include "endpoint.h"

static IO_COMPLETION_ROUTINE ListenComplete;

PAFD_TDI_OBJECT_QELT
AfdFindConnection(PAFD_FCB FCB, ULONG Number)
{
    PAFD_TDI_OBJECT_QELT Connection;
    PLIST_ENTRY Entry;

    for (Entry = FCB->PendingConnections.Flink; Entry != &FCB->PendingConnections; Entry = Entry->Flink)
    {
        Connection = CONTAINING_RECORD(Entry, AFD_TDI_OBJECT_QELT, ListEntry);
        if (Connection->Seq == Number)
            return Connection;
    }
    return NULL;
}

/* A socket that has taken the connection keeps its files */
VOID
AfdFreeQueuedConnection(PAFD_TDI_OBJECT_QELT Connection, BOOLEAN CloseConnection)
{
    if (CloseConnection)
        AfdCloseConnection(&Connection->Object);
    ExFreePoolWithTag(Connection->ConnInfo, TAG_AFD_TDI_CONNECTION_INFORMATION);
    ExFreePoolWithTag(Connection, TAG_AFD_ACCEPT_QUEUE);
}

VOID
AfdDropConnection(PAFD_TDI_OBJECT_QELT Connection)
{
    RemoveEntryList(&Connection->ListEntry);
    AfdFreeQueuedConnection(Connection, TRUE);
}

/* After every change of the queue */
VOID
AfdReportConnections(PAFD_FCB FCB)
{
    if (IsListEmpty(&FCB->PendingConnections))
    {
        FCB->PollState &= ~AFD_EVENT_ACCEPT;
        return;
    }
    FCB->PollState |= AFD_EVENT_ACCEPT;
    FCB->PollStatus[FD_ACCEPT_BIT] = STATUS_SUCCESS;
    PollReeval(FCB->DeviceExt, FCB->FileObject);
}

/* The transport gets one connection at a time, which waits there for a peer */
static NTSTATUS
AfdAwaitPeer(PAFD_FCB FCB)
{
    const ULONG Type = FCB->LocalAddress->Address[0].AddressType;
    NTSTATUS Status;

    Status = WarmSocketForConnection(FCB);
    if (NT_SUCCESS(Status))
        Status = TdiBuildNullConnectionInfoInPlace(FCB->ListenIrp.ConnectionCallInfo, Type);
    if (NT_SUCCESS(Status))
        Status = TdiBuildNullConnectionInfoInPlace(FCB->ListenIrp.ConnectionReturnInfo, Type);
    if (NT_SUCCESS(Status))
        Status = TdiListen(&FCB->ListenIrp.InFlightRequest, FCB->Connection.Object, &FCB->ListenIrp.ConnectionCallInfo,
                           &FCB->ListenIrp.ConnectionReturnInfo, ListenComplete, FCB);
    if (!NT_SUCCESS(Status))
        AfdCloseConnection(&FCB->Connection);
    return Status;
}

/* The connection that waited for a peer has got one. Without memory for it the peer is refused */
static VOID
AfdQueueConnection(PAFD_FCB FCB)
{
    PAFD_TDI_OBJECT_QELT Connection = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Connection), TAG_AFD_ACCEPT_QUEUE);

    if (Connection && !NT_SUCCESS(TdiBuildConnectionInfo(&Connection->ConnInfo, FCB->ListenIrp.ConnectionReturnInfo->RemoteAddress)))
    {
        ExFreePoolWithTag(Connection, TAG_AFD_ACCEPT_QUEUE);
        Connection = NULL;
    }
    if (!Connection)
    {
        AfdCloseConnection(&FCB->Connection);
        return;
    }
    Connection->Seq = FCB->ConnSeq++;
    Connection->Object = FCB->Connection;
    FCB->Connection.Object = NULL;
    FCB->Connection.Handle = INVALID_HANDLE_VALUE;
    InsertTailList(&FCB->PendingConnections, &Connection->ListEntry);
}

static NTSTATUS NTAPI
ListenComplete(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    PAFD_FCB FCB = Context;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (!SocketAcquireStateLock(FCB))
        return STATUS_FILE_CLOSED;

    ASSERT(FCB->ListenIrp.InFlightRequest == Irp);
    FCB->ListenIrp.InFlightRequest = NULL;

    /* FIXME: after a listen that failed, here or in the transport, no peer can connect to the socket any more */
    if (FCB->SharedData.State == SOCKET_STATE_LISTENING && NT_SUCCESS(Irp->IoStatus.Status))
    {
        AfdQueueConnection(FCB);
        AfdServeWaitingAccepts(FCB);
        (void)AfdAwaitPeer(FCB);
        AfdReportConnections(FCB);
    }
    AfdSignalTdiRundown(FCB);
    SocketStateUnlock(FCB);
    return STATUS_SUCCESS;
}

/* A program's request, which it may change or take away while it is read */
static NTSTATUS
AfdReadRequest(PIRP Irp, PIO_STACK_LOCATION IrpSp, PVOID Request, ULONG Length)
{
    NTSTATUS Status = STATUS_SUCCESS;

    if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < Length)
        return STATUS_INVALID_PARAMETER;
    if (!IrpSp->Parameters.DeviceIoControl.Type3InputBuffer)
        return STATUS_ACCESS_VIOLATION;
    _SEH2_TRY
    {
        if (Irp->RequestorMode != KernelMode)
            ProbeForRead(IrpSp->Parameters.DeviceIoControl.Type3InputBuffer, Length, sizeof(UCHAR));
        RtlCopyMemory(Request, IrpSp->Parameters.DeviceIoControl.Type3InputBuffer, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

NTSTATUS
AfdListenSocket(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    AFD_LISTEN_DATA Request;
    NTSTATUS Status;
    ULONG Type;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);

    Status = AfdReadRequest(Irp, IrpSp, &Request, sizeof(Request));
    if (NT_SUCCESS(Status) && FCB->SharedData.State != SOCKET_STATE_BOUND)
        Status = STATUS_INVALID_PARAMETER;
    if (!NT_SUCCESS(Status))
        return UnlockAndMaybeComplete(FCB, Status, Irp, 0);

    /* TODO: the backlog of the request does not limit the queue */
    FCB->DelayedAccept = Request.UseDelayedAcceptance;
    Type = FCB->LocalAddress->Address[0].AddressType;
    if (!FCB->ListenIrp.ConnectionCallInfo)
        Status = TdiBuildNullConnectionInfo(&FCB->ListenIrp.ConnectionCallInfo, Type);
    if (NT_SUCCESS(Status) && !FCB->ListenIrp.ConnectionReturnInfo)
        Status = TdiBuildNullConnectionInfo(&FCB->ListenIrp.ConnectionReturnInfo, Type);
    if (NT_SUCCESS(Status))
    {
        FCB->SharedData.State = SOCKET_STATE_LISTENING;
        Status = AfdAwaitPeer(FCB);
        if (!NT_SUCCESS(Status))
            FCB->SharedData.State = SOCKET_STATE_BOUND;
    }
    return UnlockAndMaybeComplete(FCB, NT_SUCCESS(Status) ? STATUS_SUCCESS : Status, Irp, 0);
}

/* What the program answers to a connection it was told of: it is refused, or stays for the next accept */
NTSTATUS
AfdDeferAccept(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    PAFD_TDI_OBJECT_QELT Connection;
    AFD_DEFER_ACCEPT_DATA Request;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);

    Status = AfdReadRequest(Irp, IrpSp, &Request, sizeof(Request));
    if (NT_SUCCESS(Status))
    {
        Connection = AfdFindConnection(FCB, Request.SequenceNumber);
        if (!Connection)
            Status = STATUS_INVALID_PARAMETER;
        else if (Request.RejectConnection)
        {
            AfdDropConnection(Connection);
            AfdReportConnections(FCB);
        }
    }
    return UnlockAndMaybeComplete(FCB, Status, Irp, 0);
}
