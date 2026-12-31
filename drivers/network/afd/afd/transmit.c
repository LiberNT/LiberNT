/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     TransmitFile requests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"

NTKERNELAPI
NTSTATUS
NTAPI
LntReadFileAt(HANDLE FileHandle, HANDLE Event, PIO_STATUS_BLOCK IoStatusBlock,
              PVOID Buffer, ULONG Length, PLARGE_INTEGER ByteOffset);

#define AFD_TRANSMIT_PACKET_LENGTH (64 * 1024)

/* A transmit-packet element after capture: memory contents are owned kernel
 * copies, file objects are referenced, user layout differences are resolved. */
typedef struct _AFD_TRANSMIT_PKT_ELEMENT
{
    ULONG Flags;
    ULONG Length;
    PVOID CapturedBuffer;
    PFILE_OBJECT FileObject;
    LARGE_INTEGER FileOffset;
} AFD_TRANSMIT_PKT_ELEMENT, *PAFD_TRANSMIT_PKT_ELEMENT;

typedef struct _AFD_TRANSMIT_CONTEXT
{
    KSPIN_LOCK Lock;
    LONG References;
    BOOLEAN Cancelled;
    PIRP SendIrp;
    KEVENT SendDone;
    PIRP Irp;
    PFILE_OBJECT SocketObject;
    PDEVICE_OBJECT DeviceObject;
    PFILE_OBJECT FileObject;
    LARGE_INTEGER Offset;
    ULONG WriteLength;
    ULONG PacketLength;
    ULONG Flags;
    PVOID Head;
    ULONG HeadLength;
    PVOID Tail;
    ULONG TailLength;
    AFD_WSABUF SendBuffer;
    AFD_SEND_INFO SendInfo;
    AFD_DISCONNECT_INFO DisconnectInfo;
    ULONG ElementCount;
    PAFD_TRANSMIT_PKT_ELEMENT Elements;
} AFD_TRANSMIT_CONTEXT, *PAFD_TRANSMIT_CONTEXT;

static
VOID
AfdDereferenceTransmit(PAFD_TRANSMIT_CONTEXT Context)
{
    LONG References = InterlockedDecrement(&Context->References);

    ASSERT(References >= 0);
    if (References)
        return;

    ASSERT(Context->SendIrp == NULL);
    ASSERT(Context->Head == NULL);
    ASSERT(Context->Tail == NULL);
    ASSERT(Context->FileObject == NULL);
    ExFreePoolWithTag(Context, TAG_AFD_TRANSMIT);
}

static
VOID
NTAPI
AfdCancelTransmit(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PAFD_TRANSMIT_CONTEXT Context = Irp->Tail.Overlay.DriverContext[0];
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);

    ASSERT(Context != NULL);
    ASSERT(Context->Irp == Irp);
    IoReleaseCancelSpinLock(Irp->CancelIrql);

    KeAcquireSpinLock(&Context->Lock, &OldIrql);
    Context->Cancelled = TRUE;
    if (Context->SendIrp)
        IoCancelIrp(Context->SendIrp);
    KeReleaseSpinLock(&Context->Lock, OldIrql);

    AfdDereferenceTransmit(Context);
}

static
VOID
AfdStopTransmitCancel(PAFD_TRANSMIT_CONTEXT Context)
{
    KIRQL CancelIrql;

    if (IoSetCancelRoutine(Context->Irp, NULL))
    {
        AfdDereferenceTransmit(Context);
        return;
    }

    /* The cancel routine reads the IRP until it drops the cancel lock */
    IoAcquireCancelSpinLock(&CancelIrql);
    IoReleaseCancelSpinLock(CancelIrql);
}

static
NTSTATUS
NTAPI
AfdTransmitCallComplete(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Parameter)
{
    PAFD_TRANSMIT_CONTEXT Context = Parameter;

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);

    KeSetEvent(&Context->SendDone, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
NTSTATUS
AfdTransmitCall(PAFD_TRANSMIT_CONTEXT Context, ULONG Code, PVOID Input, ULONG InputLength, PULONG_PTR Information)
{
    PIO_STACK_LOCATION IrpSp;
    NTSTATUS Status;
    KIRQL OldIrql;
    PIRP Irp;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Input != NULL);
    ASSERT(InputLength != 0);

    *Information = 0;
    Irp = IoAllocateIrp(Context->DeviceObject->StackSize, FALSE);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;

    Irp->RequestorMode = KernelMode;
    Irp->Tail.Overlay.Thread = PsGetCurrentThread();
    Irp->Tail.Overlay.OriginalFileObject = Context->SocketObject;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Irp->IoStatus.Information = 0;

    IrpSp = IoGetNextIrpStackLocation(Irp);
    IrpSp->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    IrpSp->FileObject = Context->SocketObject;
    IrpSp->Parameters.DeviceIoControl.IoControlCode = Code;
    IrpSp->Parameters.DeviceIoControl.InputBufferLength = InputLength;
    IrpSp->Parameters.DeviceIoControl.OutputBufferLength = 0;
    IrpSp->Parameters.DeviceIoControl.Type3InputBuffer = Input;
    IoSetCompletionRoutine(Irp, AfdTransmitCallComplete, Context, TRUE, TRUE, TRUE);
    KeClearEvent(&Context->SendDone);

    KeAcquireSpinLock(&Context->Lock, &OldIrql);
    if (Context->Cancelled)
    {
        KeReleaseSpinLock(&Context->Lock, OldIrql);
        IoFreeIrp(Irp);
        return STATUS_CANCELLED;
    }
    ASSERT(Context->SendIrp == NULL);
    Context->SendIrp = Irp;
    KeReleaseSpinLock(&Context->Lock, OldIrql);

    (VOID)IoCallDriver(Context->DeviceObject, Irp);
    KeWaitForSingleObject(&Context->SendDone, Executive, KernelMode, FALSE, NULL);

    KeAcquireSpinLock(&Context->Lock, &OldIrql);
    ASSERT(Context->SendIrp == Irp);
    Context->SendIrp = NULL;
    KeReleaseSpinLock(&Context->Lock, OldIrql);

    Status = Irp->IoStatus.Status;
    *Information = Irp->IoStatus.Information;
    ASSERT(Status != STATUS_PENDING);
    IoFreeIrp(Irp);
    return Status;
}

static
NTSTATUS
AfdTransmitSend(PAFD_TRANSMIT_CONTEXT Context, PVOID Buffer, ULONG Length, PULONG_PTR Total)
{
    ULONG_PTR Sent;
    NTSTATUS Status;

    ASSERT(Buffer != NULL);

    while (Length)
    {
        Context->SendBuffer.buf = Buffer;
        Context->SendBuffer.len = Length;
        Context->SendInfo.BufferArray = &Context->SendBuffer;
        Context->SendInfo.BufferCount = 1;
        Context->SendInfo.AfdFlags = AFD_OVERLAPPED;
        Context->SendInfo.TdiFlags = 0;

        Status = AfdTransmitCall(Context, IOCTL_AFD_SEND, &Context->SendInfo, sizeof(Context->SendInfo), &Sent);
        if (!NT_SUCCESS(Status))
            return Status;
        ASSERT(Sent <= Length);
        if (!Sent)
            return STATUS_UNSUCCESSFUL;

        *Total += Sent;
        Buffer = (PUCHAR)Buffer + Sent;
        Length -= (ULONG)Sent;
    }

    return STATUS_SUCCESS;
}

static
NTSTATUS
AfdTransmitFileData(PAFD_TRANSMIT_CONTEXT Context, PULONG_PTR Total)
{
    OBJECT_ATTRIBUTES Attributes;
    LARGE_INTEGER Offset = Context->Offset;
    IO_STATUS_BLOCK Iosb;
    HANDLE FileHandle, EventHandle;
    ULONG Done = 0, Length;
    NTSTATUS Status;
    PVOID Buffer;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Context->FileObject != NULL);
    ASSERT(Context->PacketLength != 0);

    Buffer = ExAllocatePoolWithTag(PagedPool, Context->PacketLength, TAG_AFD_TRANSMIT);
    if (!Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = ObOpenObjectByPointer(Context->FileObject, OBJ_KERNEL_HANDLE, NULL, GENERIC_READ,
                                   *IoFileObjectType, KernelMode, &FileHandle);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Buffer, TAG_AFD_TRANSMIT);
        return Status;
    }

    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateEvent(&EventHandle, EVENT_ALL_ACCESS, &Attributes, NotificationEvent, FALSE);
    if (!NT_SUCCESS(Status))
    {
        ZwClose(FileHandle);
        ExFreePoolWithTag(Buffer, TAG_AFD_TRANSMIT);
        return Status;
    }

    while (!Context->WriteLength || Done < Context->WriteLength)
    {
        Length = Context->PacketLength;
        if (Context->WriteLength && Context->WriteLength - Done < Length)
            Length = Context->WriteLength - Done;

        ZwClearEvent(EventHandle);
        Status = LntReadFileAt(FileHandle, EventHandle, &Iosb, Buffer, Length, &Offset);
        if (Status == STATUS_PENDING)
        {
            ZwWaitForSingleObject(EventHandle, FALSE, NULL);
            Status = Iosb.Status;
        }
        if (Status == STATUS_END_OF_FILE)
        {
            Status = STATUS_SUCCESS;
            break;
        }
        if (!NT_SUCCESS(Status))
            break;
        ASSERT(Iosb.Information <= Length);
        if (!Iosb.Information)
            break;

        Status = AfdTransmitSend(Context, Buffer, (ULONG)Iosb.Information, Total);
        if (!NT_SUCCESS(Status))
            break;

        Offset.QuadPart += Iosb.Information;
        Done += (ULONG)Iosb.Information;
    }

    ZwClose(EventHandle);
    ZwClose(FileHandle);
    ExFreePoolWithTag(Buffer, TAG_AFD_TRANSMIT);
    return Status;
}

static
VOID
NTAPI
AfdTransmitThread(PVOID Parameter)
{
    PAFD_TRANSMIT_CONTEXT Context = Parameter;
    PIRP Irp = Context->Irp;
    PFILE_OBJECT SocketObject = Context->SocketObject;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG_PTR Total = 0, Information;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Context->References > 0);

    if (Context->HeadLength)
        Status = AfdTransmitSend(Context, Context->Head, Context->HeadLength, &Total);

    if (NT_SUCCESS(Status) && Context->FileObject)
        Status = AfdTransmitFileData(Context, &Total);

    if (NT_SUCCESS(Status) && Context->TailLength)
        Status = AfdTransmitSend(Context, Context->Tail, Context->TailLength, &Total);

    if (NT_SUCCESS(Status) && (Context->Flags & AFD_TF_DISCONNECT))
    {
        Context->DisconnectInfo.DisconnectType = AFD_DISCONNECT_SEND;
        Context->DisconnectInfo.Timeout.QuadPart = -1000000LL;
        Status = AfdTransmitCall(Context, IOCTL_AFD_DISCONNECT, &Context->DisconnectInfo,
                                 sizeof(Context->DisconnectInfo), &Information);
    }

    if (Context->Head)
    {
        ExFreePoolWithTag(Context->Head, TAG_AFD_TRANSMIT);
        Context->Head = NULL;
    }
    if (Context->Tail)
    {
        ExFreePoolWithTag(Context->Tail, TAG_AFD_TRANSMIT);
        Context->Tail = NULL;
    }
    if (Context->FileObject)
    {
        ObDereferenceObject(Context->FileObject);
        Context->FileObject = NULL;
    }

    AfdStopTransmitCancel(Context);

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Total;
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);

    ObDereferenceObject(SocketObject);
    AfdDereferenceTransmit(Context);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
NTSTATUS
AfdCaptureTransmitBuffer(PIRP Irp, ULONGLONG Address, ULONG Length, PVOID *Captured)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PVOID Source = (PVOID)(ULONG_PTR)Address;
    PVOID Buffer;

    *Captured = NULL;
    if (!Length)
        return STATUS_SUCCESS;
    if ((ULONGLONG)(ULONG_PTR)Address != Address)
        return STATUS_INVALID_PARAMETER;

    Buffer = ExAllocatePoolWithTag(PagedPool, Length, TAG_AFD_TRANSMIT);
    if (!Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;

    _SEH2_TRY
    {
        if (Irp->RequestorMode != KernelMode)
            ProbeForRead(Source, Length, sizeof(UCHAR));
        RtlCopyMemory(Buffer, Source, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Buffer, TAG_AFD_TRANSMIT);
        return Status;
    }

    *Captured = Buffer;
    return STATUS_SUCCESS;
}

static
VOID
AfdReleaseTransmitCapture(PAFD_TRANSMIT_CONTEXT Context)
{
    if (Context->Head)
        ExFreePoolWithTag(Context->Head, TAG_AFD_TRANSMIT);
    if (Context->Tail)
        ExFreePoolWithTag(Context->Tail, TAG_AFD_TRANSMIT);
    if (Context->FileObject)
        ObDereferenceObject(Context->FileObject);
    Context->Head = NULL;
    Context->Tail = NULL;
    Context->FileObject = NULL;
}

NTSTATUS
NTAPI
AfdTransmitFile(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    PAFD_FCB FCB = FileObject->FsContext;
    PAFD_TRANSMIT_FILE_INFO Info = Irp->AssociatedIrp.SystemBuffer;
    PAFD_TRANSMIT_CONTEXT Context;
    HANDLE ThreadHandle;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DeviceObject);

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);

    if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(*Info) || !Info)
        return UnlockAndMaybeComplete(FCB, STATUS_INVALID_PARAMETER, Irp, 0);

    if (FCB->CleanedUp)
        return UnlockAndMaybeComplete(FCB, STATUS_FILE_CLOSED, Irp, 0);

    if ((FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS) || FCB->SharedData.State != SOCKET_STATE_CONNECTED)
        return UnlockAndMaybeComplete(FCB, STATUS_INVALID_CONNECTION, Irp, 0);

    ASSERT(FCB->Mutex.OwnerThread == KeGetCurrentThread());
    if (FCB->SendClosed)
        return UnlockAndMaybeComplete(FCB, STATUS_INVALID_DEVICE_STATE, Irp, 0);

    SocketStateUnlock(FCB);

    if ((ULONGLONG)(ULONG_PTR)Info->FileHandle != Info->FileHandle)
    {
        Irp->IoStatus.Status = STATUS_INVALID_HANDLE;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INVALID_HANDLE;
    }

    Context = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Context), TAG_AFD_TRANSMIT);
    if (!Context)
    {
        Irp->IoStatus.Status = STATUS_INSUFFICIENT_RESOURCES;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    KeInitializeSpinLock(&Context->Lock);
    KeInitializeEvent(&Context->SendDone, NotificationEvent, FALSE);
    Context->Irp = Irp;
    Context->SocketObject = FileObject;
    Context->DeviceObject = IoGetRelatedDeviceObject(FileObject);
    Context->Offset = Info->Offset;
    Context->WriteLength = Info->WriteLength;
    Context->PacketLength = Info->SendPacketLength ? Info->SendPacketLength : AFD_TRANSMIT_PACKET_LENGTH;
    if (Context->PacketLength > AFD_TRANSMIT_PACKET_LENGTH)
        Context->PacketLength = AFD_TRANSMIT_PACKET_LENGTH;
    Context->Flags = Info->Flags;
    Context->HeadLength = Info->HeadLength;
    Context->TailLength = Info->TailLength;

    Status = AfdCaptureTransmitBuffer(Irp, Info->Head, Info->HeadLength, &Context->Head);
    if (NT_SUCCESS(Status))
        Status = AfdCaptureTransmitBuffer(Irp, Info->Tail, Info->TailLength, &Context->Tail);
    if (NT_SUCCESS(Status) && Info->FileHandle)
    {
        Status = ObReferenceObjectByHandle((HANDLE)(ULONG_PTR)Info->FileHandle, FILE_READ_DATA, *IoFileObjectType,
                                           Irp->RequestorMode, (PVOID *)&Context->FileObject, NULL);
    }
    if (NT_SUCCESS(Status) && Context->FileObject)
    {
        LARGE_INTEGER FileSize;

        if (NT_SUCCESS(FsRtlGetFileSize(Context->FileObject, &FileSize)))
        {
            if (Context->Offset.QuadPart < 0 || Context->Offset.QuadPart > FileSize.QuadPart)
                Status = STATUS_INVALID_PARAMETER;
            else if (Context->WriteLength && FileSize.QuadPart - Context->Offset.QuadPart < Context->WriteLength)
                Status = STATUS_END_OF_FILE;
        }
    }
    if (!NT_SUCCESS(Status))
    {
        AfdReleaseTransmitCapture(Context);
        ExFreePoolWithTag(Context, TAG_AFD_TRANSMIT);
        Irp->IoStatus.Status = Status;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    ObReferenceObject(FileObject);
    Context->References = 2;
    Irp->Tail.Overlay.DriverContext[0] = Context;
    IoMarkIrpPending(Irp);
    IoSetCancelRoutine(Irp, AfdCancelTransmit);
    if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL))
    {
        Context->Cancelled = TRUE;
        AfdDereferenceTransmit(Context);
    }

    Status = PsCreateSystemThread(&ThreadHandle, THREAD_ALL_ACCESS, NULL, NULL, NULL, AfdTransmitThread, Context);
    if (NT_SUCCESS(Status))
    {
        ZwClose(ThreadHandle);
        return STATUS_PENDING;
    }

    AfdReleaseTransmitCapture(Context);
    AfdStopTransmitCancel(Context);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    ObDereferenceObject(FileObject);
    AfdDereferenceTransmit(Context);
    return STATUS_PENDING;
}

/*
 * TransmitPackets: an ordered array of memory and file elements. Streams send
 * the elements in order; datagram sockets join the elements of one message
 * (up to TP_ELEMENT_EOP) into a single datagram.
 */

#define AFD_TRANSMIT_MAX_ELEMENTS 256

static
VOID
AfdReleaseTransmitPackets(PAFD_TRANSMIT_CONTEXT Context)
{
    ULONG i;

    if (!Context->Elements)
        return;

    for (i = 0; i < Context->ElementCount; i++)
    {
        if (Context->Elements[i].CapturedBuffer)
        {
            ExFreePoolWithTag(Context->Elements[i].CapturedBuffer, TAG_AFD_TRANSMIT);
            Context->Elements[i].CapturedBuffer = NULL;
        }
        if (Context->Elements[i].FileObject)
        {
            ObDereferenceObject(Context->Elements[i].FileObject);
            Context->Elements[i].FileObject = NULL;
        }
    }
    ExFreePoolWithTag(Context->Elements, TAG_AFD_TRANSMIT);
    Context->Elements = NULL;
}

/* Read one file element and send its contents; mirrors AfdTransmitFileData. */
static
NTSTATUS
AfdTransmitPktFileData(PAFD_TRANSMIT_CONTEXT Context, PAFD_TRANSMIT_PKT_ELEMENT Element, PULONG_PTR Total)
{
    OBJECT_ATTRIBUTES Attributes;
    LARGE_INTEGER Offset = Element->FileOffset;
    IO_STATUS_BLOCK Iosb;
    HANDLE FileHandle, EventHandle;
    ULONG Done = 0, Length;
    NTSTATUS Status;
    PVOID Buffer;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Element->FileObject != NULL);

    Buffer = ExAllocatePoolWithTag(PagedPool, Context->PacketLength, TAG_AFD_TRANSMIT);
    if (!Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = ObOpenObjectByPointer(Element->FileObject, OBJ_KERNEL_HANDLE, NULL, GENERIC_READ,
                                   *IoFileObjectType, KernelMode, &FileHandle);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Buffer, TAG_AFD_TRANSMIT);
        return Status;
    }

    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateEvent(&EventHandle, EVENT_ALL_ACCESS, &Attributes, NotificationEvent, FALSE);
    if (!NT_SUCCESS(Status))
    {
        ZwClose(FileHandle);
        ExFreePoolWithTag(Buffer, TAG_AFD_TRANSMIT);
        return Status;
    }

    while (!Element->Length || Done < Element->Length)
    {
        Length = Context->PacketLength;
        if (Element->Length && Element->Length - Done < Length)
            Length = Element->Length - Done;

        ZwClearEvent(EventHandle);
        Status = LntReadFileAt(FileHandle, EventHandle, &Iosb, Buffer, Length, &Offset);
        if (Status == STATUS_PENDING)
        {
            ZwWaitForSingleObject(EventHandle, FALSE, NULL);
            Status = Iosb.Status;
        }
        if (Status == STATUS_END_OF_FILE)
        {
            Status = STATUS_SUCCESS;
            break;
        }
        if (!NT_SUCCESS(Status))
            break;
        ASSERT(Iosb.Information <= Length);
        if (!Iosb.Information)
            break;

        Status = AfdTransmitSend(Context, Buffer, (ULONG)Iosb.Information, Total);
        if (!NT_SUCCESS(Status))
            break;

        Offset.QuadPart += Iosb.Information;
        Done += (ULONG)Iosb.Information;
    }

    ZwClose(EventHandle);
    ZwClose(FileHandle);
    ExFreePoolWithTag(Buffer, TAG_AFD_TRANSMIT);
    return Status;
}

/* Read a file element into a message assembly buffer at the given position; datagram path. */
static
NTSTATUS
AfdTransmitPktFileIntoBuffer(PAFD_TRANSMIT_CONTEXT Context, PAFD_TRANSMIT_PKT_ELEMENT Element,
                             PVOID Buffer, ULONG Capacity, PULONG Position)
{
    OBJECT_ATTRIBUTES Attributes;
    LARGE_INTEGER Offset = Element->FileOffset;
    IO_STATUS_BLOCK Iosb;
    HANDLE FileHandle, EventHandle;
    ULONG Done = 0, Length;
    NTSTATUS Status;

    ASSERT(Element->FileObject != NULL);

    Status = ObOpenObjectByPointer(Element->FileObject, OBJ_KERNEL_HANDLE, NULL, GENERIC_READ,
                                   *IoFileObjectType, KernelMode, &FileHandle);
    if (!NT_SUCCESS(Status))
        return Status;

    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateEvent(&EventHandle, EVENT_ALL_ACCESS, &Attributes, NotificationEvent, FALSE);
    if (!NT_SUCCESS(Status))
    {
        ZwClose(FileHandle);
        return Status;
    }

    while (!Element->Length || Done < Element->Length)
    {
        if (*Position >= Capacity)
        {
            Status = STATUS_BUFFER_TOO_SMALL;
            break;
        }

        Length = Capacity - *Position;
        if (Element->Length && Element->Length - Done < Length)
            Length = Element->Length - Done;

        ZwClearEvent(EventHandle);
        Status = LntReadFileAt(FileHandle, EventHandle, &Iosb,
                               (PUCHAR)Buffer + *Position, Length, &Offset);
        if (Status == STATUS_PENDING)
        {
            ZwWaitForSingleObject(EventHandle, FALSE, NULL);
            Status = Iosb.Status;
        }
        if (Status == STATUS_END_OF_FILE)
        {
            Status = STATUS_SUCCESS;
            break;
        }
        if (!NT_SUCCESS(Status))
            break;
        if (!Iosb.Information)
            break;

        *Position += (ULONG)Iosb.Information;
        Offset.QuadPart += Iosb.Information;
        Done += (ULONG)Iosb.Information;
    }

    ZwClose(EventHandle);
    ZwClose(FileHandle);
    return Status;
}

static
VOID
NTAPI
AfdTransmitPacketsThread(PVOID Parameter)
{
    PAFD_TRANSMIT_CONTEXT Context = Parameter;
    PIRP Irp = Context->Irp;
    PFILE_OBJECT SocketObject = Context->SocketObject;
    PAFD_FCB FCB = SocketObject->FsContext;
    BOOLEAN Connectionless = (FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS) != 0;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG_PTR Total = 0, Information;
    PVOID Message = NULL;
    ULONG MessageLength = 0, i;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Context->References > 0);

    if (Connectionless)
    {
        /* One message assembly buffer reused for every datagram of the request. */
        Message = ExAllocatePoolWithTag(PagedPool, AFD_TRANSMIT_PACKET_LENGTH, TAG_AFD_TRANSMIT);
        if (!Message)
            Status = STATUS_INSUFFICIENT_RESOURCES;
    }

    for (i = 0; NT_SUCCESS(Status) && i < Context->ElementCount; i++)
    {
        PAFD_TRANSMIT_PKT_ELEMENT Element = &Context->Elements[i];

        if (!Connectionless)
        {
            if (Element->Flags & AFD_TP_ELEMENT_MEMORY)
                Status = AfdTransmitSend(Context, Element->CapturedBuffer, Element->Length, &Total);
            else
                Status = AfdTransmitPktFileData(Context, Element, &Total);
            continue;
        }

        /* Datagram: join the element into the current message. */
        if (Element->Flags & AFD_TP_ELEMENT_MEMORY)
        {
            if (Element->Length > AFD_TRANSMIT_PACKET_LENGTH - MessageLength)
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }
            RtlCopyMemory((PUCHAR)Message + MessageLength, Element->CapturedBuffer, Element->Length);
            MessageLength += Element->Length;
        }
        else
        {
            Status = AfdTransmitPktFileIntoBuffer(Context, Element, Message,
                                                  AFD_TRANSMIT_PACKET_LENGTH, &MessageLength);
            if (!NT_SUCCESS(Status))
                break;
        }

        if ((Element->Flags & AFD_TP_ELEMENT_EOP) || i == Context->ElementCount - 1)
        {
            if (MessageLength)
            {
                Status = AfdTransmitSend(Context, Message, MessageLength, &Total);
                if (!NT_SUCCESS(Status))
                    break;
            }
            MessageLength = 0;
        }
    }

    if (Message)
        ExFreePoolWithTag(Message, TAG_AFD_TRANSMIT);

    if (NT_SUCCESS(Status) && (Context->Flags & AFD_TF_DISCONNECT))
    {
        Context->DisconnectInfo.DisconnectType = AFD_DISCONNECT_SEND;
        Context->DisconnectInfo.Timeout.QuadPart = -1000000LL;
        Status = AfdTransmitCall(Context, IOCTL_AFD_DISCONNECT, &Context->DisconnectInfo,
                                 sizeof(Context->DisconnectInfo), &Information);
    }

    AfdReleaseTransmitPackets(Context);

    AfdStopTransmitCancel(Context);

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Total;
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);

    ObDereferenceObject(SocketObject);
    AfdDereferenceTransmit(Context);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
NTSTATUS
AfdCapturePacketOffset(PAFD_TRANSMIT_PKT_ELEMENT Element)
{
    FILE_POSITION_INFORMATION Position;
    IO_STATUS_BLOCK Iosb;
    HANDLE FileHandle = NULL;
    NTSTATUS Status;

    if (Element->FileOffset.QuadPart < 0)
        return STATUS_INVALID_PARAMETER;
    if (Element->FileOffset.QuadPart != 0 || !(Element->FileObject->Flags & FO_SYNCHRONOUS_IO))
        return STATUS_SUCCESS;

    Status = ObOpenObjectByPointer(Element->FileObject, OBJ_KERNEL_HANDLE, NULL, FILE_READ_DATA,
                                   *IoFileObjectType, KernelMode, &FileHandle);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ZwQueryInformationFile(FileHandle, &Iosb, &Position, sizeof(Position), FilePositionInformation);
    ZwClose(FileHandle);
    if (Status == STATUS_ALERTED || Status == STATUS_USER_APC)
        return STATUS_CANCELLED;
    if (Status == STATUS_SUCCESS)
        Element->FileOffset = Position.CurrentByteOffset;
    return Status;
}

NTSTATUS
NTAPI
AfdTransmitPackets(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    PAFD_FCB FCB = FileObject->FsContext;
    PAFD_TRANSMIT_PACKETS_INFO Info = Irp->AssociatedIrp.SystemBuffer;
    PAFD_TRANSMIT_PACKET_ELEMENT_INFO UserElements;
    PAFD_TRANSMIT_CONTEXT Context;
    HANDLE ThreadHandle;
    NTSTATUS Status;
    BOOLEAN Connectionless;
    ULONG i;

    UNREFERENCED_PARAMETER(DeviceObject);

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);

    if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(*Info) || !Info)
        return UnlockAndMaybeComplete(FCB, STATUS_INVALID_PARAMETER, Irp, 0);

    if (FCB->CleanedUp)
        return UnlockAndMaybeComplete(FCB, STATUS_FILE_CLOSED, Irp, 0);

    Connectionless = (FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS) != 0;
    if (!Connectionless && FCB->SharedData.State != SOCKET_STATE_CONNECTED)
        return UnlockAndMaybeComplete(FCB, STATUS_INVALID_CONNECTION, Irp, 0);

    if (!Info->ElementCount || Info->ElementCount > AFD_TRANSMIT_MAX_ELEMENTS || !Info->Elements)
        return UnlockAndMaybeComplete(FCB, STATUS_INVALID_PARAMETER, Irp, 0);

    SocketStateUnlock(FCB);

    Context = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Context), TAG_AFD_TRANSMIT);
    if (!Context)
    {
        Irp->IoStatus.Status = STATUS_INSUFFICIENT_RESOURCES;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Context->ElementCount = Info->ElementCount;
    Context->Elements = ExAllocatePoolZero(NonPagedPoolNx, Info->ElementCount * sizeof(*Context->Elements),
                                           TAG_AFD_TRANSMIT);
    if (!Context->Elements)
    {
        ExFreePoolWithTag(Context, TAG_AFD_TRANSMIT);
        Irp->IoStatus.Status = STATUS_INSUFFICIENT_RESOURCES;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    /* Capture the canonical element array msafd prepared into a kernel copy first:
     * probing alone does not protect the reads below from concurrent unmapping. */
    UserElements = ExAllocatePoolWithTag(PagedPool, Info->ElementCount * sizeof(*UserElements), TAG_AFD_TRANSMIT);
    if (!UserElements)
    {
        AfdReleaseTransmitPackets(Context);
        ExFreePoolWithTag(Context, TAG_AFD_TRANSMIT);
        Irp->IoStatus.Status = STATUS_INSUFFICIENT_RESOURCES;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Status = STATUS_SUCCESS;
    _SEH2_TRY
    {
        if (Irp->RequestorMode != KernelMode)
            ProbeForRead((PVOID)(ULONG_PTR)Info->Elements, Info->ElementCount * sizeof(*UserElements), sizeof(UCHAR));
        RtlCopyMemory(UserElements, (PVOID)(ULONG_PTR)Info->Elements, Info->ElementCount * sizeof(*UserElements));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (NT_SUCCESS(Status))
    {
        for (i = 0; i < Info->ElementCount; i++)
        {
            Context->Elements[i].Flags = UserElements[i].Flags;
            Context->Elements[i].Length = UserElements[i].Length;
            Context->Elements[i].FileOffset = UserElements[i].FileOffset;
        }
    }

    if (NT_SUCCESS(Status))
    {
        for (i = 0; i < Info->ElementCount && NT_SUCCESS(Status); i++)
        {
            PAFD_TRANSMIT_PKT_ELEMENT Element = &Context->Elements[i];
            ULONGLONG Address = UserElements[i].Address;

            if ((Element->Flags & (AFD_TP_ELEMENT_MEMORY | AFD_TP_ELEMENT_FILE)) == AFD_TP_ELEMENT_MEMORY)
            {
                Status = AfdCaptureTransmitBuffer(Irp, Address, Element->Length, &Element->CapturedBuffer);
            }
            else if ((Element->Flags & (AFD_TP_ELEMENT_MEMORY | AFD_TP_ELEMENT_FILE)) == AFD_TP_ELEMENT_FILE)
            {
                if ((ULONGLONG)(ULONG_PTR)Address != Address)
                    Status = STATUS_INVALID_HANDLE;
                else if (!Address)
                    Status = STATUS_INVALID_PARAMETER;
                else
                    Status = ObReferenceObjectByHandle((HANDLE)(ULONG_PTR)Address, FILE_READ_DATA, *IoFileObjectType,
                                                       Irp->RequestorMode, (PVOID *)&Element->FileObject, NULL);
                if (NT_SUCCESS(Status))
                {
                    if (Element->FileObject == FileObject)
                        Status = STATUS_INVALID_PARAMETER;
                    else
                        Status = AfdCapturePacketOffset(Element);
                }
                if (NT_SUCCESS(Status))
                {
                    LARGE_INTEGER FileSize;

                    if (NT_SUCCESS(FsRtlGetFileSize(Element->FileObject, &FileSize)))
                    {
                        if (Element->FileOffset.QuadPart > FileSize.QuadPart)
                            Status = STATUS_INVALID_PARAMETER;
                        else if (Element->Length && FileSize.QuadPart - Element->FileOffset.QuadPart < Element->Length)
                            Status = STATUS_END_OF_FILE;
                    }
                }
            }
            else
            {
                Status = STATUS_INVALID_PARAMETER;
            }
        }
    }

    ExFreePoolWithTag(UserElements, TAG_AFD_TRANSMIT);

    if (!NT_SUCCESS(Status))
    {
        AfdReleaseTransmitPackets(Context);
        ExFreePoolWithTag(Context, TAG_AFD_TRANSMIT);
        Irp->IoStatus.Status = Status;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    KeInitializeSpinLock(&Context->Lock);
    KeInitializeEvent(&Context->SendDone, NotificationEvent, FALSE);
    Context->Irp = Irp;
    Context->SocketObject = FileObject;
    Context->DeviceObject = IoGetRelatedDeviceObject(FileObject);
    Context->PacketLength = Info->SendPacketLength ? Info->SendPacketLength : AFD_TRANSMIT_PACKET_LENGTH;
    if (Context->PacketLength > AFD_TRANSMIT_PACKET_LENGTH)
        Context->PacketLength = AFD_TRANSMIT_PACKET_LENGTH;
    Context->Flags = Info->Flags;

    ObReferenceObject(FileObject);
    Context->References = 2;
    Irp->Tail.Overlay.DriverContext[0] = Context;
    IoMarkIrpPending(Irp);
    IoSetCancelRoutine(Irp, AfdCancelTransmit);
    if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL))
    {
        Context->Cancelled = TRUE;
        AfdDereferenceTransmit(Context);
    }

    Status = PsCreateSystemThread(&ThreadHandle, THREAD_ALL_ACCESS, NULL, NULL, NULL, AfdTransmitPacketsThread, Context);
    if (NT_SUCCESS(Status))
    {
        ZwClose(ThreadHandle);
        return STATUS_PENDING;
    }

    AfdReleaseTransmitPackets(Context);
    AfdStopTransmitCancel(Context);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    ObDereferenceObject(FileObject);
    AfdDereferenceTransmit(Context);
    return STATUS_PENDING;
}

