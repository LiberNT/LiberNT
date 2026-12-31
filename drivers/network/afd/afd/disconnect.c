/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     End a connection: gracefully behind the data that was accepted, or by giving it up
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "connection.h"
#include "endpoint.h"
#include "receive.h"

/* How long a peer may take to accept the data that a closed socket still has for it */
#define AFD_DRAIN_TIMEOUT (-120LL * 10000000)

static IO_COMPLETION_ROUTINE AfdEndSent, AfdAbortSent;

static BOOLEAN
AfdSendsLeft(PAFD_FCB FCB)
{
    return FCB->SendIrp.InFlightRequest || !IsListEmpty(&FCB->PendingIrpList[FUNCTION_SEND]);
}

static BOOLEAN
AfdHasUnreadData(PAFD_FCB FCB)
{
    return FCB->Recv.Content != FCB->Recv.BytesUsed || FCB->OobLength;
}

/* A closed socket stays until the peer has its data and the end */
static VOID
AfdKeepSocket(PAFD_FCB FCB)
{
    if (!FCB->BackgroundDisconnect)
    {
        FCB->BackgroundDisconnect = TRUE;
        ObReferenceObject(FCB->FileObject);
    }
}

static VOID
AfdReleaseSocket(PAFD_FCB FCB)
{
    if (FCB->BackgroundDisconnect)
    {
        FCB->BackgroundDisconnect = FALSE;
        ObDereferenceObjectDeferDelete(FCB->FileObject);
    }
}

/* The timer has a reference of its own to the socket, which goes to the worker when the time is over */
static VOID
AfdDropDeadline(PAFD_FCB FCB)
{
    if (KeCancelTimer(&FCB->DisconnectTimer) || KeRemoveQueueDpc(&FCB->DisconnectDpc))
        ObDereferenceObjectDeferDelete(FCB->FileObject);
}

static VOID
AfdSetDeadline(PAFD_FCB FCB, LARGE_INTEGER DueTime)
{
    AfdDropDeadline(FCB);
    ObReferenceObject(FCB->FileObject);
    KeSetTimer(&FCB->DisconnectTimer, DueTime, &FCB->DisconnectDpc);
}

static VOID
AfdFinishEnd(PAFD_FCB FCB, NTSTATUS Status)
{
    FCB->DisconnectPending = FALSE;
    AfdDropDeadline(FCB);
    AfdEndWaiting(FCB, FUNCTION_DISCONNECT, Status);
    AfdReleaseSocket(FCB);
}

/* All data in front of the end is with the transport */
static NTSTATUS
AfdSendEnd(PAFD_FCB FCB)
{
    NTSTATUS Status;

    ASSERT(FCB->DisconnectPending && !AfdSendsLeft(FCB) && !FCB->DisconnectIrp.InFlightRequest);

    if (AfdStreamBroken(FCB))
    {
        Status = FCB->PollStatus[FD_CLOSE_BIT];
    }
    else
    {
        AfdOfferDisconnectBytes(FCB);
        Status = TdiDisconnect(&FCB->DisconnectIrp.InFlightRequest, FCB->Connection.Object, &FCB->DisconnectTimeout,
                               TDI_DISCONNECT_RELEASE, AfdEndSent, FCB, FCB->ConnectCallInfo, FCB->ConnectReturnInfo);
    }
    if (Status != STATUS_PENDING)
        AfdFinishEnd(FCB, Status);
    return Status;
}

static VOID
AfdSendAbort(PAFD_FCB FCB)
{
    ASSERT(!FCB->DisconnectIrp.InFlightRequest);

    /* FIXME: without memory for the request the peer learns of it only when the socket is closed */
    AfdOfferDisconnectBytes(FCB);
    (void)TdiDisconnect(&FCB->DisconnectIrp.InFlightRequest, FCB->Connection.Object, &FCB->DisconnectTimeout, TDI_DISCONNECT_ABORT,
                        AfdAbortSent, FCB, FCB->ConnectCallInfo, FCB->ConnectReturnInfo);
    AfdReleaseSocket(FCB);
}

static NTSTATUS NTAPI
AfdEndSent(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    PAFD_FCB FCB = Context;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (!SocketAcquireStateLock(FCB))
        return STATUS_FILE_CLOSED;

    ASSERT(FCB->DisconnectIrp.InFlightRequest == Irp);
    FCB->DisconnectIrp.InFlightRequest = NULL;

    if (FCB->SharedData.State == SOCKET_STATE_CLOSED)
    {
        AfdSignalTdiRundown(FCB);
    }
    else if (AfdHasAborted(FCB))
    {
        AfdSendAbort(FCB);
    }
    else
    {
        if (NT_SUCCESS(Irp->IoStatus.Status))
            AfdTakeDisconnectBytes(FCB);
        AfdFinishEnd(FCB, Irp->IoStatus.Status);
    }
    SocketStateUnlock(FCB);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
AfdAbortSent(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    PAFD_FCB FCB = Context;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (!SocketAcquireStateLock(FCB))
        return STATUS_FILE_CLOSED;

    ASSERT(FCB->DisconnectIrp.InFlightRequest == Irp);
    FCB->DisconnectIrp.InFlightRequest = NULL;
    AfdSignalTdiRundown(FCB);
    SocketStateUnlock(FCB);
    return STATUS_SUCCESS;
}

static VOID
AfdReportWritable(PAFD_FCB FCB)
{
    FCB->PollState |= AFD_EVENT_SEND;
    FCB->PollStatus[FD_WRITE_BIT] = STATUS_SUCCESS;
    PollReeval(FCB->DeviceExt, FCB->FileObject);
}

static VOID
AfdReportAbort(PAFD_FCB FCB)
{
    FCB->LastReceiveStatus = FCB->PollStatus[FD_CLOSE_BIT] = STATUS_CONNECTION_ABORTED;
    FCB->PollState &= ~(AFD_EVENT_RECEIVE | AFD_EVENT_OOB_RECEIVE);
    FCB->PollState |= AFD_EVENT_ABORT;
    AfdReportWritable(FCB);
}

/* This side gives the connection up. Everything that waits on it ends, and later calls get the reason */
VOID
AfdAbortConnection(PAFD_FCB FCB, BOOLEAN TellPeer)
{
    FCB->DisconnectFlags = TDI_DISCONNECT_ABORT;
    FCB->DisconnectPending = FALSE;
    AfdDropDeadline(FCB);
    FCB->ReceiveShutdown = FCB->SendClosed = FALSE;
    FCB->Recv.Content = FCB->Recv.BytesUsed = FCB->OobLength = 0;
    AfdReportAbort(FCB);

    AfdFailWaiting(FCB, FUNCTION_RECV, STATUS_CONNECTION_ABORTED);
    AfdFailWaiting(FCB, FUNCTION_RECV_OOB, STATUS_LOCAL_DISCONNECT);
    AfdEndWaiting(FCB, FUNCTION_SEND, STATUS_LOCAL_DISCONNECT);
    AfdEndWaiting(FCB, FUNCTION_DISCONNECT, STATUS_CANCELLED);

    /* The transport takes one request at a time, the abort follows when it has given the graceful end back */
    if (FCB->DisconnectIrp.InFlightRequest)
    {
        if (FCB->CleanedUp)
            AfdKeepSocket(FCB);
        IoCancelIrp(FCB->DisconnectIrp.InFlightRequest);
    }
    else if (TellPeer)
    {
        AfdSendAbort(FCB);
    }
}

/* Data came for a connection that this side has given up, so its peer does not know that yet */
VOID
AfdRefuseData(PAFD_FCB FCB)
{
    if (!FCB->DisconnectIrp.InFlightRequest)
        AfdSendAbort(FCB);
}

/* Called whenever a send has come back and none follows it */
VOID
RetryDisconnectCompletion(PAFD_FCB FCB)
{
    if (FCB->SharedData.State == SOCKET_STATE_CLOSED)
        return;

    /* A send that the transport gives back does not say why this side has given up */
    if (AfdHasAborted(FCB))
    {
        AfdReportAbort(FCB);
        return;
    }
    if (AfdSendsLeft(FCB) || !FCB->SendClosed)
        return;

    AfdReportWritable(FCB);
    if (FCB->DisconnectPending)
        (void)AfdSendEnd(FCB);
}

/* The time that a caller wanted to wait is over, or that of a closed socket */
static IO_WORKITEM_ROUTINE AfdDrainTimeoutWorker;
static VOID NTAPI
AfdDrainTimeoutWorker(PDEVICE_OBJECT DeviceObject, PVOID Context)
{
    PAFD_FCB FCB = Context;
    PFILE_OBJECT FileObject = FCB->FileObject;

    UNREFERENCED_PARAMETER(DeviceObject);

    InterlockedExchange(&FCB->DisconnectWorkerActive, 0);
    if (SocketAcquireStateLock(FCB))
    {
        /* The timer may have been set anew since */
        if (FCB->DisconnectPending && KeReadStateTimer(&FCB->DisconnectTimer))
        {
            if (FCB->CleanedUp)
                AfdAbortConnection(FCB, TRUE);
            else
                AfdEndWaiting(FCB, FUNCTION_DISCONNECT, STATUS_SUCCESS);
        }
        SocketStateUnlock(FCB);
    }
    ObDereferenceObjectDeferDelete(FileObject);
}

VOID NTAPI
AfdDrainTimeout(PKDPC Dpc, PVOID DeferredContext, PVOID SystemArgument1, PVOID SystemArgument2)
{
    PAFD_FCB FCB = DeferredContext;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    /* The worker that is queued already will see it */
    if (InterlockedExchange(&FCB->DisconnectWorkerActive, 1))
        ObDereferenceObjectDeferDelete(FCB->FileObject);
    else
        IoQueueWorkItem(FCB->DisconnectWorkItem, AfdDrainTimeoutWorker, DelayedWorkQueue, FCB);
}

static VOID
AfdStopReceiving(PAFD_FCB FCB)
{
    if (AfdHasAborted(FCB))
        return;

    /* The peer must learn that data is lost. If it has the end of this side it has all it can get, and a reset could take that away */
    if (!AfdStreamBroken(FCB) && !FCB->ReceiveShutdown && AfdHasUnreadData(FCB))
        AfdAbortConnection(FCB, !FCB->SendClosed || FCB->DisconnectPending);
    else
        FCB->ReceiveShutdown = TRUE;
}

/* The request is given only if its caller wants to wait for the end. It is no longer the caller's own if that is what happens, which
   is what the return value says */
static BOOLEAN
AfdStopSending(PAFD_FCB FCB, PIRP Irp, LARGE_INTEGER Timeout, PNTSTATUS Status)
{
    const BOOLEAN First = !FCB->SendClosed;
    NTSTATUS EndStatus = STATUS_PENDING;

    *Status = STATUS_SUCCESS;
    if (AfdStreamBroken(FCB) || (!First && !FCB->DisconnectPending))
        return FALSE;

    if (First)
    {
        FCB->SendClosed = TRUE;
        FCB->DisconnectPending = TRUE;
        FCB->DisconnectFlags = TDI_DISCONNECT_RELEASE;
        FCB->DisconnectTimeout = Timeout;
    }
    if (Irp)
    {
        if (IsListEmpty(&FCB->PendingIrpList[FUNCTION_DISCONNECT]))
            AfdSetDeadline(FCB, Timeout);
        *Status = QueueUserModeIrp(FCB, Irp, FUNCTION_DISCONNECT);
    }
    if (First && !AfdSendsLeft(FCB))
        EndStatus = AfdSendEnd(FCB);

    /* The transport was not asked, so the program can try again */
    if (EndStatus != STATUS_PENDING)
    {
        FCB->SendClosed = FALSE;
        if (!Irp)
            *Status = EndStatus;
    }
    return Irp != NULL;
}

static VOID
AfdShutDownDatagrams(PAFD_FCB FCB, ULONG Type)
{
    if (Type & AFD_DISCONNECT_RECV)
        FCB->ReceiveShutdown = TRUE;
    if (Type & AFD_DISCONNECT_SEND)
        FCB->SendClosed = TRUE;
    if ((Type & AFD_DISCONNECT_DATAGRAM) && FCB->RemoteAddress)
    {
        ExFreePoolWithTag(FCB->RemoteAddress, TAG_AFD_TRANSPORT_ADDRESS);
        FCB->RemoteAddress = NULL;
        FCB->ConnectedSourceAddress = FCB->ConnectedSourceScope = 0;
        RtlZeroMemory(FCB->ConnectedSource6, sizeof(FCB->ConnectedSource6));
    }
}

NTSTATUS
AfdDisconnect(PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    NTSTATUS Status = STATUS_SUCCESS;
    PAFD_DISCONNECT_INFO Request;
    LARGE_INTEGER Timeout;
    ULONG Type;

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);
    if (FCB->CleanedUp)
        return UnlockAndMaybeComplete(FCB, STATUS_FILE_CLOSED, Irp, 0);
    if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(*Request))
        return UnlockAndMaybeComplete(FCB, STATUS_INVALID_PARAMETER, Irp, 0);
    Request = LockRequest(Irp, IrpSp, FALSE, NULL);
    if (!Request)
        return UnlockAndMaybeComplete(FCB, STATUS_NO_MEMORY, Irp, 0);
    Type = Request->DisconnectType;
    Timeout = Request->Timeout;

    if (FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS)
    {
        AfdShutDownDatagrams(FCB, Type);
    }
    else if (!AfdStreamConnected(FCB))
    {
        Status = STATUS_INVALID_CONNECTION;
    }
    else if (Type & AFD_DISCONNECT_ABORT)
    {
        if (!AfdStreamBroken(FCB))
            AfdAbortConnection(FCB, TRUE);
    }
    else
    {
        if (Type & AFD_DISCONNECT_RECV)
            AfdStopReceiving(FCB);
        if ((Type & AFD_DISCONNECT_SEND) && AfdStopSending(FCB, Timeout.QuadPart ? Irp : NULL, Timeout, &Status))
        {
            SocketStateUnlock(FCB);
            return Status;
        }
    }
    return UnlockAndMaybeComplete(FCB, Status, Irp, 0);
}

/* The last handle is gone. A program that leaves nothing behind gets a graceful end for its peer even if it has not asked for one */
VOID
AfdCloseStream(PAFD_FCB FCB)
{
    static const LARGE_INTEGER Now = { { 0 } };
    LARGE_INTEGER DueTime;
    BOOLEAN Interrupted;
    NTSTATUS Status;

    if (AfdStreamBroken(FCB))
    {
        AfdDropDeadline(FCB);
        return;
    }

    Interrupted = AfdHasUnreadData(FCB) || !IsListEmpty(&FCB->PendingIrpList[FUNCTION_RECV]) ||
                  !IsListEmpty(&FCB->PendingIrpList[FUNCTION_RECV_OOB]) || !IsListEmpty(&FCB->PendingIrpList[FUNCTION_ACCEPT]) ||
                  (!FCB->SendClosed && !IsListEmpty(&FCB->PendingIrpList[FUNCTION_SEND]));
    AfdCancelWaiting(FCB, FUNCTION_ACCEPT);

    /* The peer has the end already, a reset could take away what it has not read yet */
    if (FCB->SendClosed && !FCB->DisconnectPending)
    {
        AfdCancelWaiting(FCB, FUNCTION_RECV);
        AfdCancelWaiting(FCB, FUNCTION_RECV_OOB);
        AfdAbortConnection(FCB, FALSE);
        return;
    }
    if (Interrupted || !AfdKeepWaitingSends(FCB))
    {
        AfdAbortConnection(FCB, TRUE);
        return;
    }

    FCB->ReceiveShutdown = TRUE;
    if (!FCB->SendClosed)
        (void)AfdStopSending(FCB, NULL, Now, &Status);
    if (FCB->DisconnectPending)
    {
        AfdKeepSocket(FCB);
        DueTime.QuadPart = AFD_DRAIN_TIMEOUT;
        AfdSetDeadline(FCB, DueTime);
    }
}
