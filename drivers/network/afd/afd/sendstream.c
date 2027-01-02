/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sending on streams: through the window of the socket to the transport
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include <tdikrnl.h>
#include "connection.h"
#include "endpoint.h"
#include "receive.h"
#include "send.h"
#include "usermemory.h"

/* The window holds what the transport has not confirmed yet. It has twice the size that the program may set: a send that finds room for
   its first byte is taken as a whole if it is not larger than that size */
static ULONG
AfdSendRoom(PAFD_FCB FCB, ULONG Length)
{
    if (FCB->Send.BytesUsed >= FCB->Send.Size)
        return 0;
    return Length <= FCB->Send.Size ? Length : FCB->Send.Size - FCB->Send.BytesUsed;
}

VOID
AfdFreeSendRest(PAFD_FCB FCB)
{
    if (FCB->SendRest)
        ExFreePoolWithTag(FCB->SendRest, AFD_TAG_DATA_BUFFER);
    FCB->SendRest = NULL;
    FCB->SendRestLength = FCB->SendRestTaken = 0;
}

/* The window stays full as long as there is a rest, so no other send gets in front of it */
static VOID
AfdTakeRest(PAFD_FCB FCB)
{
    ULONG Length;

    if (!FCB->SendRest || FCB->Send.BytesUsed >= FCB->Send.Size)
        return;
    ASSERT(FCB->SendRestTaken < FCB->SendRestLength);
    Length = min(FCB->Send.Size - FCB->Send.BytesUsed, FCB->SendRestLength - FCB->SendRestTaken);
    RtlCopyMemory(FCB->Send.Window + FCB->Send.BytesUsed, FCB->SendRest + FCB->SendRestTaken, Length);
    FCB->Send.BytesUsed += Length;
    FCB->SendRestTaken += Length;
    if (FCB->SendRestTaken == FCB->SendRestLength)
        AfdFreeSendRest(FCB);
    ASSERT(!FCB->SendRest || FCB->Send.BytesUsed >= FCB->Send.Size);
}

/* A send that finds room for its first byte is taken as a whole, whatever its length. Not by a socket whose program wants no buffer.
   FALSE leaves it to the window */
static BOOLEAN
AfdTakeLargeSend(PAFD_FCB FCB, PAFD_OUTGOING Send)
{
    PCHAR Rest;

    ASSERT(!Send->Taken);
    if (Send->Length <= FCB->Send.Size || !AfdSendRoom(FCB, Send->Length) || (Send->TdiFlags & TDI_SEND_EXPEDITED) ||
        (FCB->SendWindowSet && !FCB->ToldSendWindowSize))
        return FALSE;
    ASSERT(!FCB->SendRest);
    Rest = ExAllocatePoolWithQuotaTag(PagedPool | POOL_QUOTA_FAIL_INSTEAD_OF_RAISE, Send->Length, AFD_TAG_DATA_BUFFER);
    if (!Rest)
        return FALSE;
    AfdCopySend(Send, 0, Rest, Send->Length);
    FCB->SendRest = Rest;
    FCB->SendRestLength = Send->Length;
    Send->Taken = Send->Length;
    AfdTakeRest(FCB);
    ASSERT(FCB->SendRest);
    return TRUE;
}

static VOID
AfdTakeSend(PAFD_FCB FCB, PAFD_OUTGOING Send)
{
    ULONG Length = AfdSendRoom(FCB, Send->Length - Send->Taken);

    if (!Length)
        return;
    AfdCopySend(Send, Send->Taken, FCB->Send.Window + FCB->Send.BytesUsed, Length);
    FCB->Send.BytesUsed += Length;
    Send->Taken += Length;
    Send->End = FCB->Send.BytesUsed;
    if ((Send->TdiFlags & TDI_SEND_EXPEDITED) && Send->Taken == Send->Length)
        FCB->SendUrgentEnd = FCB->Send.BytesUsed;
}

/* Tells polls whether another send would find room */
static VOID
AfdReportRoom(PAFD_FCB FCB)
{
    if (FCB->Send.BytesUsed >= FCB->Send.Size || FCB->SendClosed || !IsListEmpty(&FCB->PendingIrpList[AfdSends]))
    {
        FCB->PollState &= ~AFD_EVENT_SEND;
        return;
    }
    FCB->PollState |= AFD_EVENT_SEND;
    FCB->PollStatus[FD_WRITE_BIT] = STATUS_SUCCESS;
    AfdReportEvents(FCB);
}

/* Only while the transport has nothing of it */
static VOID
AfdEmptyWindow(PAFD_FCB FCB)
{
    ASSERT(!FCB->SendRequest.Irp);
    FCB->Send.BytesUsed = 0;
    FCB->SendUrgentEnd = 0;
    AfdFreeSendRest(FCB);
    AfdApplySendWindow(FCB);
}

static NTSTATUS
AfdBrokenStatus(PAFD_FCB FCB)
{
    ASSERT(AfdStreamBroken(FCB) && !NT_SUCCESS(FCB->PollStatus[FD_CLOSE_BIT]));
    return FCB->PollStatus[FD_CLOSE_BIT];
}

/* The connection is broken. The first reason stays, and nothing keeps a program from a send that tells it */
static VOID
AfdFailSendQueue(PAFD_FCB FCB, NTSTATUS Status)
{
    ASSERT(!NT_SUCCESS(Status));
    if (!FCB->SendRequest.Irp)
        AfdEmptyWindow(FCB);
    if (!AfdStreamBroken(FCB))
        FCB->PollStatus[FD_CLOSE_BIT] = FCB->LastReceiveStatus = Status;
    FCB->PollState |= AFD_EVENT_ABORT | AFD_EVENT_SEND;
    FCB->PollStatus[FD_WRITE_BIT] = STATUS_SUCCESS;
    AfdEndWaiting(FCB, AfdSends, Status);
    AfdReportEvents(FCB);
}

/* The start of the window is free again. Sends that are through with it go to the list, one that is being cancelled ends there */
static VOID
AfdRemoveSent(PAFD_FCB FCB, ULONG Length, PLIST_ENTRY Finished)
{
    PLIST_ENTRY List = &FCB->PendingIrpList[AfdSends], Entry, Next;
    PAFD_OUTGOING Send;
    PIRP Irp;

    ASSERT(Length <= FCB->Send.BytesUsed);
    FCB->Send.BytesUsed -= Length;
    FCB->SendUrgentEnd = FCB->SendUrgentEnd > Length ? FCB->SendUrgentEnd - Length : 0;
    RtlMoveMemory(FCB->Send.Window, FCB->Send.Window + Length, FCB->Send.BytesUsed);
    AfdApplySendWindow(FCB);
    AfdTakeRest(FCB);

    for (Entry = List->Flink; Entry != List; Entry = Next)
    {
        Next = Entry->Flink;
        Irp = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);
        Send = AfdSendOf(Irp);
        Send->End = Send->End > Length ? Send->End - Length : 0;
        if (!Send->End && Send->Taken == Send->Length && IoSetCancelRoutine(Irp, NULL))
        {
            RemoveEntryList(Entry);
            InsertTailList(Finished, Entry);
        }
    }
}

/* One that is being cancelled gets no further, those behind it do */
static VOID
AfdTakeWaitingSends(PAFD_FCB FCB)
{
    PLIST_ENTRY List = &FCB->PendingIrpList[AfdSends], Entry;
    PAFD_OUTGOING Send;
    PIRP Irp;

    for (Entry = List->Flink; Entry != List; Entry = Entry->Flink)
    {
        Irp = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);
        if (Irp->Cancel)
            continue;
        Send = AfdSendOf(Irp);
        AfdTakeSend(FCB, Send);
        if (Send->Taken < Send->Length)
            return;
    }
}

static IO_COMPLETION_ROUTINE AfdWindowSent;

/* The packet is not tied to the thread, because the data of a send that has returned must outlive it */
static NTSTATUS
AfdSubmitWindow(PAFD_FCB FCB)
{
    PDEVICE_OBJECT DeviceObject = IoGetRelatedDeviceObject(FCB->Connection.Object);
    ULONG Length = FCB->Send.BytesUsed, Flags = 0;
    NTSTATUS Status = STATUS_SUCCESS;
    PIRP Irp;
    PMDL Mdl;

    /* An urgent send ends with its urgent byte */
    if (FCB->SendUrgentEnd && FCB->SendUrgentEnd <= Length)
    {
        Length = FCB->SendUrgentEnd;
        Flags = TDI_SEND_EXPEDITED;
    }
    Irp = IoAllocateIrp(DeviceObject->StackSize, FALSE);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;
    Mdl = IoAllocateMdl(FCB->Send.Window, Length, FALSE, FALSE, NULL);
    if (!Mdl)
    {
        IoFreeIrp(Irp);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    _SEH2_TRY
    {
        if (AfdWindowResident(FCB->Send.Window))
            MmBuildMdlForNonPagedPool(Mdl);
        else
            MmProbeAndLockPages(Mdl, KernelMode, IoReadAccess);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        IoFreeMdl(Mdl);
        IoFreeIrp(Irp);
        return Status;
    }

    TdiBuildSend(Irp, DeviceObject, FCB->Connection.Object, AfdWindowSent, FCB, Mdl, Flags, Length);
    FCB->SendRequest.Irp = Irp;
    (void)IoCallDriver(DeviceObject, Irp);
    return STATUS_SUCCESS;
}

/* The transport may give a send back before its call returns. The next one starts here then, and not from within the completion.
   An error says that the transport has got nothing of the window. One behind that breaks the connection */
static NTSTATUS
AfdStartSending(PAFD_FCB FCB)
{
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Submitted = FALSE;

    FCB->SendStartPending = TRUE;
    if (FCB->SendStartActive)
        return STATUS_SUCCESS;
    FCB->SendStartActive = TRUE;
    while (NT_SUCCESS(Status) && FCB->SendStartPending)
    {
        FCB->SendStartPending = FALSE;
        if (FCB->Send.BytesUsed && !FCB->SendRequest.Irp)
        {
            Status = AfdSubmitWindow(FCB);
            if (!NT_SUCCESS(Status) && Submitted)
            {
                AfdFailSendQueue(FCB, Status);
                Status = STATUS_SUCCESS;
            }
            Submitted = TRUE;
        }
    }
    FCB->SendStartActive = FALSE;
    return Status;
}

/* An end that this side has announced comes behind the last send */
static VOID
AfdEndBehindSends(PAFD_FCB FCB)
{
    if (!FCB->Send.BytesUsed || AfdStreamBroken(FCB))
        AfdSendsDone(FCB);
}

/* There is room in the window, or a send that others have waited for is gone */
static VOID
AfdAdvanceSends(PAFD_FCB FCB)
{
    NTSTATUS Status;

    if (!AfdStreamConnected(FCB) || AfdStreamBroken(FCB))
        return;
    AfdTakeWaitingSends(FCB);
    AfdReportRoom(FCB);
    Status = AfdStartSending(FCB);
    if (!NT_SUCCESS(Status))
        AfdFailSendQueue(FCB, Status);
}

/* The transport may have been faster than the one who cancels */
VOID
AfdCancelSend(PAFD_FCB FCB, PIRP Irp)
{
    PAFD_OUTGOING Send = AfdSendOf(Irp);

    if (!Send->End && Send->Taken == Send->Length)
        AfdFinishSend(Irp, STATUS_SUCCESS, Send->Length);
    else
        AfdFinishSend(Irp, STATUS_CANCELLED, 0);
    AfdAdvanceSends(FCB);
    AfdEndBehindSends(FCB);
}

static NTSTATUS NTAPI
AfdWindowSent(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    NTSTATUS Status = Irp->IoStatus.Status;
    ULONG Length = (ULONG)Irp->IoStatus.Information;
    PAFD_FCB FCB = Context;
    LIST_ENTRY Finished;
    PIRP Request;

    UNREFERENCED_PARAMETER(DeviceObject);

    InitializeListHead(&Finished);
    AfdLock(FCB);
    AfdTakeAnswer(&FCB->SendRequest, Irp);
    if (Irp->MdlAddress->MdlFlags & MDL_PAGES_LOCKED)
        MmUnlockPages(Irp->MdlAddress);
    IoFreeMdl(Irp->MdlAddress);
    IoFreeIrp(Irp);

    if (FCB->SharedData.State == AFD_STATE_CLOSED)
    {
        AfdEndWaiting(FCB, AfdSends, STATUS_FILE_CLOSED);
    }
    else
    {
        if (NT_SUCCESS(Status))
            AfdRemoveSent(FCB, Length, &Finished);
        if (NT_SUCCESS(Status) && AfdStreamBroken(FCB))
            Status = AfdBrokenStatus(FCB);
        if (NT_SUCCESS(Status))
            AfdAdvanceSends(FCB);
        else
            AfdFailSendQueue(FCB, Status == STATUS_CANCELLED ? STATUS_CONNECTION_ABORTED : Status);
    }

    AfdEndBehindSends(FCB);
    AfdTransportAnswered(FCB);
    AfdUnlock(FCB);

    /* The socket may be gone with the last of them */
    while (!IsListEmpty(&Finished))
    {
        Request = CONTAINING_RECORD(RemoveHeadList(&Finished), IRP, Tail.Overlay.ListEntry);
        AfdFinishSend(Request, STATUS_SUCCESS, AfdSendOf(Request)->Length);
    }
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* What is wrong with the socket itself. Only a reset by the peer comes behind an error of the buffers */
static NTSTATUS
AfdCheckBeforeBuffers(PAFD_FCB FCB)
{
    if (FCB->CleanedUp)
        return STATUS_FILE_CLOSED;
    if (FCB->SendClosed)
        return STATUS_END_OF_FILE;
    if (AfdStreamBroken(FCB) && AfdBrokenStatus(FCB) == STATUS_CONNECTION_ABORTED)
        return STATUS_CONNECTION_ABORTED;
    return AfdStreamConnected(FCB) ? STATUS_SUCCESS : STATUS_INVALID_CONNECTION;
}

static NTSTATUS
AfdCaptureStreamSend(PAFD_FCB FCB, PIRP Irp, PIO_STACK_LOCATION IrpSp, PAFD_OUTGOING *Send)
{
    AFD_SEND_PARAMETERS Parameters;
    NTSTATUS Status = AfdCheckBeforeBuffers(FCB);

    if (NT_SUCCESS(Status))
        Status = AfdReadSendParameters(Irp, IrpSp, &Parameters);
    if (NT_SUCCESS(Status))
        Status = AfdCaptureSend(Irp, &Parameters, Send);
    if (NT_SUCCESS(Status) && AfdStreamBroken(FCB))
    {
        AfdReleaseSend(Irp);
        return AfdBrokenStatus(FCB);
    }
    return Status;
}

/* Gives the window to the transport after a send was put into it. If there is no memory for that and the window has nothing else,
   the send fails alone. Data that a program was told to be sent cannot be taken back */
static NTSTATUS
AfdStartAfterSend(PAFD_FCB FCB, ULONG Length)
{
    NTSTATUS Status = AfdStartSending(FCB);

    if (NT_SUCCESS(Status))
        return AfdStreamBroken(FCB) ? AfdBrokenStatus(FCB) : STATUS_SUCCESS;
    if (FCB->Send.BytesUsed == Length)
    {
        AfdEmptyWindow(FCB);
        AfdEndWaiting(FCB, AfdSends, Status);
        AfdReportRoom(FCB);
    }
    else
    {
        AfdFailSendQueue(FCB, Status);
    }
    return Status;
}

/* The data that came with a connect, nothing was sent on the connection before. The caller keeps a reference to the socket */
VOID
AfdSendWithConnect(PAFD_FCB FCB, PIRP Irp)
{
    PAFD_OUTGOING Send = AfdSendOf(Irp);
    const ULONG Length = Send->Length;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(!FCB->Send.BytesUsed && IsListEmpty(&FCB->PendingIrpList[AfdSends]));

    if (AfdStreamBroken(FCB))
    {
        Status = AfdBrokenStatus(FCB);
    }
    else if (Length)
    {
        AfdTakeSend(FCB, Send);
        if (Send->Taken < Length)
        {
            (void)AfdWaitInList(FCB, Irp, AfdSends);
            AfdReportRoom(FCB);
            (void)AfdStartAfterSend(FCB, FCB->Send.BytesUsed);
            return;
        }
        AfdReportRoom(FCB);
        Status = AfdStartAfterSend(FCB, Length);
    }
    AfdFinishSend(Irp, Status, NT_SUCCESS(Status) ? Length : 0);
}

NTSTATUS
AfdSend(PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    BOOLEAN Immediate;
    PAFD_OUTGOING Send;
    NTSTATUS Status;
    ULONG Length, Used;

    AfdLock(FCB);
    if (FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS)
        return AfdSendToPeer(FCB, Irp, IrpSp);

    Status = AfdCaptureStreamSend(FCB, Irp, IrpSp, &Send);
    if (!NT_SUCCESS(Status))
        return AfdUnlockAndComplete(FCB, Irp, Status, 0);
    if (!Send->Length)
    {
        AfdReleaseSend(Irp);
        return AfdUnlockAndComplete(FCB, Irp, STATUS_SUCCESS, 0);
    }

    /* A send does not overtake those that wait */
    Immediate = !(Send->AfdFlags & AFD_OVERLAPPED) && ((Send->AfdFlags & AFD_IMMEDIATE) || FCB->NonBlocking);
    Used = FCB->Send.BytesUsed;
    if (IsListEmpty(&FCB->PendingIrpList[AfdSends]) && !AfdTakeLargeSend(FCB, Send))
        AfdTakeSend(FCB, Send);
    Length = Send->Taken;
    if (Length ? Length < Send->Length : Immediate)
        FCB->EventSelectDisabled &= ~AFD_EVENT_SEND;
    if (Length)
        AfdReportRoom(FCB);
    else
        FCB->PollState &= ~AFD_EVENT_SEND;

    /* The window has the data, so the send is done. An urgent one that may wait ends when the transport has sent it, because its byte
       is at a receiver on the same computer then */
    if (Immediate || (Length == Send->Length && !(Send->TdiFlags & TDI_SEND_EXPEDITED)))
    {
        AfdReleaseSend(Irp);
        Status = Length ? AfdStartAfterSend(FCB, FCB->Send.BytesUsed - Used) : STATUS_CANT_WAIT;
        return AfdUnlockAndComplete(FCB, Irp, Status, NT_SUCCESS(Status) ? Length : 0);
    }

    Status = AfdWaitInList(FCB, Irp, AfdSends);
    if (Length)
        (void)AfdStartAfterSend(FCB, Length);
    AfdUnlock(FCB);
    return Status;
}

/* A small send that need not wait is copied from the memory of the program at once. Everything unusual is left to the slow way,
   a fault on the way too: the window does not count the bytes before all of them are there */
BOOLEAN
AfdSendAtOnce(PFILE_OBJECT FileObject, PVOID InputBuffer, ULONG InputBufferLength, PIO_STATUS_BLOCK IoStatus)
{
    PAFD_FCB FCB = FileObject->FsContext;
    KPROCESSOR_MODE Mode = ExGetPreviousMode();
    BOOLEAN Is32Bit = AfdIs32bitCaller(Mode), Copied = FALSE;
    AFD_RECV_INFO Request;
    AFD_WSABUF Buffer;
    NTSTATUS Status;

    if (!NT_SUCCESS(AfdReadStreamRequest(InputBuffer, InputBufferLength, Mode, Is32Bit, &Request)) ||
        (Request.AfdFlags & ~AFD_IMMEDIATE) || Request.TdiFlags || !Request.BufferArray || Request.BufferCount != 1 ||
        !NT_SUCCESS(AfdReadBuffers(Request.BufferArray, 0, 1, Mode, Is32Bit, &Buffer)) || !Buffer.len || !Buffer.buf)
        return FALSE;

    AfdLock(FCB);
    if ((FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS) || !NT_SUCCESS(AfdCheckBeforeBuffers(FCB)) || AfdStreamBroken(FCB) ||
        !IsListEmpty(&FCB->PendingIrpList[AfdSends]) || Buffer.len > FCB->Send.Size || !AfdSendRoom(FCB, Buffer.len))
    {
        AfdUnlock(FCB);
        return FALSE;
    }

    _SEH2_TRY
    {
        if (Mode != KernelMode)
            ProbeForRead(Buffer.buf, Buffer.len, sizeof(UCHAR));
        RtlCopyMemory(FCB->Send.Window + FCB->Send.BytesUsed, Buffer.buf, Buffer.len);
        Copied = TRUE;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Copied = FALSE;
    }
    _SEH2_END;
    if (!Copied)
    {
        AfdUnlock(FCB);
        return FALSE;
    }

    FCB->Send.BytesUsed += Buffer.len;
    AfdReportRoom(FCB);
    Status = AfdStartAfterSend(FCB, Buffer.len);
    IoStatus->Status = Status;
    IoStatus->Information = NT_SUCCESS(Status) ? Buffer.len : 0;
    AfdUnlock(FCB);
    return TRUE;
}
