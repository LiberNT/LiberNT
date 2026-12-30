/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS kernel
 * FILE:             drivers/net/afd/afd/write.c
 * PURPOSE:          Ancillary functions driver
 * PROGRAMMER:       Art Yerkes (ayerkes@speakeasy.net)
 * UPDATE HISTORY:
 * 20040708 Created
 */

#include "afd.h"
#include <tdikrnl.h>
#include <ws2ipdef.h>

static IO_COMPLETION_ROUTINE SendComplete;

static NTSTATUS
NTAPI
AfdBufferedSendComplete(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    /* Release the transport resources before SendComplete can signal FCB
     * rundown and allow the socket's paged send window to be freed. */
    if (Irp->MdlAddress->MdlFlags & MDL_PAGES_LOCKED)
        MmUnlockPages(Irp->MdlAddress);
    else
        ASSERT(Irp->MdlAddress->MdlFlags & MDL_SOURCE_IS_NONPAGED_POOL);
    IoFreeMdl(Irp->MdlAddress);
    Irp->MdlAddress = NULL;
    SendComplete(DeviceObject, Irp, Context);
    IoFreeIrp(Irp);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static NTSTATUS
AfdSubmitBufferedSend(PAFD_FCB FCB)
{
    PDEVICE_OBJECT DeviceObject;
    PIRP Irp;
    PMDL Mdl;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Length = FCB->Send.BytesUsed, Flags = 0;

    ASSERT(!FCB->SendIrp.InFlightRequest);
    ASSERT(FCB->Send.BytesUsed);

    if (FCB->SendUrgentEnd && FCB->SendUrgentEnd <= Length)
    {
        Length = FCB->SendUrgentEnd;
        Flags = TDI_SEND_EXPEDITED;
    }
    DeviceObject = IoGetRelatedDeviceObject(FCB->Connection.Object);

    /* IoBuildDeviceIoControlRequest associates its IRP with the calling
     * thread. An accepted buffered send must survive that thread's exit. */
    Irp = IoAllocateIrp(DeviceObject->StackSize, FALSE);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;

    Mdl = IoAllocateMdl(FCB->Send.Window, Length, FALSE, FALSE, Irp);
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

    Irp->RequestorMode = KernelMode;
    TdiBuildSend(Irp, DeviceObject, FCB->Connection.Object, AfdBufferedSendComplete, FCB, Mdl, Flags, Length);
    FCB->SendIrp.InFlightRequest = Irp;
    return IoCallDriver(DeviceObject, Irp);
}

static NTSTATUS
AfdStartBufferedSend(PAFD_FCB FCB)
{
    NTSTATUS Status = STATUS_SUCCESS;

    if (FCB->SendStartActive)
    {
        FCB->SendStartPending = TRUE;
        return STATUS_SUCCESS;
    }

    FCB->SendStartActive = TRUE;

    do
    {
        FCB->SendStartPending = FALSE;

        if (FCB->SendIrp.InFlightRequest || !FCB->Send.BytesUsed) break;

        Status = AfdSubmitBufferedSend(FCB);
    } while (NT_SUCCESS(Status) && FCB->SendStartPending);

    FCB->SendStartActive = FALSE;

    return Status;
}

/* The send window owns buffered bytes independently of the caller's IRP. */
VOID
AfdFailSendQueue(PAFD_FCB FCB, NTSTATUS Status)
{
    PLIST_ENTRY Entry;
    PIRP Irp;
    PIO_STACK_LOCATION IrpSp;
    PAFD_SEND_INFO SendReq;

    if (!FCB->SendIrp.InFlightRequest)
    {
        FCB->Send.BytesUsed = 0;
        FCB->SendUrgentEnd = 0;
        AfdApplySendWindow(FCB);
    }
    FCB->PollState &= ~AFD_EVENT_SEND;
    ASSERT(!NT_SUCCESS(Status));
    FCB->PollState |= AFD_EVENT_ABORT;
    FCB->PollStatus[FD_CLOSE_BIT] = Status;
    /* The peer's orderly close, which was received before, no longer describes the connection */
    FCB->LastReceiveStatus = Status;

    while (!IsListEmpty(&FCB->PendingIrpList[FUNCTION_SEND]))
    {
        Entry = RemoveHeadList(&FCB->PendingIrpList[FUNCTION_SEND]);
        Irp = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);
        IrpSp = IoGetCurrentIrpStackLocation(Irp);
        SendReq = GetLockedData(Irp, IrpSp);
        Irp->IoStatus.Status = Status;
        Irp->IoStatus.Information = 0;
        (void)IoSetCancelRoutine(Irp, NULL);
        UnlockBuffers(SendReq->BufferArray, SendReq->BufferCount, FALSE);
        if (Irp->MdlAddress) UnlockRequest(Irp, IrpSp);
        IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
    }

    PollReeval(FCB->DeviceExt, FCB->FileObject);
}

static NTSTATUS NTAPI SendComplete
( PDEVICE_OBJECT DeviceObject,
  PIRP Irp,
  PVOID Context ) {
    NTSTATUS Status = Irp->IoStatus.Status;
    PAFD_FCB FCB = (PAFD_FCB)Context;
    PLIST_ENTRY NextIrpEntry, Entry;
    PIRP NextIrp = NULL;
    PIO_STACK_LOCATION NextIrpSp;
    PAFD_SEND_INFO SendReq = NULL;
    PAFD_MAPBUF Map;
    SIZE_T BytesAlreadyCopied, CompletionOffset, RequestLength;
    SIZE_T TotalBytesCopied = 0, SpaceAvail, i;
    UINT BufferOffset, SendLength, BytesCopied;

    UNREFERENCED_PARAMETER(DeviceObject);

    /*
     * The Irp parameter passed in is the IRP of the stream between AFD and
     * TDI driver. It's not very useful to us. We need the IRPs of the stream
     * between usermode and AFD. Those are chained from
     * FCB->PendingIrpList[FUNCTION_SEND] and you'll see them in the code
     * below as "NextIrp" ('cause they are the next usermode IRP to be
     * processed).
     */

    AFD_DbgPrint(MID_TRACE,("Called, status %x, %u bytes used\n",
                            Irp->IoStatus.Status,
                            Irp->IoStatus.Information));

    if( !SocketAcquireStateLock( FCB ) )
        return STATUS_FILE_CLOSED;

    ASSERT(FCB->SendIrp.InFlightRequest == Irp);
    FCB->SendIrp.InFlightRequest = NULL;
    /* Request is not in flight any longer */

    if( FCB->SharedData.State == SOCKET_STATE_CLOSED ) {
        /* Cleanup our IRP queue because the FCB is being destroyed */
        while( !IsListEmpty( &FCB->PendingIrpList[FUNCTION_SEND] ) ) {
            NextIrpEntry = RemoveHeadList(&FCB->PendingIrpList[FUNCTION_SEND]);
            NextIrp = CONTAINING_RECORD(NextIrpEntry, IRP, Tail.Overlay.ListEntry);
            NextIrpSp = IoGetCurrentIrpStackLocation( NextIrp );
            SendReq = GetLockedData(NextIrp, NextIrpSp);
            NextIrp->IoStatus.Status = STATUS_FILE_CLOSED;
            NextIrp->IoStatus.Information = 0;
            UnlockBuffers(SendReq->BufferArray, SendReq->BufferCount, FALSE);
            if( NextIrp->MdlAddress ) UnlockRequest( NextIrp, IoGetCurrentIrpStackLocation( NextIrp ) );
            (void)IoSetCancelRoutine(NextIrp, NULL);
            IoCompleteRequest( NextIrp, IO_NETWORK_INCREMENT );
        }

        RetryDisconnectCompletion(FCB);

        if (FCB->TdiRundownEvent) AfdSignalTdiRundown(FCB);
        SocketStateUnlock( FCB );
        return STATUS_FILE_CLOSED;
    }

    if( !NT_SUCCESS(Status) ) {
        AfdFailSendQueue(FCB, Status == STATUS_CANCELLED ? STATUS_CONNECTION_ABORTED : Status);
        RetryDisconnectCompletion(FCB);

        if (FCB->TdiRundownEvent) AfdSignalTdiRundown(FCB);
        SocketStateUnlock( FCB );

        return STATUS_SUCCESS;
    }

    ASSERT(Irp->IoStatus.Information <= FCB->Send.BytesUsed);
    SendLength = Irp->IoStatus.Information;
    FCB->Send.BytesUsed -= SendLength;
    FCB->SendUrgentEnd = (FCB->SendUrgentEnd > SendLength) ? FCB->SendUrgentEnd - SendLength : 0;
    RtlMoveMemory(FCB->Send.Window, FCB->Send.Window + SendLength, FCB->Send.BytesUsed);
    AfdApplySendWindow(FCB);

    /* DriverContext[3] is the end of this IRP's data relative to the start
     * of the send window, or zero if it has not been buffered yet. Update
     * every buffered IRP by the same consumed byte count. Nonblocking sends
     * and cancelled IRPs may have data in the window without a queued IRP. */
    Entry = FCB->PendingIrpList[FUNCTION_SEND].Flink;
    while (Entry != &FCB->PendingIrpList[FUNCTION_SEND]) {
        NextIrpEntry = Entry;
        Entry = Entry->Flink;
        NextIrp = CONTAINING_RECORD(NextIrpEntry, IRP, Tail.Overlay.ListEntry);
        CompletionOffset = (ULONG_PTR)NextIrp->Tail.Overlay.DriverContext[3];
        if (!CompletionOffset)
            break;

        if (CompletionOffset > SendLength)
        {
            NextIrp->Tail.Overlay.DriverContext[3] = (PVOID)(CompletionOffset - SendLength);
            continue;
        }

        NextIrpSp = IoGetCurrentIrpStackLocation( NextIrp );
        SendReq = GetLockedData(NextIrp, NextIrpSp);

        ASSERT(NextIrp->IoStatus.Information != 0);

        RequestLength = 0;
        for (i = 0; i < SendReq->BufferCount; i++)
            RequestLength += SendReq->BufferArray[i].len;

        ASSERT(NextIrp->IoStatus.Information <= RequestLength);
        if (NextIrp->IoStatus.Information < RequestLength)
        {
            NextIrp->Tail.Overlay.DriverContext[3] = NULL;
            break;
        }

        RemoveEntryList(NextIrpEntry);

        NextIrp->IoStatus.Status = Irp->IoStatus.Status;

        (void)IoSetCancelRoutine(NextIrp, NULL);

        UnlockBuffers( SendReq->BufferArray,
                       SendReq->BufferCount,
                       FALSE );

        if (NextIrp->MdlAddress) UnlockRequest(NextIrp, NextIrpSp);

        IoCompleteRequest(NextIrp, IO_NETWORK_INCREMENT);
    }

   if (!IsListEmpty(&FCB->PendingIrpList[FUNCTION_SEND])) {
        NextIrpEntry = FCB->PendingIrpList[FUNCTION_SEND].Flink;
        NextIrp = CONTAINING_RECORD(NextIrpEntry, IRP, Tail.Overlay.ListEntry);
        NextIrpSp = IoGetCurrentIrpStackLocation( NextIrp );
        SendReq = GetLockedData(NextIrp, NextIrpSp);
        Map = (PAFD_MAPBUF)(SendReq->BufferArray + SendReq->BufferCount);

        AFD_DbgPrint(MID_TRACE,("SendReq @ %p\n", SendReq));

        SpaceAvail = (FCB->Send.BytesUsed < FCB->Send.Size) ? FCB->Send.Size - FCB->Send.BytesUsed : 0;
        TotalBytesCopied = 0;

        /* Count the total transfer size */
        RequestLength = 0;
        for (i = 0; i < SendReq->BufferCount; i++)
        {
            RequestLength += SendReq->BufferArray[i].len;
        }

        BytesAlreadyCopied = NextIrp->IoStatus.Information;
        ASSERT(BytesAlreadyCopied <= RequestLength);
        RequestLength -= BytesAlreadyCopied;

        /* A partially consumed IRP is already in the window. */
        if (NextIrp->Tail.Overlay.DriverContext[3])
            NextIrp = NULL;

        if (SpaceAvail && RequestLength <= FCB->Send.Size)
            SpaceAvail = RequestLength;

        /* Make sure we've got the space */
        if (RequestLength > SpaceAvail)
        {
           /* Blocking sockets have to wait here */
           if (RequestLength <= FCB->Send.Size && !((SendReq->AfdFlags & AFD_IMMEDIATE) || (FCB->NonBlocking)))
           {
               FCB->PollState &= ~AFD_EVENT_SEND;

               NextIrp = NULL;
           }

           /* Check if we can send anything */
           if (SpaceAvail == 0)
           {
               FCB->PollState &= ~AFD_EVENT_SEND;

               /* Blocking and overlapped requests wait for buffer space. */
               NextIrp = NULL;
           }
        }

        if (NextIrp != NULL)
        {
            for (i = 0; SpaceAvail > 0 && i < SendReq->BufferCount; i++) {
                if (BytesAlreadyCopied >= SendReq->BufferArray[i].len)
                {
                    BytesAlreadyCopied -= SendReq->BufferArray[i].len;
                    continue;
                }

                BufferOffset = (UINT)BytesAlreadyCopied;
                BytesAlreadyCopied = 0;
                BytesCopied = MIN(SendReq->BufferArray[i].len - BufferOffset, SpaceAvail);
                if (!BytesCopied)
                    continue;

                Map[i].BufferAddress =
                   MmMapLockedPages( Map[i].Mdl, KernelMode );

                RtlCopyMemory( FCB->Send.Window + FCB->Send.BytesUsed,
                               (PUCHAR)Map[i].BufferAddress + BufferOffset,
                               BytesCopied );

                MmUnmapLockedPages( Map[i].BufferAddress, Map[i].Mdl );

                TotalBytesCopied += BytesCopied;
                SpaceAvail -= BytesCopied;
                FCB->Send.BytesUsed += BytesCopied;
            }

            NextIrp->IoStatus.Information += TotalBytesCopied;
            NextIrp->Tail.Overlay.DriverContext[3] = (PVOID)(ULONG_PTR)FCB->Send.BytesUsed;
            if ((SendReq->TdiFlags & TDI_SEND_EXPEDITED) && TotalBytesCopied == RequestLength)
                FCB->SendUrgentEnd = FCB->Send.BytesUsed;
        }
    }

    if (FCB->Send.BytesUsed < FCB->Send.Size && !FCB->SendClosed &&
        IsListEmpty(&FCB->PendingIrpList[FUNCTION_SEND]))
    {
        FCB->PollState |= AFD_EVENT_SEND;
        FCB->PollStatus[FD_WRITE_BIT] = STATUS_SUCCESS;
        PollReeval( FCB->DeviceExt, FCB->FileObject );
    }
    else
    {
        FCB->PollState &= ~AFD_EVENT_SEND;
    }


    /* Some data is still waiting */
    if( FCB->Send.BytesUsed )
    {
        Status = AfdStartBufferedSend(FCB);
        if (!NT_SUCCESS(Status))
        {
            AfdFailSendQueue(FCB, Status);
            RetryDisconnectCompletion(FCB);
        }
    }
    else
    {
        /* Nothing is waiting so try to complete a pending disconnect */
        RetryDisconnectCompletion(FCB);
    }

    if (FCB->TdiRundownEvent) AfdSignalTdiRundown(FCB);
    SocketStateUnlock( FCB );

    return STATUS_SUCCESS;
}

static IO_COMPLETION_ROUTINE PacketSocketSendComplete;
static NTSTATUS NTAPI PacketSocketSendComplete
( PDEVICE_OBJECT DeviceObject,
  PIRP Irp,
  PVOID Context ) {
    PAFD_FCB FCB = (PAFD_FCB)Context;
    PLIST_ENTRY NextIrpEntry;
    PIRP NextIrp;
    PAFD_SEND_INFO SendReq;

    UNREFERENCED_PARAMETER(DeviceObject);

    AFD_DbgPrint(MID_TRACE,("Called, status %x, %u bytes used\n",
                            Irp->IoStatus.Status,
                            Irp->IoStatus.Information));

    if( !SocketAcquireStateLock( FCB ) )
        return STATUS_FILE_CLOSED;

    ASSERT(FCB->SendIrp.InFlightRequest == Irp);
    FCB->SendIrp.InFlightRequest = NULL;
    AfdApplySendWindow(FCB);
    /* Request is not in flight any longer */

    if (FCB->SendDatagramBuffer)
    {
        ExFreePoolWithTag(FCB->SendDatagramBuffer, TAG_AFD_DATA_BUFFER);
        FCB->SendDatagramBuffer = NULL;
    }

    if( FCB->SharedData.State == SOCKET_STATE_CLOSED ) {
        /* Cleanup our IRP queue because the FCB is being destroyed */
        while( !IsListEmpty( &FCB->PendingIrpList[FUNCTION_SEND] ) ) {
            NextIrpEntry = RemoveHeadList(&FCB->PendingIrpList[FUNCTION_SEND]);
            NextIrp = CONTAINING_RECORD(NextIrpEntry, IRP, Tail.Overlay.ListEntry);
            SendReq = GetLockedData(NextIrp, IoGetCurrentIrpStackLocation(NextIrp));
            NextIrp->IoStatus.Status = STATUS_FILE_CLOSED;
            NextIrp->IoStatus.Information = 0;
            (void)IoSetCancelRoutine(NextIrp, NULL);
            UnlockBuffers(SendReq->BufferArray, SendReq->BufferCount, FALSE);
            UnlockRequest( NextIrp, IoGetCurrentIrpStackLocation( NextIrp ) );
            IoCompleteRequest( NextIrp, IO_NETWORK_INCREMENT );
        }
        if (FCB->TdiRundownEvent) AfdSignalTdiRundown(FCB);
        SocketStateUnlock( FCB );
        return STATUS_FILE_CLOSED;
    }

    ASSERT(!IsListEmpty(&FCB->PendingIrpList[FUNCTION_SEND]));

    /* TDI spec guarantees FIFO ordering on IRPs */
    NextIrpEntry = RemoveHeadList(&FCB->PendingIrpList[FUNCTION_SEND]);
    NextIrp = CONTAINING_RECORD(NextIrpEntry, IRP, Tail.Overlay.ListEntry);

    SendReq = GetLockedData(NextIrp, IoGetCurrentIrpStackLocation(NextIrp));

    NextIrp->IoStatus.Status = Irp->IoStatus.Status;
    NextIrp->IoStatus.Information = Irp->IoStatus.Information;

    (void)IoSetCancelRoutine(NextIrp, NULL);

    UnlockBuffers(SendReq->BufferArray, SendReq->BufferCount, FALSE);

    UnlockRequest(NextIrp, IoGetCurrentIrpStackLocation(NextIrp));

    IoCompleteRequest(NextIrp, IO_NETWORK_INCREMENT);

    FCB->PollState |= AFD_EVENT_SEND;
    FCB->PollStatus[FD_WRITE_BIT] = STATUS_SUCCESS;
    PollReeval(FCB->DeviceExt, FCB->FileObject);

    if (FCB->TdiRundownEvent) AfdSignalTdiRundown(FCB);
    SocketStateUnlock(FCB);

    return STATUS_SUCCESS;
}

static NTSTATUS
AfdSendDatagram(PAFD_FCB FCB,
                PAFD_SEND_INFO SendReq,
                PTDI_CONNECTION_INFORMATION TargetAddress,
                PUINT SendLength)
{
    PAFD_MAPBUF Map = (PAFD_MAPBUF)(SendReq->BufferArray + SendReq->BufferCount);
    PCHAR Buffer, Source;
    UINT i, Total = 0;
    NTSTATUS Status;

    if (SendReq->BufferCount == 1)
    {
        *SendLength = SendReq->BufferArray[0].len;
        return TdiSendDatagram(&FCB->SendIrp.InFlightRequest,
                               FCB->AddressFile.Object,
                               SendReq->BufferArray[0].buf,
                               SendReq->BufferArray[0].len,
                               TargetAddress,
                               PacketSocketSendComplete,
                               FCB);
    }

    for (i = 0; i < SendReq->BufferCount; i++)
    {
        if (SendReq->BufferArray[i].len > MAXUSHORT - Total)
            return STATUS_BUFFER_OVERFLOW;
        Total += SendReq->BufferArray[i].len;
    }

    Buffer = ExAllocatePoolWithTag(NonPagedPool, max(Total, 1), TAG_AFD_DATA_BUFFER);
    if (!Buffer)
        return STATUS_NO_MEMORY;

    Total = 0;
    for (i = 0; i < SendReq->BufferCount; i++)
    {
        if (!SendReq->BufferArray[i].len || !Map[i].Mdl)
            continue;

        Source = MmMapLockedPages(Map[i].Mdl, KernelMode);
        RtlCopyMemory(Buffer + Total, Source, SendReq->BufferArray[i].len);
        MmUnmapLockedPages(Source, Map[i].Mdl);
        Total += SendReq->BufferArray[i].len;
    }

    *SendLength = Total;
    FCB->SendDatagramBuffer = Buffer;
    Status = TdiSendDatagram(&FCB->SendIrp.InFlightRequest,
                             FCB->AddressFile.Object,
                             Buffer,
                             Total,
                             TargetAddress,
                             PacketSocketSendComplete,
                             FCB);
    if (Status != STATUS_PENDING && FCB->SendDatagramBuffer == Buffer)
    {
        ExFreePoolWithTag(Buffer, TAG_AFD_DATA_BUFFER);
        FCB->SendDatagramBuffer = NULL;
    }

    return Status;
}

/* A complete synchronous write can be copied into the existing send
 * window before returning to user mode. No user address is retained. */
BOOLEAN
AfdFastConnectedSocketWriteData(PFILE_OBJECT FileObject, PVOID InputBuffer, ULONG InputBufferLength, PIO_STATUS_BLOCK IoStatus)
{
    PAFD_FCB FCB = FileObject->FsContext;
    KPROCESSOR_MODE Mode = ExGetPreviousMode();
    BOOLEAN Is32Bit = AfdIs32bitCaller(Mode);
    AFD_RECV_INFO Request;
    AFD_WSABUF Buffer;
    NTSTATUS Status = STATUS_SUCCESS;

    if (!AfdCaptureStreamRequest(InputBuffer, InputBufferLength, Mode, Is32Bit, &Request) ||
        (Request.AfdFlags & ~AFD_IMMEDIATE) || Request.TdiFlags ||
        !Request.BufferArray || Request.BufferCount != 1)
        return FALSE;

    _SEH2_TRY
    {
        AfdReadUserWsaBuf(Request.BufferArray, 0, Mode, Is32Bit, &Buffer);
        if (Mode != KernelMode && Buffer.len)
            ProbeForRead(Buffer.buf, Buffer.len, sizeof(UCHAR));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = STATUS_INVALID_USER_BUFFER;
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status) || !Buffer.len || !Buffer.buf || !SocketAcquireStateLock(FCB))
        return FALSE;

    if ((FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS) || FCB->CleanedUp || FCB->SendClosed ||
        FCB->SharedData.State != SOCKET_STATE_CONNECTED || !FCB->Send.Window ||
        (FCB->PollState & (AFD_EVENT_CLOSE | AFD_EVENT_ABORT)) ||
        !IsListEmpty(&FCB->PendingIrpList[FUNCTION_SEND]) ||
        FCB->Send.BytesUsed >= FCB->Send.Size || Buffer.len > FCB->Send.Size)
    {
        SocketStateUnlock(FCB);
        return FALSE;
    }

    /* The second half accommodates a complete write crossing the threshold.
     * Publish no bytes on a fault so the IRP path can still handle it. */
    ASSERT(Buffer.len <= FCB->Send.Size * 2 - FCB->Send.BytesUsed);
    _SEH2_TRY
    {
        RtlCopyMemory(FCB->Send.Window + FCB->Send.BytesUsed, Buffer.buf, Buffer.len);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = STATUS_INVALID_USER_BUFFER;
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        SocketStateUnlock(FCB);
        return FALSE;
    }

    FCB->Send.BytesUsed += Buffer.len;
    if (FCB->Send.BytesUsed < FCB->Send.Size)
    {
        FCB->PollState |= AFD_EVENT_SEND;
        FCB->PollStatus[FD_WRITE_BIT] = STATUS_SUCCESS;
        PollReeval(FCB->DeviceExt, FCB->FileObject);
    }
    else
        FCB->PollState &= ~AFD_EVENT_SEND;

    if (!FCB->SendIrp.InFlightRequest)
    {
        Status = AfdStartBufferedSend(FCB);
        if (!NT_SUCCESS(Status))
            AfdFailSendQueue(FCB, Status);
    }
    IoStatus->Status = NT_SUCCESS(Status) ? STATUS_SUCCESS : Status;
    IoStatus->Information = NT_SUCCESS(Status) ? Buffer.len : 0;
    SocketStateUnlock(FCB);
    return TRUE;
}

NTSTATUS NTAPI
AfdConnectedSocketWriteData(PDEVICE_OBJECT DeviceObject, PIRP Irp,
                            PIO_STACK_LOCATION IrpSp, BOOLEAN Short) {
    NTSTATUS Status = STATUS_SUCCESS;
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    PAFD_FCB FCB = FileObject->FsContext;
    PAFD_SEND_INFO SendReq;
    UINT TotalBytesCopied = 0, i, SpaceAvail = 0, BytesCopied, SendLength;
    KPROCESSOR_MODE LockMode;
    BOOLEAN Immediate;
    NTSTATUS SendStatus;

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Short);

    AFD_DbgPrint(MID_TRACE,("Called on %p\n", FCB));

    if( !SocketAcquireStateLock( FCB ) ) return LostSocket( Irp );

    if( FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS )
    {
        PAFD_SEND_INFO_UDP SendReq;

        FCB->EventSelectDisabled &= ~AFD_EVENT_SEND;
        PTDI_CONNECTION_INFORMATION TargetAddress;

        if (FCB->SendClosed)
        {
            AFD_DbgPrint(MIN_TRACE,("No more sends\n"));

            /* This is a graceful send closure */
            return UnlockAndMaybeComplete(FCB, STATUS_END_OF_FILE, Irp, 0);
        }

        if( !FCB->RemoteAddress )
            return UnlockAndMaybeComplete( FCB, STATUS_INVALID_CONNECTION, Irp, 0 );

        /* Check that the socket is bound */
        if( FCB->SharedData.State != SOCKET_STATE_BOUND )
        {
            AFD_DbgPrint(MIN_TRACE,("Invalid parameter\n"));
            return UnlockAndMaybeComplete( FCB, STATUS_INVALID_PARAMETER, Irp,
                                           0 );
        }

        if( !(SendReq = LockRequest( Irp, IrpSp, FALSE, &LockMode )) )
            return UnlockAndMaybeComplete( FCB, STATUS_NO_MEMORY, Irp, 0 );

        /* Must lock buffers before handing off user data */
        SendReq->BufferArray = LockBuffers(SendReq->BufferArray, SendReq->BufferCount, NULL, NULL, FALSE, FALSE, LockMode, AfdIs32bitIoctl(Irp));

        if( !SendReq->BufferArray ) {
            return UnlockAndMaybeComplete( FCB, STATUS_ACCESS_VIOLATION,
                                           Irp, 0 );
        }

        Status = TdiBuildConnectionInfo( &TargetAddress, FCB->RemoteAddress );

        if( NT_SUCCESS(Status) ) {
            FCB->PollState &= ~AFD_EVENT_SEND;

            Status = QueueUserModeIrp(FCB, Irp, FUNCTION_SEND);
            if (Status == STATUS_PENDING)
            {
                Status = AfdSendDatagram(FCB, (PAFD_SEND_INFO)SendReq, TargetAddress, &SendLength);
                if (Status != STATUS_PENDING)
                {
                    NT_VERIFY(RemoveHeadList(&FCB->PendingIrpList[FUNCTION_SEND]) == &Irp->Tail.Overlay.ListEntry);
                    Irp->IoStatus.Status = Status;
                    Irp->IoStatus.Information = ((Status == STATUS_SUCCESS) ? SendLength : 0);
                    (void)IoSetCancelRoutine(Irp, NULL);
                    UnlockBuffers(SendReq->BufferArray, SendReq->BufferCount, FALSE);
                    UnlockRequest(Irp, IoGetCurrentIrpStackLocation(Irp));
                    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
                }
            }

            ExFreePoolWithTag(TargetAddress, TAG_AFD_TDI_CONNECTION_INFORMATION);

            SocketStateUnlock(FCB);

            return STATUS_PENDING;
        }
        else
        {
            UnlockBuffers(SendReq->BufferArray, SendReq->BufferCount, FALSE);
            return UnlockAndMaybeComplete( FCB, Status, Irp, 0 );
        }
    }

    if (FCB->SendClosed)
    {
        AFD_DbgPrint(MIN_TRACE,("No more sends\n"));

        /* A local send shutdown wins over any pending remote close */
        return UnlockAndMaybeComplete(FCB, STATUS_END_OF_FILE, Irp, 0);
    }

    if (FCB->PollState & AFD_EVENT_CLOSE)
    {
        AFD_DbgPrint(MIN_TRACE,("Connection reset by remote peer\n"));

        /* This is an unexpected remote disconnect */
        ASSERT(!NT_SUCCESS(FCB->PollStatus[FD_CLOSE_BIT]));
        return UnlockAndMaybeComplete(FCB, FCB->PollStatus[FD_CLOSE_BIT], Irp, 0);
    }

    if (FCB->PollState & AFD_EVENT_ABORT)
    {
        AFD_DbgPrint(MIN_TRACE,("Connection aborted\n"));

        /* This is an abortive socket closure on our side */
        ASSERT(!NT_SUCCESS(FCB->PollStatus[FD_CLOSE_BIT]));
        return UnlockAndMaybeComplete(FCB, FCB->PollStatus[FD_CLOSE_BIT], Irp, 0);
    }

    if( !(SendReq = LockRequest( Irp, IrpSp, FALSE, &LockMode )) )
        return UnlockAndMaybeComplete
            ( FCB, STATUS_NO_MEMORY, Irp, 0 );

    SendReq->BufferArray = LockBuffers(SendReq->BufferArray, SendReq->BufferCount, NULL, NULL, FALSE, FALSE, LockMode, AfdIs32bitIoctl(Irp));

    if( !SendReq->BufferArray ) {
        return UnlockAndMaybeComplete( FCB, STATUS_ACCESS_VIOLATION,
                                       Irp, 0 );
    }

    AFD_DbgPrint(MID_TRACE,("Socket state %u\n", FCB->SharedData.State));

    if( FCB->SharedData.State != SOCKET_STATE_CONNECTED ) {
        AFD_DbgPrint(MID_TRACE,("Socket not connected\n"));
        UnlockBuffers( SendReq->BufferArray, SendReq->BufferCount, FALSE );
        return UnlockAndMaybeComplete( FCB, STATUS_INVALID_CONNECTION, Irp, 0 );
    }

    AFD_DbgPrint(MID_TRACE,("FCB->Send.BytesUsed = %u\n",
                            FCB->Send.BytesUsed));

    SpaceAvail = (FCB->Send.BytesUsed < FCB->Send.Size) ? FCB->Send.Size - FCB->Send.BytesUsed : 0;

    AFD_DbgPrint(MID_TRACE,("We can accept %u bytes\n",
                            SpaceAvail));

    /* Count the total transfer size */
    SendLength = 0;
    for (i = 0; i < SendReq->BufferCount; i++)
    {
        SendLength += SendReq->BufferArray[i].len;
    }

    if (SpaceAvail && SendLength <= FCB->Send.Size)
        SpaceAvail = SendLength;

    Irp->Tail.Overlay.DriverContext[3] = NULL;
    Irp->IoStatus.Information = 0;
    Immediate = !(SendReq->AfdFlags & AFD_OVERLAPPED) && ((SendReq->AfdFlags & AFD_IMMEDIATE) || FCB->NonBlocking);

    if (!SendLength)
    {
        UnlockBuffers(SendReq->BufferArray, SendReq->BufferCount, FALSE);
        return UnlockAndMaybeComplete(FCB, STATUS_SUCCESS, Irp, 0);
    }

    /* Do not let a later write overtake an unbuffered pending request. */
    if (!IsListEmpty(&FCB->PendingIrpList[FUNCTION_SEND]))
    {
        FCB->PollState &= ~AFD_EVENT_SEND;
        if (Immediate)
        {
            FCB->EventSelectDisabled &= ~AFD_EVENT_SEND;
            UnlockBuffers(SendReq->BufferArray, SendReq->BufferCount, FALSE);
            return UnlockAndMaybeComplete(FCB, STATUS_CANT_WAIT, Irp, 0);
        }
        return LeaveIrpUntilLater(FCB, Irp, FUNCTION_SEND);
    }

    /* Make sure we've got the space */
    if (SendLength > SpaceAvail)
    {
        /* Blocking sockets have to wait here */
        if (SendLength <= FCB->Send.Size && !((SendReq->AfdFlags & AFD_IMMEDIATE) || (FCB->NonBlocking)))
        {
            FCB->PollState &= ~AFD_EVENT_SEND;
            return LeaveIrpUntilLater(FCB, Irp, FUNCTION_SEND);
        }

        /* Check if we can send anything */
        if (SpaceAvail == 0)
        {
            FCB->PollState &= ~AFD_EVENT_SEND;

            /* Immediate sends fail if we can send nothing */
            if (Immediate)
            {
                FCB->EventSelectDisabled &= ~AFD_EVENT_SEND;
                UnlockBuffers( SendReq->BufferArray, SendReq->BufferCount, FALSE );
                return UnlockAndMaybeComplete( FCB, STATUS_CANT_WAIT, Irp, 0 );
            }
            else
            {
                /* Blocking and overlapped sends wait for buffer space */
                return LeaveIrpUntilLater(FCB, Irp, FUNCTION_SEND);
            }
        }
    }

    for ( i = 0; SpaceAvail > 0 && i < SendReq->BufferCount; i++ )
    {
        BytesCopied = MIN(SendReq->BufferArray[i].len, SpaceAvail);

        AFD_DbgPrint(MID_TRACE,("Copying Buffer %u, %p:%u to %p\n",
                                i,
                                SendReq->BufferArray[i].buf,
                                BytesCopied,
                                FCB->Send.Window + FCB->Send.BytesUsed));

        RtlCopyMemory(FCB->Send.Window + FCB->Send.BytesUsed,
                      SendReq->BufferArray[i].buf,
                      BytesCopied);

        TotalBytesCopied += BytesCopied;
        SpaceAvail -= BytesCopied;
        FCB->Send.BytesUsed += BytesCopied;
    }

    Irp->IoStatus.Information = TotalBytesCopied;

    if ((SendReq->TdiFlags & TDI_SEND_EXPEDITED) && TotalBytesCopied == SendLength)
        FCB->SendUrgentEnd = FCB->Send.BytesUsed;

    if( TotalBytesCopied == 0 ) {
        AFD_DbgPrint(MID_TRACE,("Empty send\n"));
        UnlockBuffers( SendReq->BufferArray, SendReq->BufferCount, FALSE );
        return UnlockAndMaybeComplete
        ( FCB, STATUS_SUCCESS, Irp, TotalBytesCopied );
    }

    if (FCB->Send.BytesUsed < FCB->Send.Size)
    {
        FCB->PollState |= AFD_EVENT_SEND;
        FCB->PollStatus[FD_WRITE_BIT] = STATUS_SUCCESS;
        PollReeval( FCB->DeviceExt, FCB->FileObject );
    }
    else
    {
        FCB->PollState &= ~AFD_EVENT_SEND;
    }

    if (TotalBytesCopied < SendLength)
        FCB->EventSelectDisabled &= ~AFD_EVENT_SEND;

    /* An urgent send that may wait completes with the transport's send, which follows what it looped back */
    if (Immediate || (TotalBytesCopied == SendLength && !(SendReq->TdiFlags & TDI_SEND_EXPEDITED)))
    {
        /* The user buffer is no longer needed. Waiting for the TDI send
         * here can deadlock an event loop whose peer has not begun reading. */
        UnlockBuffers(SendReq->BufferArray, SendReq->BufferCount, FALSE);
        if (!FCB->SendIrp.InFlightRequest)
        {
            SendStatus = AfdStartBufferedSend(FCB);
            if (!NT_SUCCESS(SendStatus))
            {
                AfdFailSendQueue(FCB, SendStatus);
                return UnlockAndMaybeComplete(FCB, SendStatus, Irp, 0);
            }
        }
        return UnlockAndMaybeComplete(FCB, STATUS_SUCCESS, Irp, TotalBytesCopied);
    }

    /* Completion includes any previously buffered nonblocking data. */
    Irp->Tail.Overlay.DriverContext[3] = (PVOID)(ULONG_PTR)FCB->Send.BytesUsed;

    Status = QueueUserModeIrp(FCB, Irp, FUNCTION_SEND);
    if (!FCB->SendIrp.InFlightRequest)
    {
        SendStatus = AfdStartBufferedSend(FCB);
        if (!NT_SUCCESS(SendStatus))
            AfdFailSendQueue(FCB, SendStatus);
    }

    SocketStateUnlock(FCB);

    return Status;
}

#define AFD_CMSG32_ALIGN(Length) (((Length) + sizeof(ULONG) - 1) & ~(sizeof(ULONG) - 1))

static NTSTATUS
AfdCaptureSendAddress(
    _In_opt_ PTRANSPORT_ADDRESS UserAddress,
    _In_ KPROCESSOR_MODE Mode,
    _Out_ PTRANSPORT_ADDRESS *Address)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Length = 0;

    *Address = NULL;
    if (!UserAddress)
        return STATUS_SUCCESS;

    _SEH2_TRY
    {
        if (Mode != KernelMode)
            ProbeForRead(UserAddress, FIELD_OFFSET(TRANSPORT_ADDRESS, Address[0].Address), sizeof(UCHAR));
        Length = TaLengthOfTransportAddressByType(UserAddress->Address[0].AddressType);
        if (Length)
        {
            *Address = ExAllocatePoolWithTag(NonPagedPool, Length, TAG_AFD_TRANSPORT_ADDRESS);
            if (!*Address)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
            }
            else
            {
                if (Mode != KernelMode)
                    ProbeForRead(UserAddress, Length, sizeof(UCHAR));
                RtlCopyMemory(*Address, UserAddress, Length);
            }
        }
        else
        {
            Status = STATUS_INVALID_PARAMETER;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = STATUS_ACCESS_VIOLATION;
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status) && *Address)
    {
        ExFreePoolWithTag(*Address, TAG_AFD_TRANSPORT_ADDRESS);
        *Address = NULL;
    }

    ASSERT(NT_SUCCESS(Status) == (*Address != NULL));
    return Status;
}

#define AFD_NO_PEER_PKTINFO (-1)

static NTSTATUS
AfdConvertSendControl(
    _In_reads_bytes_(Length) const UCHAR *Source,
    _In_ ULONG Length,
    _In_ BOOLEAN Is32Bit,
    _In_ LONG PeerPktInfoLevel,
    _Out_writes_bytes_opt_(*Written) PUCHAR Destination,
    _Out_ PULONG Written)
{
    ULONG HeaderLength = Is32Bit ? AFD_CMSG32_HEADER_LENGTH : (ULONG)TDI_CMSG_LEN(0);
    ULONG Offset, Space, DataLength, Used = 0;
    SIZE_T CmsgLength;
    LONG Level, Type;

    ASSERT(PeerPktInfoLevel == AFD_NO_PEER_PKTINFO || PeerPktInfoLevel == IPPROTO_IP || PeerPktInfoLevel == IPPROTO_IPV6);
    for (Offset = 0; Length - Offset >= HeaderLength; Offset += Space)
    {
        if (Is32Bit)
        {
            const ULONG *Header32 = (const ULONG *)(Source + Offset);

            CmsgLength = Header32[0];
            Level = (LONG)Header32[1];
            Type = (LONG)Header32[2];
        }
        else
        {
            const TDI_CMSGHDR *Header = (const TDI_CMSGHDR *)(Source + Offset);

            CmsgLength = Header->cmsg_len;
            Level = Header->cmsg_level;
            Type = Header->cmsg_type;
        }

        if (CmsgLength < HeaderLength || CmsgLength > Length - Offset)
            return STATUS_INVALID_PARAMETER;
        Space = Is32Bit ? (ULONG)AFD_CMSG32_ALIGN(CmsgLength) : (ULONG)TDI_CMSGHDR_ALIGN(CmsgLength);
        if (Space > Length - Offset)
            return STATUS_INVALID_PARAMETER;
        DataLength = (ULONG)CmsgLength - HeaderLength;

        if (Level == PeerPktInfoLevel &&
            Type == (PeerPktInfoLevel == IPPROTO_IP ? IP_PKTINFO : IPV6_PKTINFO))
            continue;

        if (Destination)
        {
            RtlZeroMemory(Destination + Used, TDI_CMSG_SPACE(DataLength));
            TDI_INIT_CMSGHDR(Destination + Used, Level, Type, DataLength);
            RtlCopyMemory(TDI_CMSG_DATA(Destination + Used), Source + Offset + HeaderLength, DataLength);
        }
        Used += (ULONG)TDI_CMSG_SPACE(DataLength);
    }

    if (Is32Bit && Offset != Length)
        return STATUS_INVALID_PARAMETER;

    *Written = Used;
    return STATUS_SUCCESS;
}

static LONG
AfdPeerPktInfoLevel(
    _In_ PTRANSPORT_ADDRESS Peer)
{
    PTA_ADDRESS Address = Peer->Address;
    PTDI_ADDRESS_IP6 Ip6;
    ULONG i;

    if (Address->AddressType != TDI_ADDRESS_TYPE_IP6 || Address->AddressLength < TDI_ADDRESS_LENGTH_IP6)
        return IPPROTO_IP;

    Ip6 = (PTDI_ADDRESS_IP6)Address->Address;
    for (i = 0; i < 5; i++)
    {
        if (Ip6->sin6_addr[i])
            return IPPROTO_IPV6;
    }
    return Ip6->sin6_addr[5] == 0xFFFF ? IPPROTO_IP : IPPROTO_IPV6;
}

static NTSTATUS
AfdCaptureSendControl(
    _In_opt_ PVOID UserControl,
    _In_ LONG UserLength,
    _In_ KPROCESSOR_MODE Mode,
    _In_ BOOLEAN Is32Bit,
    _In_ LONG PeerPktInfoLevel,
    _Out_ PVOID *Control,
    _Out_ PULONG ControlLength,
    _Out_ PNTSTATUS FormatStatus)
{
    PUCHAR Captured;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Length, Needed, Written;

    *Control = NULL;
    *ControlLength = 0;
    *FormatStatus = STATUS_SUCCESS;
    if (!UserControl || UserLength <= 0)
        return UserLength < 0 ? STATUS_INVALID_PARAMETER : STATUS_SUCCESS;

    Length = (ULONG)UserLength;
    if (Is32Bit && Length < AFD_CMSG32_HEADER_LENGTH)
        return STATUS_INVALID_PARAMETER;
    Captured = ExAllocatePoolWithTag(NonPagedPool, Length, TAG_AFD_DATA_BUFFER);
    if (!Captured)
        return STATUS_INSUFFICIENT_RESOURCES;

    _SEH2_TRY
    {
        if (Mode != KernelMode)
            ProbeForRead(UserControl, Length, sizeof(UCHAR));
        RtlCopyMemory(Captured, UserControl, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = STATUS_ACCESS_VIOLATION;
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Captured, TAG_AFD_DATA_BUFFER);
        return Status;
    }

    *FormatStatus = AfdConvertSendControl(Captured, Length, Is32Bit, PeerPktInfoLevel, NULL, &Needed);
    if (NT_SUCCESS(*FormatStatus) && Needed)
    {
        *Control = ExAllocatePoolWithTag(NonPagedPool, Needed, TAG_AFD_DATA_BUFFER);
        if (!*Control)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
        }
        else
        {
            NT_VERIFY(NT_SUCCESS(AfdConvertSendControl(Captured, Length, Is32Bit, PeerPktInfoLevel, *Control, &Written)));
            ASSERT(Written == Needed);
            *ControlLength = Needed;
        }
    }

    ExFreePoolWithTag(Captured, TAG_AFD_DATA_BUFFER);
    ASSERT(!*Control || NT_SUCCESS(*FormatStatus));
    return Status;
}

NTSTATUS NTAPI
AfdPacketSocketWriteData(PDEVICE_OBJECT DeviceObject, PIRP Irp,
                         PIO_STACK_LOCATION IrpSp) {
    NTSTATUS Status = STATUS_SUCCESS, FormatStatus;
    PTDI_CONNECTION_INFORMATION TargetAddress;
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    PAFD_FCB FCB = FileObject->FsContext;
    PAFD_SEND_INFO_UDP SendReq;
    PTRANSPORT_ADDRESS CapturedAddress, RemoteAddress;
    PVOID Control;
    ULONG ControlLength;
    KPROCESSOR_MODE LockMode;
    UINT SendLength;

    UNREFERENCED_PARAMETER(DeviceObject);

    AFD_DbgPrint(MID_TRACE,("Called on %p\n", FCB));

    if( !SocketAcquireStateLock( FCB ) ) return LostSocket( Irp );

    FCB->EventSelectDisabled &= ~AFD_EVENT_SEND;

    /* Check that the socket is bound */
    if( FCB->SharedData.State != SOCKET_STATE_BOUND &&
        FCB->SharedData.State != SOCKET_STATE_CREATED)
    {
        AFD_DbgPrint(MIN_TRACE,("Invalid socket state\n"));
        return UnlockAndMaybeComplete(FCB, STATUS_INVALID_PARAMETER, Irp, 0);
    }

    if (FCB->SendClosed)
    {
        AFD_DbgPrint(MIN_TRACE,("No more sends\n"));
        return UnlockAndMaybeComplete(FCB, STATUS_END_OF_FILE, Irp, 0);
    }

    if( !(SendReq = LockRequest( Irp, IrpSp, FALSE, &LockMode )) )
        return UnlockAndMaybeComplete(FCB, STATUS_NO_MEMORY, Irp, 0);

    Status = AfdCaptureSendAddress(SendReq->TdiConnection.RemoteAddress, LockMode, &CapturedAddress);
    if (!NT_SUCCESS(Status))
        return UnlockAndMaybeComplete(FCB, Status, Irp, 0);

    RemoteAddress = CapturedAddress ? CapturedAddress : FCB->RemoteAddress;
    if (!RemoteAddress)
        return UnlockAndMaybeComplete(FCB, STATUS_INVALID_CONNECTION, Irp, 0);

    if (FCB->SharedData.State == SOCKET_STATE_CREATED)
    {
        if (FCB->LocalAddress)
        {
            ExFreePoolWithTag(FCB->LocalAddress, TAG_AFD_TRANSPORT_ADDRESS);
        }

        FCB->LocalAddress =
        TaBuildNullTransportAddress( RemoteAddress->Address[0].AddressType );

        if( FCB->LocalAddress ) {
            Status = WarmSocketForBind( FCB, AFD_SHARE_WILDCARD );

            if( NT_SUCCESS(Status) )
                FCB->SharedData.State = SOCKET_STATE_BOUND;
        } else
            Status = STATUS_NO_MEMORY;

        if (!NT_SUCCESS(Status))
        {
            if (CapturedAddress)
                ExFreePoolWithTag(CapturedAddress, TAG_AFD_TRANSPORT_ADDRESS);
            return UnlockAndMaybeComplete( FCB, Status, Irp, 0 );
        }
    }

    SendReq->BufferArray = LockBuffers(SendReq->BufferArray, SendReq->BufferCount, NULL, NULL, FALSE, FALSE, LockMode, AfdIs32bitIoctl(Irp));

    if( !SendReq->BufferArray )
    {
        if (CapturedAddress)
            ExFreePoolWithTag(CapturedAddress, TAG_AFD_TRANSPORT_ADDRESS);
        return UnlockAndMaybeComplete( FCB, STATUS_ACCESS_VIOLATION,
                                       Irp, 0 );
    }

    Status = AfdCaptureSendControl(SendReq->TdiConnection.Options,
                                   SendReq->TdiConnection.OptionsLength,
                                   LockMode,
                                   AfdIs32bitIoctl(Irp),
                                   CapturedAddress ? AFD_NO_PEER_PKTINFO : AfdPeerPktInfoLevel(RemoteAddress),
                                   &Control,
                                   &ControlLength,
                                   &FormatStatus);
    if (!NT_SUCCESS(Status))
    {
        if (CapturedAddress)
            ExFreePoolWithTag(CapturedAddress, TAG_AFD_TRANSPORT_ADDRESS);
        UnlockBuffers(SendReq->BufferArray, SendReq->BufferCount, FALSE);
        return UnlockAndMaybeComplete( FCB, Status, Irp, 0 );
    }

    AFD_DbgPrint
        (MID_TRACE,("RemoteAddress #%d Type %u\n",
                    RemoteAddress->TAAddressCount,
                    RemoteAddress->Address[0].AddressType));

    Status = TdiBuildConnectionInfo( &TargetAddress, RemoteAddress );
    if (CapturedAddress)
        ExFreePoolWithTag(CapturedAddress, TAG_AFD_TRANSPORT_ADDRESS);

    /* Check the size of the Address given ... */

    if( NT_SUCCESS(Status) ) {
        TargetAddress->Options = Control;
        TargetAddress->OptionsLength = (LONG)ControlLength;
        FCB->PollState &= ~AFD_EVENT_SEND;

        Status = QueueUserModeIrp(FCB, Irp, FUNCTION_SEND);
        if (Status == STATUS_PENDING)
        {
            if (NT_SUCCESS(FormatStatus))
                Status = AfdSendDatagram(FCB, (PAFD_SEND_INFO)SendReq, TargetAddress, &SendLength);
            else
                Status = FormatStatus;
            if (Status != STATUS_PENDING)
            {
                NT_VERIFY(RemoveHeadList(&FCB->PendingIrpList[FUNCTION_SEND]) == &Irp->Tail.Overlay.ListEntry);
                Irp->IoStatus.Status = Status;
                Irp->IoStatus.Information = ((Status == STATUS_SUCCESS) ? SendLength : 0);
                (void)IoSetCancelRoutine(Irp, NULL);
                UnlockBuffers(SendReq->BufferArray, SendReq->BufferCount, FALSE);
                UnlockRequest(Irp, IoGetCurrentIrpStackLocation(Irp));
                IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
            }
        }

        if (Control)
            ExFreePoolWithTag(Control, TAG_AFD_DATA_BUFFER);
        ExFreePoolWithTag(TargetAddress, TAG_AFD_TDI_CONNECTION_INFORMATION);

        SocketStateUnlock(FCB);

        return STATUS_PENDING;
    }
    else
    {
        if (Control)
            ExFreePoolWithTag(Control, TAG_AFD_DATA_BUFFER);
        UnlockBuffers(SendReq->BufferArray, SendReq->BufferCount, FALSE);
        return UnlockAndMaybeComplete( FCB, Status, Irp, 0 );
    }
}
