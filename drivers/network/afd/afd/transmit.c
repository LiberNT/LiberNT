/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stream file and memory elements through the connected send queue
 * COPYRIGHT:   Copyright 2026 Igor Zateryukin <xor2003@users.noreply.github.com>
 */

#include "afd.h"

#define AFD_TP_MEMORY 1
#define AFD_TP_FILE   2
#define AFD_TP_EOP    4
#define AFD_TP_DISCONNECT  0x01
#define AFD_TP_REUSE        0x02
#define AFD_TP_WRITE_BEHIND 0x04
#define AFD_TP_SYSTEM       0x10
#define AFD_TP_APC          0x20
#define AFD_TP_MAX_LENGTH   (MAXLONG - 1)
#define AFD_TP_CHUNK        16384

typedef struct {
    ULONG Flags;
    ULONG Length;
    union {
        struct {
            LARGE_INTEGER Offset;
            HANDLE File;
        };
        PVOID Buffer;
    };
} AFD_TP_ELEMENT;

typedef struct {
    PMDL Mdl;
    HANDLE Section;
    LARGE_INTEGER Offset;
    ULONG Length;
    ULONG Flags;
} AFD_TRANSMIT_SEGMENT;

typedef struct {
    PIRP Irp;
    PAFD_FCB Fcb;
    PIO_WORKITEM Work;
    PIO_WORKITEM ReuseWork;
    BOOLEAN Scheduled, WriteBehind;
    ULONG DisconnectFlags;
    NTSTATUS Status;
    ULONG Count, Index, Position, ChunkSize, Sent;
    ULONG Buffered, Consumed;
    PUCHAR Buffer;
    PTDI_CONNECTION_INFORMATION TargetAddress;
    AFD_TRANSMIT_SEGMENT Segment[ANYSIZE_ARRAY];
} AFD_TRANSMIT;

typedef struct {
    KEVENT Event;
    NTSTATUS Status;
    ULONG_PTR Information;
} AFD_TRANSMIT_DGRAM_IO;

C_ASSERT(sizeof(AFD_TP_ELEMENT) == 24);
C_ASSERT(FIELD_OFFSET(AFD_TP_ELEMENT, Buffer) == 8);
C_ASSERT(FIELD_OFFSET(AFD_TP_ELEMENT, File) == 16);

static IO_WORKITEM_ROUTINE AfdTransmitWorker;
static IO_WORKITEM_ROUTINE AfdTransmitReuseWorker;

BOOLEAN
AfdIsTransmitIrp(PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    return Stack->MajorFunction == IRP_MJ_DEVICE_CONTROL &&
           Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_AFD_TRANSMIT_PACKETS;
}

static VOID
AfdScheduleTransmit(AFD_TRANSMIT *Transfer)
{
    if (!Transfer->Scheduled)
    {
        Transfer->Scheduled = TRUE;
        IoQueueWorkItem(Transfer->Work, AfdTransmitWorker, DelayedWorkQueue, Transfer);
    }
}

VOID
AfdWakeTransmit(PIRP Irp, NTSTATUS Status)
{
    AFD_TRANSMIT *Transfer = Irp->Tail.Overlay.DriverContext[0];
    KIRQL OldIrql;
    if (!NT_SUCCESS(Status))
        Transfer->Status = Status;
    IoAcquireCancelSpinLock(&OldIrql);
    AfdScheduleTransmit(Transfer);
    IoReleaseCancelSpinLock(OldIrql);
}

static VOID NTAPI
AfdCancelTransmit(PDEVICE_OBJECT Device, PIRP Irp)
{
    UNREFERENCED_PARAMETER(Device);
    AfdScheduleTransmit(Irp->Tail.Overlay.DriverContext[0]);
    IoReleaseCancelSpinLock(Irp->CancelIrql);
}

static VOID
AfdFreeTransmit(AFD_TRANSMIT *Transfer)
{
    ULONG i;
    for (i = 0; i < Transfer->Count; ++i)
    {
        if (Transfer->Segment[i].Section)
            ZwClose(Transfer->Segment[i].Section);
        if (Transfer->Segment[i].Mdl)
        {
            MmUnlockPages(Transfer->Segment[i].Mdl);
            IoFreeMdl(Transfer->Segment[i].Mdl);
        }
    }
    if (Transfer->TargetAddress)
        ExFreePoolWithTag(Transfer->TargetAddress, TAG_AFD_TDI_CONNECTION_INFORMATION);
    if (Transfer->Buffer)
        ExFreePoolWithTag(Transfer->Buffer, TAG_AFD_DATA_BUFFER);
    if (Transfer->Work)
        IoFreeWorkItem(Transfer->Work);
    if (Transfer->ReuseWork)
        IoFreeWorkItem(Transfer->ReuseWork);
    ExFreePoolWithTag(Transfer, TAG_AFD_DATA_BUFFER);
}

static NTSTATUS
AfdCaptureTransmitFile(AFD_TRANSMIT_SEGMENT *Segment, HANDLE UserHandle, LONGLONG Offset,
                       ULONG Length, KPROCESSOR_MODE Mode)
{
    FILE_STANDARD_INFORMATION Standard;
    FILE_POSITION_INFORMATION Position;
    PFILE_OBJECT File;
    ULONG Returned;
    LONGLONG Available;
    HANDLE FileHandle;
    OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;

    Status = ObReferenceObjectByHandle(UserHandle, FILE_READ_DATA, *IoFileObjectType,
                                       Mode, (PVOID *)&File, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    if (File->Flags & (FO_VOLUME_OPEN | FO_DIRECT_DEVICE_OPEN) ||
        (IoGetRelatedDeviceObject(File)->DeviceType != FILE_DEVICE_DISK_FILE_SYSTEM &&
         IoGetRelatedDeviceObject(File)->DeviceType != FILE_DEVICE_CD_ROM_FILE_SYSTEM &&
         IoGetRelatedDeviceObject(File)->DeviceType != FILE_DEVICE_NETWORK_FILE_SYSTEM))
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Done;
    }
    Status = IoQueryFileInformation(File, FileStandardInformation, sizeof(Standard), &Standard, &Returned);
    if (!NT_SUCCESS(Status))
        goto Done;
    if (Standard.Directory)
    {
        Status = STATUS_FILE_IS_A_DIRECTORY;
        goto Done;
    }
    if (Offset == -1)
    {
        Status = IoQueryFileInformation(File, FilePositionInformation, sizeof(Position), &Position, &Returned);
        if (!NT_SUCCESS(Status))
            goto Done;
        Offset = Position.CurrentByteOffset.QuadPart;
    }
    if (Offset < 0 || Offset > Standard.EndOfFile.QuadPart)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Done;
    }
    Available = Standard.EndOfFile.QuadPart - Offset;
    if (Length ? Length > Available : Available > AFD_TP_MAX_LENGTH)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Done;
    }
    Segment->Offset.QuadPart = Offset;
    Segment->Length = Length ? Length : (ULONG)Available;
    if (!Segment->Length)
        goto Done;
    Status = ObOpenObjectByPointer(File, OBJ_KERNEL_HANDLE, NULL, FILE_READ_DATA,
                                   *IoFileObjectType, KernelMode, &FileHandle);
    if (!NT_SUCCESS(Status))
        goto Done;
    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateSection(&Segment->Section, SECTION_MAP_READ, &Attributes,
                             NULL, PAGE_READONLY, SEC_COMMIT, FileHandle);
    ZwClose(FileHandle);
Done:
    ObDereferenceObject(File);
    return Status;
}

static NTSTATUS
AfdCaptureTransmitMemory(AFD_TRANSMIT_SEGMENT *Segment, PVOID Buffer, ULONG Length, KPROCESSOR_MODE Mode)
{
    PMDL Mdl;
    NTSTATUS Status = STATUS_SUCCESS;
    if (!Length)
        return STATUS_SUCCESS;
    Mdl = IoAllocateMdl(Buffer, Length, FALSE, FALSE, NULL);
    if (!Mdl)
        return STATUS_INSUFFICIENT_RESOURCES;
    _SEH2_TRY
    {
        MmProbeAndLockPages(Mdl, Mode, IoReadAccess);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (NT_SUCCESS(Status))
    {
        Segment->Mdl = Mdl;
        Segment->Length = Length;
    }
    else
        IoFreeMdl(Mdl);
    return Status;
}

/* Copies Want bytes starting at Position within the current segment into Dest.
 * Does not advance Position; the caller accounts consumed bytes itself. */
static NTSTATUS
AfdReadTransmitBytes(AFD_TRANSMIT *Transfer, PUCHAR Dest, ULONG Position, ULONG Want)
{
    AFD_TRANSMIT_SEGMENT *Segment = &Transfer->Segment[Transfer->Index];
    ULONG Delta;
    LARGE_INTEGER Offset;
    SIZE_T ViewSize;
    PVOID View = NULL;
    NTSTATUS Status;

    if (Segment->Mdl)
    {
        PUCHAR Address = MmGetSystemAddressForMdlSafe(Segment->Mdl, NormalPagePriority);
        if (!Address)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlCopyMemory(Dest, Address + Position, Want);
        return STATUS_SUCCESS;
    }
    Offset.QuadPart = Segment->Offset.QuadPart + Position;
    Delta = Offset.LowPart & 0xffff;
    Offset.QuadPart -= Delta;
    ViewSize = (SIZE_T)Delta + Want;
    Status = ZwMapViewOfSection(Segment->Section, ZwCurrentProcess(), &View, 0, 0,
                                &Offset, &ViewSize, ViewUnmap, 0, PAGE_READONLY);
    if (!NT_SUCCESS(Status))
        return Status;
    _SEH2_TRY
    {
        RtlCopyMemory(Dest, (PUCHAR)View + Delta, Want);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ZwUnmapViewOfSection(ZwCurrentProcess(), View);
    return Status;
}

static NTSTATUS
AfdReadTransmitChunk(AFD_TRANSMIT *Transfer, ULONG Want)
{
    if (!Transfer->Buffer)
    {
        Transfer->Buffer = ExAllocatePoolWithTag(PagedPool, Transfer->ChunkSize, TAG_AFD_DATA_BUFFER);
        if (!Transfer->Buffer)
            return STATUS_INSUFFICIENT_RESOURCES;
    }
    return AfdReadTransmitBytes(Transfer, Transfer->Buffer, Transfer->Position, Want);
}

static NTSTATUS NTAPI
AfdTransmitDatagramComplete(PDEVICE_OBJECT Device, PIRP Irp, PVOID Context)
{
    AFD_TRANSMIT_DGRAM_IO *Io = Context;

    UNREFERENCED_PARAMETER(Device);
    Io->Status = Irp->IoStatus.Status;
    Io->Information = Irp->IoStatus.Information;
    KeSetEvent(&Io->Event, IO_NETWORK_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

/* Sends one assembled datagram and waits for the transport to hand back the
 * request. Runs inside the transmit work item, so blocking here serializes
 * only this transfer. */
static NTSTATUS
AfdSendTransmitDatagram(PAFD_FCB Fcb, PTDI_CONNECTION_INFORMATION Target,
                        PUCHAR Buffer, ULONG Length, ULONG *Sent)
{
    AFD_TRANSMIT_DGRAM_IO Io;
    PIRP Irp = NULL;
    NTSTATUS Status;

    KeInitializeEvent(&Io.Event, NotificationEvent, FALSE);
    Status = TdiSendDatagram(&Irp, Fcb->AddressFile.Object, (PCHAR)Buffer, Length,
                             Target, AfdTransmitDatagramComplete, &Io);
    if (Status != STATUS_PENDING)
        return Status;
    KeWaitForSingleObject(&Io.Event, Executive, KernelMode, FALSE, NULL);
    if (!NT_SUCCESS(Io.Status))
        return Io.Status;
    *Sent += Io.Information;
    return STATUS_SUCCESS;
}

/* Returns a socket whose transfer ended with TF_REUSE_SOCKET to the bound
 * state: the dead connection endpoint goes back to the transport, the
 * transfer windows are released and the connection state is reset, so the
 * socket can be handed to the establishing call (AcceptEx or ConnectEx)
 * again. Runs with the state lock held; the receive stream must already be
 * over and drained, which also guarantees no transport receive is in
 * flight. */
static VOID
AfdTransmitReuseTeardown(AFD_TRANSMIT *Transfer, PAFD_FCB Fcb)
{
    ASSERT(Fcb->TdiReceiveClosed);
    ASSERT(!Fcb->ReceiveIrp.InFlightRequest);

    Fcb->ReuseTransfer = NULL;
    TdiDisassociateAddressFile(Fcb->Connection.Object);
    ObDereferenceObject(Fcb->Connection.Object);
    Fcb->Connection.Object = NULL;
    ZwClose(Fcb->Connection.Handle);
    Fcb->Connection.Handle = INVALID_HANDLE_VALUE;

    ExFreePoolWithTag(Fcb->Recv.Window, TAG_AFD_DATA_BUFFER);
    Fcb->Recv.Window = NULL;
    Fcb->Recv.Content = 0;
    Fcb->Recv.BytesUsed = 0;
    Fcb->ReceiveWindowAllocationSize = 0;
    ExFreePoolWithTag(Fcb->Send.Window, TAG_AFD_DATA_BUFFER);
    Fcb->Send.Window = NULL;
    Fcb->Send.Content = 0;
    Fcb->Send.BytesUsed = 0;

    if (Fcb->RemoteAddress)
    {
        ExFreePoolWithTag(Fcb->RemoteAddress, TAG_AFD_TRANSPORT_ADDRESS);
        Fcb->RemoteAddress = NULL;
    }

    Fcb->SendClosed = FALSE;
    Fcb->TdiReceiveClosed = FALSE;
    Fcb->ReceiveShutdown = FALSE;
    Fcb->LastReceiveStatus = STATUS_SUCCESS;
    Fcb->PollState = 0;
    Fcb->SharedData.State = SOCKET_STATE_BOUND;
}

/* Completion condition of a TF_REUSE_SOCKET transfer: the remote end has
 * closed its side of the connection and every byte it sent before that has
 * been read. Both the receive-close indication and the application drain
 * can arrive in either order, so every state change that can finish the
 * wait calls here: the receive completion, the receive ioctl paths and the
 * transmit disconnect completion itself. Runs with the state lock held. */
VOID
AfdTransmitReuseCheck(PAFD_FCB Fcb)
{
    AFD_TRANSMIT *Transfer = Fcb->ReuseTransfer;
    PIRP TransmitIrp;

    if (!Transfer)
        return;
    if (Fcb->SharedData.State != SOCKET_STATE_CONNECTED)
        return;
    if (!Fcb->TdiReceiveClosed)
        return;
    if (Fcb->Recv.Content != Fcb->Recv.BytesUsed)
        return;
    Fcb->ReuseTransfer = NULL;
    /* The transmit work item can still be unwinding on another processor
     * when the disconnect completion satisfies the gate, so the teardown
     * runs on its own item rather than reusing a busy one. */
    IoQueueWorkItem(Transfer->ReuseWork, AfdTransmitReuseWorker, DelayedWorkQueue, Transfer);
}


/* Receive-side completion and application receive dispatch are transport
 * callback paths. The endpoint close involved in reuse teardown can itself
 * re-enter tcpip and complete transport requests, so it is deferred to this
 * worker; the transmit IRP is completed only after the endpoint is reusable.
 * The IRP keeps the file object alive for the whole wait, so the FCB memory
 * itself cannot go away here, but a close in flight can already have run the
 * endpoint down: in that case the reuse is pointless, nothing is reset, and
 * the transfer just reports the closure. */
static VOID NTAPI
AfdTransmitReuseWorker(PDEVICE_OBJECT Device, PVOID Context)
{
    AFD_TRANSMIT *Transfer = Context;
    PAFD_FCB Fcb = Transfer->Fcb;
    PIRP TransmitIrp = Transfer->Irp;
    NTSTATUS Status = STATUS_FILE_CLOSED;

    UNREFERENCED_PARAMETER(Device);
    if (SocketAcquireStateLock(Fcb))
    {
        if (Fcb->SharedData.State == SOCKET_STATE_CONNECTED && Fcb->Connection.Object)
        {
            AfdTransmitReuseTeardown(Transfer, Fcb);
            Status = STATUS_SUCCESS;
        }
        SocketStateUnlock(Fcb);
    }
    TransmitIrp->IoStatus.Status = Status;
    TransmitIrp->IoStatus.Information = NT_SUCCESS(Status) ? Transfer->Sent : 0;
    AfdFreeTransmit(Transfer);
    IoCompleteRequest(TransmitIrp, IO_NETWORK_INCREMENT);
}

/* Fails a TF_REUSE_SOCKET transmit whose socket is being closed before the
 * receive side finished its graceful closure: the wait can never end once
 * the application handle is gone, so the transfer completes with the rest of
 * the endpoint teardown. Runs with the state lock held. */
VOID
AfdTransmitReuseAbort(PAFD_FCB Fcb)
{
    AFD_TRANSMIT *Transfer = Fcb->ReuseTransfer;
    PIRP TransmitIrp;

    if (!Transfer)
        return;
    Fcb->ReuseTransfer = NULL;
    TransmitIrp = Transfer->Irp;
    TransmitIrp->IoStatus.Status = STATUS_FILE_CLOSED;
    TransmitIrp->IoStatus.Information = 0;
    AfdFreeTransmit(Transfer);
    IoCompleteRequest(TransmitIrp, IO_NETWORK_INCREMENT);
}

/* Completion of the transport disconnect that ends a stream transfer. The
 * transmit IRP spent the disconnect outside every queue, owned by this
 * request, so completing it here cannot lose it; the transfer itself is the
 * completion context and dies with the completion. With TF_REUSE_SOCKET the
 * completion instead waits for the graceful closure of the receive side and
 * the application drain, as documented, before the socket is reset. */
static NTSTATUS NTAPI
AfdTransmitDisconnectComplete(PDEVICE_OBJECT Device, PIRP Irp, PVOID Context)
{
    AFD_TRANSMIT *Transfer = Context;
    PAFD_FCB Fcb = Transfer->Fcb;
    PIRP TransmitIrp = Transfer->Irp;
    NTSTATUS Status = Irp->IoStatus.Status;

    UNREFERENCED_PARAMETER(Device);
    if (NT_SUCCESS(Status) && (Transfer->DisconnectFlags & AFD_TP_REUSE))
    {
        if (SocketAcquireStateLock(Fcb))
        {
            ASSERT(Fcb->DisconnectIrp.InFlightRequest == Irp);
            Fcb->DisconnectIrp.InFlightRequest = NULL;
            ASSERT(!Fcb->ReuseTransfer);
            Fcb->ReuseTransfer = Transfer;
            AfdTransmitReuseCheck(Fcb);
            if (Fcb->TdiRundownEvent) AfdSignalTdiRundown(Fcb);
            SocketStateUnlock(Fcb);
            return STATUS_SUCCESS;
        }
    }
    else if (SocketAcquireStateLock(Fcb))
    {
        ASSERT(Fcb->DisconnectIrp.InFlightRequest == Irp);
        Fcb->DisconnectIrp.InFlightRequest = NULL;
        if (Fcb->TdiRundownEvent) AfdSignalTdiRundown(Fcb);
        SocketStateUnlock(Fcb);
    }
    TransmitIrp->IoStatus.Status = Status;
    TransmitIrp->IoStatus.Information = NT_SUCCESS(Status) ? Transfer->Sent : 0;
    AfdFreeTransmit(Transfer);
    IoCompleteRequest(TransmitIrp, IO_NETWORK_INCREMENT);
    return STATUS_SUCCESS;
}

/* Starts the graceful send-side disconnect that ends a stream transfer, with
 * the state lock held and every byte already accepted by the transport. The
 * worker must not wait for the network here: the transport finishes the
 * disconnect from its own work items, which a blocked worker would starve.
 * The transmit IRP leaves the send queue instead and is completed by
 * AfdTransmitDisconnectComplete, so completion ordering still guarantees
 * that the send direction is closed by the time userspace sees it. */
static NTSTATUS
AfdTransmitDisconnectStart(AFD_TRANSMIT *Transfer, PAFD_FCB Fcb, PIRP Irp)
{
    LARGE_INTEGER Timeout;
    NTSTATUS Status;
    BOOLEAN AtHead, Cancelled;
    KIRQL OldIrql;

    /* Every byte is already with the transport, so this is the point of no
     * return: userspace can no longer retract the transfer. */
    IoAcquireCancelSpinLock(&OldIrql);
    IoSetCancelRoutine(Irp, NULL);
    Cancelled = Irp->Cancel;
    IoReleaseCancelSpinLock(OldIrql);
    if (Cancelled)
        return STATUS_CANCELLED;
    AtHead = Fcb->PendingIrpList[FUNCTION_SEND].Flink == &Irp->Tail.Overlay.ListEntry;
    if (!IsListEmpty(&Irp->Tail.Overlay.ListEntry))
    {
        RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
        InitializeListHead(&Irp->Tail.Overlay.ListEntry);
    }
    if (AtHead)
        AfdAdvanceSendQueue(Fcb, 0);

    Fcb->SendClosed = TRUE;
    Fcb->PollState &= ~AFD_EVENT_SEND;

    Timeout.QuadPart = -1000000LL;
    Status = TdiDisconnect(&Fcb->DisconnectIrp.InFlightRequest, Fcb->Connection.Object,
                           &Timeout, TDI_DISCONNECT_RELEASE,
                           AfdTransmitDisconnectComplete, Transfer, NULL, NULL);
    if (Status == STATUS_PENDING)
        return STATUS_PENDING;

    /* The request never reached the transport; hand the transmit back to the
     * worker so it completes the IRP with this error. */
    Fcb->DisconnectIrp.InFlightRequest = NULL;
    return Status;
}

/* Length of the message that starts at the current position: every element up
 * to and including the next one carrying TP_ELEMENT_EOP, or the remaining
 * elements when none of them does. */
static ULONG
AfdTransmitMessageLength(AFD_TRANSMIT *Transfer, ULONG *Elements)
{
    ULONG i, Length = Transfer->Segment[Transfer->Index].Length - Transfer->Position;

    *Elements = 1;
    if (Transfer->Segment[Transfer->Index].Flags & AFD_TP_EOP)
        return Length;
    for (i = Transfer->Index + 1; i < Transfer->Count; ++i)
    {
        Length += Transfer->Segment[i].Length;
        ++*Elements;
        if (Transfer->Segment[i].Flags & AFD_TP_EOP)
            break;
    }
    return Length;
}

/* Connectionless transmit loop: assembles one datagram per EOP-delimited
 * message and hands it to the transport in order. */
static NTSTATUS
AfdTransmitDatagrams(AFD_TRANSMIT *Transfer, PAFD_FCB Fcb)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG MessageElements, MessageLength, Copied, Sent = 0;
    PUCHAR Message = NULL;

    while (Transfer->Index < Transfer->Count)
    {
        while (Transfer->Index < Transfer->Count &&
               Transfer->Position == Transfer->Segment[Transfer->Index].Length)
        {
            ++Transfer->Index;
            Transfer->Position = 0;
        }
        if (Transfer->Index == Transfer->Count)
            break;
        if (Transfer->Irp->Cancel || Fcb->CleanedUp)
        {
            Status = STATUS_CANCELLED;
            break;
        }
        if (!NT_SUCCESS(Transfer->Status))
        {
            Status = Transfer->Status;
            break;
        }
        MessageLength = AfdTransmitMessageLength(Transfer, &MessageElements);
        if (!MessageLength)
        {
            Transfer->Position = Transfer->Segment[Transfer->Index].Length;
            continue;
        }
        Message = ExAllocatePoolWithTag(NonPagedPool, MessageLength, TAG_AFD_DATA_BUFFER);
        if (!Message)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            break;
        }
        Copied = 0;
        while (Copied < MessageLength && MessageElements)
        {
            ULONG Left = Transfer->Segment[Transfer->Index].Length - Transfer->Position;
            ULONG Want = min(MessageLength - Copied, Left);

            Status = AfdReadTransmitBytes(Transfer, Message + Copied, Transfer->Position, Want);
            if (!NT_SUCCESS(Status))
                break;
            Copied += Want;
            Transfer->Position += Want;
            if (Transfer->Position == Transfer->Segment[Transfer->Index].Length)
            {
                ++Transfer->Index;
                Transfer->Position = 0;
                --MessageElements;
            }
        }
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Message, TAG_AFD_DATA_BUFFER);
            break;
        }
        Status = AfdSendTransmitDatagram(Fcb, Transfer->TargetAddress, Message, MessageLength, &Sent);
        ExFreePoolWithTag(Message, TAG_AFD_DATA_BUFFER);
        if (!NT_SUCCESS(Status))
            break;
    }
    Transfer->Sent = Sent;
    return Status;
}

static VOID NTAPI
AfdTransmitWorker(PDEVICE_OBJECT Device, PVOID Context)
{
    AFD_TRANSMIT *Transfer = Context;
    PAFD_FCB Fcb = Transfer->Fcb;
    PIRP Irp = Transfer->Irp;
    KIRQL OldIrql;
    ULONG Space, Bytes, Left;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN AtHead;

    UNREFERENCED_PARAMETER(Device);
    if (Fcb->Flags & AFD_ENDPOINT_CONNECTIONLESS)
    {
        /* UDP gives no ordering guarantees across independent sends, so
         * datagram transfers never wait on each other: every transfer sends
         * its messages as soon as its work item runs. */
        Status = AfdTransmitDatagrams(Transfer, Fcb);
        SocketAcquireStateLock(Fcb);
        goto Complete;
    }
    SocketAcquireStateLock(Fcb);
    for (;;)
    {
        if (Irp->Cancel || Fcb->CleanedUp)
            Status = STATUS_CANCELLED;
        else if (!NT_SUCCESS(Transfer->Status))
            Status = Transfer->Status;
        else if (Fcb->SendClosed)
            Status = STATUS_END_OF_FILE;
        else if (Fcb->SharedData.State != SOCKET_STATE_CONNECTED)
            Status = STATUS_INVALID_CONNECTION;
        if (!NT_SUCCESS(Status))
            break;
        AtHead = Fcb->PendingIrpList[FUNCTION_SEND].Flink == &Irp->Tail.Overlay.ListEntry;
        if (AtHead)
        {
            while (Transfer->Index < Transfer->Count &&
                   Transfer->Position == Transfer->Segment[Transfer->Index].Length)
            {
                ++Transfer->Index;
                Transfer->Position = 0;
            }
            if (Transfer->Index == Transfer->Count && (Transfer->WriteBehind || !Fcb->Send.BytesUsed))
                break;
        }
        Space = Fcb->Send.BytesUsed < Fcb->Send.Size ? Fcb->Send.Size - Fcb->Send.BytesUsed : 0;
        if (!AtHead || Transfer->Index == Transfer->Count || !Space)
        {
            IoAcquireCancelSpinLock(&OldIrql);
            if (Irp->Cancel)
            {
                IoReleaseCancelSpinLock(OldIrql);
                continue;
            }
            Transfer->Scheduled = FALSE;
            IoReleaseCancelSpinLock(OldIrql);
            SocketStateUnlock(Fcb);
            return;
        }
        if (Transfer->Buffered == Transfer->Consumed)
        {
            Left = Transfer->Segment[Transfer->Index].Length - Transfer->Position;
            Bytes = min(Transfer->ChunkSize, Left);
            SocketStateUnlock(Fcb);
            Status = AfdReadTransmitChunk(Transfer, Bytes);
            SocketAcquireStateLock(Fcb);
            Transfer->Buffered = Bytes;
            Transfer->Consumed = 0;
            continue;
        }
        Bytes = min(Space, Transfer->Buffered - Transfer->Consumed);
        RtlCopyMemory(Fcb->Send.Window + Fcb->Send.BytesUsed, Transfer->Buffer + Transfer->Consumed, Bytes);
        Fcb->Send.BytesUsed += Bytes;
        Transfer->Consumed += Bytes;
        Transfer->Position += Bytes;
        Transfer->Sent += Bytes;
        Status = AfdStartBufferedSend(Fcb);
        if (!NT_SUCCESS(Status))
            AfdFailSendQueue(Fcb, Status);
        else
            Status = STATUS_SUCCESS;
    }

    /* A disconnecting transfer takes the connection down once every byte
     * reached the transport. The disconnect runs asynchronously: the worker
     * returns without completing the transmit IRP, and the transport
     * disconnect completion completes it, so no work item ever blocks in a
     * network wait here. When a user disconnect already owns the connection
     * shutdown, it covers the transmit's disconnect semantics by itself. */
    if (NT_SUCCESS(Status) && (Transfer->DisconnectFlags & AFD_TP_DISCONNECT) &&
        !Irp->Cancel && !Fcb->CleanedUp && Fcb->Connection.Object &&
        !Fcb->DisconnectPending && !Fcb->DisconnectIrp.InFlightRequest)
    {
        Status = AfdTransmitDisconnectStart(Transfer, Fcb, Irp);
        if (Status == STATUS_PENDING)
        {
            SocketStateUnlock(Fcb);
            return;
        }
    }

Complete:
    IoAcquireCancelSpinLock(&OldIrql);
    IoSetCancelRoutine(Irp, NULL);
    if (Irp->Cancel)
        Status = STATUS_CANCELLED;
    IoReleaseCancelSpinLock(OldIrql);
    AtHead = Fcb->PendingIrpList[FUNCTION_SEND].Flink == &Irp->Tail.Overlay.ListEntry;
    if (!IsListEmpty(&Irp->Tail.Overlay.ListEntry))
        RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
    if (AtHead)
        AfdAdvanceSendQueue(Fcb, 0);
    SocketStateUnlock(Fcb);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = NT_SUCCESS(Status) ? Transfer->Sent : 0;
    AfdFreeTransmit(Transfer);
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
}

NTSTATUS
AfdTransmitPackets(PDEVICE_OBJECT Device, PIRP Irp, PIO_STACK_LOCATION Stack)
{
    PAFD_FCB Fcb = Stack->FileObject->FsContext;
    AFD_TPACKETS_INFO Info;
    AFD_TP_ELEMENT Element;
    AFD_TRANSMIT *Transfer = NULL;
    AFD_TRANSMIT_SEGMENT *Segment;
    PVOID Input = Stack->Parameters.DeviceIoControl.Type3InputBuffer;
    ULONG InputLength = Stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG i, Total = 0;
    SIZE_T Size;
    KIRQL OldIrql;
    NTSTATUS Status = STATUS_SUCCESS;
#ifdef _WIN64
    BOOLEAN Wow64 = AfdIs32bitIoctl(Irp);
#endif

    if (!Fcb)
        return LostSocket(Irp);
    _SEH2_TRY
    {
#ifdef _WIN64
        if (Wow64)
        {
            struct { ULONG Array, Count, Size, Flags; } Info32;
            if (InputLength < sizeof(Info32)) ExRaiseStatus(STATUS_INVALID_PARAMETER);
            if (Irp->RequestorMode != KernelMode) ProbeForRead(Input, sizeof(Info32), sizeof(ULONG));
            RtlCopyMemory(&Info32, Input, sizeof(Info32));
            Info.ElementArray = ULongToPtr(Info32.Array);
            Info.ElementCount = Info32.Count;
            Info.SendSize = Info32.Size;
            Info.Flags = Info32.Flags;
        }
        else
#endif
        {
            if (InputLength < sizeof(Info)) ExRaiseStatus(STATUS_INVALID_PARAMETER);
            if (Irp->RequestorMode != KernelMode) ProbeForRead(Input, sizeof(Info), TYPE_ALIGNMENT(AFD_TPACKETS_INFO));
            RtlCopyMemory(&Info, Input, sizeof(Info));
        }
        if (Info.ElementCount > (MAXULONG - FIELD_OFFSET(AFD_TRANSMIT, Segment)) / sizeof(*Segment) ||
            Info.ElementCount > MAXULONG / sizeof(Element) ||
            (Info.Flags & ~(AFD_TP_DISCONNECT | AFD_TP_REUSE | AFD_TP_WRITE_BEHIND | AFD_TP_SYSTEM | AFD_TP_APC)) ||
            ((Info.Flags & AFD_TP_REUSE) && !(Info.Flags & AFD_TP_DISCONNECT)) ||
            ((Info.Flags & AFD_TP_WRITE_BEHIND) && (Info.Flags & AFD_TP_DISCONNECT)))
            ExRaiseStatus(STATUS_INVALID_PARAMETER);
        /* TF_USE_SYSTEM_THREAD and TF_USE_KERNEL_APC only name the thread the
         * provider prefers for long transfers; every worker-driven transfer
         * already satisfies them, so they change nothing here. */
        if (Irp->RequestorMode != KernelMode && Info.ElementCount)
            ProbeForRead(Info.ElementArray, (SIZE_T)Info.ElementCount * sizeof(Element), sizeof(ULONG));
        Size = FIELD_OFFSET(AFD_TRANSMIT, Segment) + (SIZE_T)Info.ElementCount * sizeof(*Segment);
        Transfer = ExAllocatePoolWithQuotaTag(NonPagedPoolNx | POOL_QUOTA_FAIL_INSTEAD_OF_RAISE,
                                               Size, TAG_AFD_DATA_BUFFER);
        if (!Transfer)
            ExRaiseStatus(STATUS_INSUFFICIENT_RESOURCES);
        RtlZeroMemory(Transfer, Size);
        Transfer->Fcb = Fcb;
        Transfer->Irp = Irp;
        Transfer->Count = Info.ElementCount;
        Transfer->WriteBehind = !!(Info.Flags & AFD_TP_WRITE_BEHIND);
        Transfer->DisconnectFlags = Info.Flags & (AFD_TP_DISCONNECT | AFD_TP_REUSE);
        Transfer->ChunkSize = Info.SendSize ? min(Info.SendSize, AFD_TP_CHUNK) : AFD_TP_CHUNK;
        for (i = 0; i < Info.ElementCount; ++i)
        {
            RtlCopyMemory(&Element, (AFD_TP_ELEMENT *)Info.ElementArray + i, sizeof(Element));
            Segment = &Transfer->Segment[i];
            if (Element.Flags & ~(AFD_TP_MEMORY | AFD_TP_FILE | AFD_TP_EOP) ||
                Element.Length > AFD_TP_MAX_LENGTH - Total)
                ExRaiseStatus(STATUS_INVALID_PARAMETER);
            Segment->Flags = Element.Flags;
            switch (Element.Flags & ~AFD_TP_EOP)
            {
                case AFD_TP_MEMORY:
#ifdef _WIN64
                    if (Wow64) Element.Buffer = ULongToPtr(PtrToUlong(Element.Buffer));
#endif
                    Status = AfdCaptureTransmitMemory(Segment, Element.Buffer, Element.Length, Irp->RequestorMode);
                    break;
                case AFD_TP_FILE:
#ifdef _WIN64
                    if (Wow64) Element.File = LongToHandle(HandleToLong(Element.File));
#endif
                    Status = AfdCaptureTransmitFile(Segment, Element.File, Element.Offset.QuadPart,
                                                    Element.Length, Irp->RequestorMode);
                    break;
                default:
                    Status = STATUS_INVALID_PARAMETER;
            }
            if (!NT_SUCCESS(Status)) break;
            if (Segment->Length > AFD_TP_MAX_LENGTH - Total) ExRaiseStatus(STATUS_INVALID_PARAMETER);
            Total += Segment->Length;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        goto Fail;
    Transfer->Work = IoAllocateWorkItem(Device);
    Transfer->ReuseWork = IoAllocateWorkItem(Device);
    if (!Transfer->Work || !Transfer->ReuseWork)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Fail;
    }
    if (!SocketAcquireStateLock(Fcb))
    {
        Status = STATUS_FILE_CLOSED;
        goto Fail;
    }
    if (Fcb->CleanedUp || Fcb->SendClosed)
    {
        SocketStateUnlock(Fcb);
        Status = STATUS_INVALID_CONNECTION;
        goto Fail;
    }
    if (Fcb->Flags & AFD_ENDPOINT_CONNECTIONLESS)
    {
        /* Datagram sockets transmit through their default destination: the
         * socket has to be bound and connected, and disconnecting one is not
         * meaningful. */
        if (Info.Flags & AFD_TP_DISCONNECT)
        {
            SocketStateUnlock(Fcb);
            Status = STATUS_INVALID_PARAMETER;
            goto Fail;
        }
        if (!Fcb->RemoteAddress || Fcb->SharedData.State != SOCKET_STATE_BOUND)
        {
            SocketStateUnlock(Fcb);
            Status = STATUS_INVALID_CONNECTION;
            goto Fail;
        }
        Status = TdiBuildConnectionInfo(&Transfer->TargetAddress, Fcb->RemoteAddress);
        if (!NT_SUCCESS(Status))
        {
            SocketStateUnlock(Fcb);
            goto Fail;
        }
    }
    else if (Fcb->SharedData.State != SOCKET_STATE_CONNECTED)
    {
        SocketStateUnlock(Fcb);
        Status = STATUS_INVALID_CONNECTION;
        goto Fail;
    }
    if (Fcb->PollState & (AFD_EVENT_CLOSE | AFD_EVENT_ABORT))
    {
        Status = Fcb->PollStatus[FD_CLOSE_BIT];
        SocketStateUnlock(Fcb);
        if (NT_SUCCESS(Status))
            Status = STATUS_CONNECTION_RESET;
        goto Fail;
    }
    Irp->Tail.Overlay.DriverContext[0] = Transfer;
    IoMarkIrpPending(Irp);
    InsertTailList(&Fcb->PendingIrpList[FUNCTION_SEND], &Irp->Tail.Overlay.ListEntry);
    Fcb->PollState &= ~AFD_EVENT_SEND;
    IoAcquireCancelSpinLock(&OldIrql);
    if (!Irp->Cancel)
        IoSetCancelRoutine(Irp, AfdCancelTransmit);
    AfdScheduleTransmit(Transfer);
    IoReleaseCancelSpinLock(OldIrql);
    SocketStateUnlock(Fcb);
    return STATUS_PENDING;
Fail:
    if (Transfer) AfdFreeTransmit(Transfer);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
    return Status;
}
