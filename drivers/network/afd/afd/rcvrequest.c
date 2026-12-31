/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Receive requests of programs on a connection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "receive.h"
#include "usermemory.h"

#define AFD_FAST_BUFFERS 8

BOOLEAN
AfdGiveStreamData(PAFD_FCB FCB, PIRP Irp, PNTSTATUS Status)
{
    const AFD_INCOMING *Receive = AfdReceiveOf(Irp);
    const BOOLEAN Peek = (Receive->TdiFlags & TDI_RECEIVE_PEEK) != 0;
    const UINT Available = FCB->Recv.Content - FCB->Recv.BytesUsed;
    ULONG Copied;

    *Status = STATUS_SUCCESS;
    if (Available)
    {
        Copied = AfdFillReceive(Receive, (ULONG)Irp->IoStatus.Information, FCB->Recv.Window + FCB->Recv.BytesUsed, Available);
        Irp->IoStatus.Information += Copied;
        if (!Peek)
            FCB->Recv.BytesUsed += Copied;
        if (Peek || !(Receive->AfdFlags & AFD_WAITALL) || Irp->IoStatus.Information == Receive->Room)
            return TRUE;
    }
    if (!AfdStreamEnded(FCB))
        return FALSE;
    if (!Irp->IoStatus.Information || !(Receive->AfdFlags & AFD_OVERLAPPED))
        *Status = FCB->LastReceiveStatus;
    if (!NT_SUCCESS(*Status))
        Irp->IoStatus.Information = 0;
    return TRUE;
}

static BOOLEAN
AfdGive(PAFD_FCB FCB, PIRP Irp, UINT Function, PNTSTATUS Status)
{
    if (!IsListEmpty(&FCB->PendingIrpList[Function]))
        return FALSE;
    return Function == FUNCTION_RECV_OOB ? AfdGiveUrgentData(FCB, Irp, Status) : AfdGiveStreamData(FCB, Irp, Status);
}

/* Urgent bytes come from a place of their own, which only a stream has whose program does not want them between the others */
NTSTATUS
AfdCheckUrgent(PAFD_FCB FCB, const AFD_INCOMING *Receive)
{
    if (!(Receive->TdiFlags & TDI_RECEIVE_EXPEDITED))
        return STATUS_SUCCESS;
    if (FCB->OobInline)
        return STATUS_INVALID_PARAMETER;
    return (FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS) ? STATUS_NOT_SUPPORTED : STATUS_SUCCESS;
}

NTSTATUS NTAPI
AfdConnectedSocketReadData(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp, BOOLEAN Short)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    PAFD_INCOMING Receive;
    NTSTATUS Status;
    UINT Function;

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Short);

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);

    if (FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS)
        return AfdReceiveConnectedDatagram(FCB, Irp, IrpSp);

    if (FCB->SharedData.State != SOCKET_STATE_CONNECTED && FCB->SharedData.State != SOCKET_STATE_CONNECTING)
        return UnlockAndMaybeComplete(FCB, STATUS_INVALID_CONNECTION, Irp, 0);
    AfdLookForReset(FCB);

    Status = AfdCaptureReceive(Irp, IrpSp, &Receive);
    if (!NT_SUCCESS(Status))
        return UnlockAndMaybeComplete(FCB, Status, Irp, 0);
    Status = AfdCheckUrgent(FCB, Receive);
    if (!NT_SUCCESS(Status))
    {
        AfdReleaseReceive(Irp);
        return UnlockAndMaybeComplete(FCB, Status, Irp, 0);
    }
    Function = (Receive->TdiFlags & TDI_RECEIVE_EXPEDITED) ? FUNCTION_RECV_OOB : FUNCTION_RECV;
    FCB->EventSelectDisabled &= ~(Function == FUNCTION_RECV ? AFD_EVENT_RECEIVE : AFD_EVENT_OOB_RECEIVE);

    Irp->IoStatus.Information = 0;
    if (FCB->ReceiveShutdown)
    {
        Status = STATUS_END_OF_FILE;
    }
    else
    {
        /* A send that found the connection broken leaves the data here */
        if (FCB->PollState & AFD_EVENT_ABORT)
            FCB->Recv.Content = FCB->Recv.BytesUsed = FCB->OobLength = 0;

        if (!AfdGive(FCB, Irp, Function, &Status))
        {
            if (AfdMayWait(FCB, Receive))
            {
                AfdQueueReceive(FCB, Irp, Function);
                AfdRetryStream(FCB);
                SocketStateUnlock(FCB);
                return STATUS_PENDING;
            }
            AfdRetryStream(FCB);
            if (!AfdGive(FCB, Irp, Function, &Status))
                Status = Irp->IoStatus.Information ? STATUS_SUCCESS : STATUS_CANT_WAIT;
        }
        AfdRetryStream(FCB);
    }

    AfdReleaseReceive(Irp);
    return UnlockAndMaybeComplete(FCB, Status, Irp, (UINT)Irp->IoStatus.Information);
}

/* TRUE if data was there and all of it could be done without a request packet */
BOOLEAN
AfdFastConnectedSocketReadData(PFILE_OBJECT FileObject, PVOID InputBuffer, ULONG InputBufferLength, PIO_STATUS_BLOCK IoStatus)
{
    PAFD_FCB FCB = FileObject->FsContext;
    KPROCESSOR_MODE Mode = ExGetPreviousMode();
    BOOLEAN Is32Bit = AfdIs32bitCaller(Mode);
    AFD_WSABUF Buffers[AFD_FAST_BUFFERS];
    BOOLEAN Failed = FALSE;
    AFD_RECV_INFO Request;
    UINT Available, Copied = 0, Part, i;

    if (!NT_SUCCESS(AfdReadStreamRequest(InputBuffer, InputBufferLength, Mode, Is32Bit, &Request)) ||
        (Request.AfdFlags & (AFD_OVERLAPPED | AFD_SKIP_FIO | AFD_WAITALL)) || Request.TdiFlags != TDI_RECEIVE_NORMAL ||
        !Request.BufferArray || !Request.BufferCount || Request.BufferCount > RTL_NUMBER_OF(Buffers) ||
        !NT_SUCCESS(AfdReadBuffers(Request.BufferArray, 0, Request.BufferCount, Mode, Is32Bit, Buffers)))
        return FALSE;

    _SEH2_TRY
    {
        for (i = 0; Mode != KernelMode && i < Request.BufferCount; i++)
            ProbeForWrite(Buffers[i].buf, Buffers[i].len, sizeof(UCHAR));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Failed = TRUE;
    }
    _SEH2_END;

    if (Failed || !SocketAcquireStateLock(FCB))
        return FALSE;

    AfdLookForReset(FCB);
    Available = FCB->Recv.Content - FCB->Recv.BytesUsed;
    if ((FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS) || FCB->SharedData.State != SOCKET_STATE_CONNECTED || !Available ||
        (FCB->PollState & AFD_EVENT_ABORT) || !IsListEmpty(&FCB->PendingIrpList[FUNCTION_RECV]) ||
        !IsListEmpty(&FCB->PendingIrpList[FUNCTION_RECV_OOB]) || !IsListEmpty(&FCB->PendingIrpList[FUNCTION_ACCEPT]))
    {
        SocketStateUnlock(FCB);
        return FALSE;
    }

    _SEH2_TRY
    {
        for (i = 0; i < Request.BufferCount && Copied < Available; i++)
        {
            Part = Buffers[i].buf ? min(Buffers[i].len, Available - Copied) : 0;
            RtlCopyMemory(Buffers[i].buf, FCB->Recv.Window + FCB->Recv.BytesUsed + Copied, Part);
            Copied += Part;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Failed = TRUE;
    }
    _SEH2_END;

    if (Failed || !Copied)
    {
        SocketStateUnlock(FCB);
        return FALSE;
    }

    FCB->EventSelectDisabled &= ~AFD_EVENT_RECEIVE;
    FCB->Recv.BytesUsed += Copied;
    AfdRetryStream(FCB);
    SocketStateUnlock(FCB);

    IoStatus->Status = STATUS_SUCCESS;
    IoStatus->Information = Copied;
    return TRUE;
}
