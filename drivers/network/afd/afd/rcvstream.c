/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Take the stream of a connection from the transport and hand it on: data, urgent bytes and the end
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "connection.h"
#include "endpoint.h"
#include "receive.h"

BOOLEAN
AfdStreamEnded(PAFD_FCB FCB)
{
    return (FCB->PollState & (AFD_EVENT_DISCONNECT | AFD_EVENT_ABORT)) != 0;
}

/* The end is known as soon as it comes. A graceful one leaves the data in front of it, any other one takes it away */
static VOID
AfdEndStream(PAFD_FCB FCB, NTSTATUS Status)
{
    /* A send has found the connection broken before */
    if (FCB->PollState & AFD_EVENT_ABORT)
        return;

    FCB->LastReceiveStatus = Status;
    FCB->PollStatus[FD_CLOSE_BIT] = Status;
    if (NT_SUCCESS(Status))
    {
        FCB->PollState |= AFD_EVENT_DISCONNECT;
        return;
    }

    /* FIXME: data that was signalled to an event object but not enumerated yet is no longer reported */
    FCB->PollState |= AFD_EVENT_ABORT;
    FCB->Recv.Content = FCB->Recv.BytesUsed = 0;
    FCB->OobLength = 0;
}

/* A full window is filled again when half of it was received, so that small receives do not move it each time */
static BOOLEAN
AfdMakeRoom(PAFD_FCB FCB)
{
    if (!AfdTryApplyPendingReceiveWindow(FCB))
        return FALSE;

    if (FCB->Recv.BytesUsed == FCB->Recv.Content)
    {
        FCB->Recv.Content = FCB->Recv.BytesUsed = 0;
    }
    else if (FCB->Recv.Content == FCB->Recv.Size && FCB->Recv.BytesUsed && FCB->Recv.BytesUsed >= FCB->Recv.Size / 2)
    {
        FCB->Recv.Content -= FCB->Recv.BytesUsed;
        RtlMoveMemory(FCB->Recv.Window, FCB->Recv.Window + FCB->Recv.BytesUsed, FCB->Recv.Content);
        FCB->Recv.BytesUsed = 0;
    }
    return FCB->Recv.Content < FCB->Recv.Size;
}

static VOID
AfdAskTransport(PAFD_FCB FCB)
{
    PAFD_RECEIVE_STATE State;
    PCHAR Buffer;
    UINT Length = 1;
    USHORT Flags = TDI_RECEIVE_NORMAL;

    if (FCB->ReceiveIrp.InFlightRequest || !FCB->Recv.Window || FCB->SharedData.State == SOCKET_STATE_CLOSED || AfdStreamEnded(FCB))
        return;
    State = AfdWindowReceiveState(FCB->Recv.Window);
    if (State->Starved)
        return;

    if (AfdMakeRoom(FCB))
    {
        State->Asked = AFD_ASKED_DATA;
        State->Offset = FCB->Recv.Content;
        Buffer = FCB->Recv.Window + FCB->Recv.Content;
        Length = FCB->Recv.Size - FCB->Recv.Content;
    }
    else
    {
        /* Without room for data the end and urgent bytes are still of interest */
        /* FIXME: an end behind data that has no room yet is reported only when that data has moved into the window */
        if (State->MoreBehind || FCB->CleanedUp)
            return;
        State->Asked = State->UrgentNext ? AFD_ASKED_URGENT : AFD_ASKED_LOOK;
        Buffer = &State->Byte;
        if (!State->UrgentNext)
            Flags |= TDI_RECEIVE_PEEK;
    }

    if (TdiReceiveEx(&FCB->ReceiveIrp.InFlightRequest, FCB->Connection.Object, Flags, Buffer, Length, ReceiveComplete, FCB,
                     AfdWindowResident(FCB->Recv.Window)) != STATUS_PENDING)
    {
        State->Starved = TRUE;
        FCB->ReceiveRepostPending = TRUE;
    }
}

/* The transport tells of a reset only in answer to a request, and has none of this driver behind a graceful end or a full window. A
   receive that begins with either asks first, because a reset takes away what was not received before */
/* FIXME: a program that waits for events or asks for the state of the socket does not learn of such a reset */
VOID
AfdLookForReset(PAFD_FCB FCB)
{
    PAFD_RECEIVE_STATE State;

    if (!AfdStreamConnected(FCB) || AfdStreamBroken(FCB) || FCB->ReceiveIrp.InFlightRequest || !FCB->Recv.Window)
        return;
    State = AfdWindowReceiveState(FCB->Recv.Window);
    if (AfdStreamEnded(FCB) ? FCB->SendClosed : !State->MoreBehind || FCB->Recv.BytesUsed)
        return;

    State->Asked = AFD_ASKED_LOOK;
    (void)TdiReceiveEx(&FCB->ReceiveIrp.InFlightRequest, FCB->Connection.Object, TDI_RECEIVE_NORMAL | TDI_RECEIVE_PEEK, &State->Byte, 1,
                       ReceiveComplete, FCB, AfdWindowResident(FCB->Recv.Window));
}

static VOID
AfdTakeArrival(PAFD_FCB FCB, NTSTATUS Status, ULONG_PTR Length)
{
    PAFD_RECEIVE_STATE State = AfdWindowReceiveState(FCB->Recv.Window);
    BOOLEAN Urgent = Status == STATUS_RECEIVE_EXPEDITED && !FCB->OobInline;

    if (AfdHasAborted(FCB))
    {
        if (NT_SUCCESS(Status) && Length)
            AfdRefuseData(FCB);
        return;
    }

    /* TODO: ask again after a while, until then nothing is reported without a new receive */
    if (Status == STATUS_INSUFFICIENT_RESOURCES || (Status == STATUS_RECEIVE_EXPEDITED && !Length))
    {
        State->Starved = TRUE;
        return;
    }
    if (!NT_SUCCESS(Status) || !Length)
    {
        AfdEndStream(FCB, NT_SUCCESS(Status) ? STATUS_SUCCESS : Status == STATUS_CANCELLED ? STATUS_CONNECTION_ABORTED : Status);
        return;
    }

    if (State->Asked == AFD_ASKED_LOOK)
    {
        State->UrgentNext = Urgent && FCB->OobLength < sizeof(FCB->OobData);
        State->MoreBehind = !State->UrgentNext;
        return;
    }
    State->UrgentNext = State->MoreBehind = FALSE;
    if (State->Asked == AFD_ASKED_URGENT)
    {
        AfdAddUrgentData(FCB, &State->Byte, Length);
        return;
    }

    ASSERT(State->Offset >= FCB->Recv.Content && Length <= FCB->Recv.Size - State->Offset);
    if (Urgent)
    {
        AfdAddUrgentData(FCB, FCB->Recv.Window + State->Offset, Length);
        return;
    }

    /* The window was emptied while the transport had it */
    if (State->Offset != FCB->Recv.Content)
        RtlMoveMemory(FCB->Recv.Window + FCB->Recv.Content, FCB->Recv.Window + State->Offset, Length);
    FCB->Recv.Content += (UINT)Length;
}

static VOID
AfdServeAccepts(PAFD_FCB FCB)
{
    PAFD_SUPER_ACCEPT_INFO Info;
    UINT Length;
    PIRP Irp;

    while ((FCB->Recv.Content != FCB->Recv.BytesUsed || AfdStreamEnded(FCB)) && (Irp = AfdTakeWaiting(FCB, FUNCTION_ACCEPT)) != NULL)
    {
        Info = Irp->Tail.Overlay.DriverContext[3];
        Length = min(FCB->Recv.Content - FCB->Recv.BytesUsed, Info->ReceiveDataLength);
        RtlCopyMemory(Irp->Tail.Overlay.DriverContext[0], FCB->Recv.Window + FCB->Recv.BytesUsed, Length);
        FCB->Recv.BytesUsed += Length;
        AfdCompleteAcceptData(Irp, Length ? STATUS_SUCCESS : FCB->LastReceiveStatus, Length);
    }
}

static VOID
AfdServeReceives(PAFD_FCB FCB)
{
    NTSTATUS Status;
    PIRP Irp;

    while ((FCB->Recv.Content != FCB->Recv.BytesUsed || AfdStreamEnded(FCB)) && (Irp = AfdTakeWaiting(FCB, FUNCTION_RECV)) != NULL)
    {
        if (!AfdGiveStreamData(FCB, Irp, &Status))
        {
            AfdReturnWaiting(FCB, Irp, FUNCTION_RECV);
            break;
        }
        AfdFinishReceive(FCB, Irp, Status, Irp->IoStatus.Information);
    }

    /* After a shutdown nobody can take what is left now, nor an urgent byte even if a receive waits for one */
    if (FCB->ReceiveShutdown && (FCB->Recv.Content != FCB->Recv.BytesUsed || FCB->OobLength))
        AfdAbortConnection(FCB, TRUE);

    while ((FCB->OobLength || AfdStreamEnded(FCB)) && (Irp = AfdTakeWaiting(FCB, FUNCTION_RECV_OOB)) != NULL)
    {
        (void)AfdGiveUrgentData(FCB, Irp, &Status);
        AfdFinishReceive(FCB, Irp, Status, Irp->IoStatus.Information);
    }

    /* Nothing is under way that could complete them */
    if (FCB->Recv.Window && AfdWindowReceiveState(FCB->Recv.Window)->Starved && !FCB->ReceiveIrp.InFlightRequest)
    {
        while ((Irp = AfdTakeWaiting(FCB, FUNCTION_ACCEPT)) != NULL)
            AfdCompleteAcceptData(Irp, STATUS_INSUFFICIENT_RESOURCES, 0);
        AfdFailWaiting(FCB, FUNCTION_RECV, STATUS_INSUFFICIENT_RESOURCES);
        AfdFailWaiting(FCB, FUNCTION_RECV_OOB, STATUS_INSUFFICIENT_RESOURCES);
    }
}

static VOID
AfdReportStream(PAFD_FCB FCB)
{
    FCB->PollState &= ~(AFD_EVENT_RECEIVE | AFD_EVENT_OOB_RECEIVE);
    if (FCB->Recv.Content != FCB->Recv.BytesUsed)
    {
        FCB->PollState |= AFD_EVENT_RECEIVE;
        FCB->PollStatus[FD_READ_BIT] = STATUS_SUCCESS;
    }
    if (FCB->OobLength)
    {
        FCB->PollState |= AFD_EVENT_OOB_RECEIVE;
        FCB->PollStatus[FD_OOB_BIT] = STATUS_SUCCESS;
    }
    if (FCB->PollState & (AFD_EVENT_RECEIVE | AFD_EVENT_OOB_RECEIVE | AFD_EVENT_DISCONNECT | AFD_EVENT_ABORT))
        PollReeval(FCB->DeviceExt, FCB->FileObject);
}

/* What completes on the way only asks for another round, so the receives that wait are served strictly in order */
VOID
AfdAdvanceStream(PAFD_FCB FCB)
{
    FCB->ReceiveRepostPending = TRUE;
    if (FCB->ReceiveRepostActive)
        return;

    FCB->ReceiveRepostActive = TRUE;
    while (FCB->ReceiveRepostPending)
    {
        FCB->ReceiveRepostPending = FALSE;
        AfdServeAccepts(FCB);
        AfdServeReceives(FCB);
        AfdAskTransport(FCB);
    }
    FCB->ReceiveRepostActive = FALSE;
    AfdReportStream(FCB);
}

/* For a new receive, which may find more memory than the last one */
VOID
AfdRetryStream(PAFD_FCB FCB)
{
    if (FCB->Recv.Window)
        AfdWindowReceiveState(FCB->Recv.Window)->Starved = FALSE;
    AfdAdvanceStream(FCB);
}

VOID
AfdSatisfyAcceptData(PAFD_FCB FCB)
{
    AfdAdvanceStream(FCB);
}

NTSTATUS NTAPI
ReceiveComplete(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    PAFD_FCB FCB = Context;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (!SocketAcquireStateLock(FCB))
        return STATUS_FILE_CLOSED;

    ASSERT(FCB->ReceiveIrp.InFlightRequest == Irp);
    FCB->ReceiveIrp.InFlightRequest = NULL;

    if (FCB->SharedData.State == SOCKET_STATE_CLOSED)
    {
        AfdFailWaiting(FCB, FUNCTION_RECV, STATUS_FILE_CLOSED);
        AfdFailWaiting(FCB, FUNCTION_RECV_OOB, STATUS_FILE_CLOSED);
    }
    else
    {
        AfdTakeArrival(FCB, Irp->IoStatus.Status, Irp->IoStatus.Information);
        AfdAdvanceStream(FCB);
    }

    if (FCB->TdiRundownEvent)
        AfdSignalTdiRundown(FCB);
    SocketStateUnlock(FCB);
    return STATUS_SUCCESS;
}
