/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The data of a send, from the request of the program until it is completed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "send.h"

#define AFD_MAX_SEND_BUFFERS (MAXULONG / sizeof(AFD_WSABUF))

#ifdef _WIN64
typedef struct _AFD_SEND_REQUEST32
{
    ULONG Buffers;
    ULONG BufferCount;
    ULONG AfdFlags;
    ULONG TdiFlags;
} AFD_SEND_REQUEST32;

typedef struct _AFD_SEND_DATAGRAM_REQUEST32
{
    ULONG Buffers;
    ULONG BufferCount;
    ULONG AfdFlags;
    ULONG TdiRequest[5];
    LONG UserDataLength;
    ULONG UserData;
    LONG OptionsLength;
    ULONG Options;
    LONG RemoteAddressLength;
    ULONG RemoteAddress;
} AFD_SEND_DATAGRAM_REQUEST32;

C_ASSERT(sizeof(AFD_SEND_REQUEST32) == 16);
C_ASSERT(sizeof(AFD_SEND_DATAGRAM_REQUEST32) == 56);
#endif

typedef union _AFD_ANY_SEND_REQUEST
{
    AFD_SEND_INFO Stream;
    AFD_SEND_INFO_UDP Datagram;
#ifdef _WIN64
    AFD_SEND_REQUEST32 Stream32;
    AFD_SEND_DATAGRAM_REQUEST32 Datagram32;
#endif
} AFD_ANY_SEND_REQUEST, *PAFD_ANY_SEND_REQUEST;

/* The error for an exception that the memory of a program has raised */
static NTSTATUS
AfdMemoryError(NTSTATUS Status)
{
    return NT_ERROR(Status) ? Status : STATUS_ACCESS_VIOLATION;
}

static NTSTATUS
AfdReadMemory(PVOID Target, const VOID *Source, ULONG Length, KPROCESSOR_MODE Mode)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        if (Mode != KernelMode)
            ProbeForRead(Source, Length, sizeof(ULONG));
        RtlCopyMemory(Target, Source, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = AfdMemoryError(_SEH2_GetExceptionCode());
    }
    _SEH2_END;
    return Status;
}

static VOID
AfdTakeParameters(const AFD_ANY_SEND_REQUEST *Request, BOOLEAN Datagram, PAFD_SEND_PARAMETERS Parameters)
{
    if (Datagram)
    {
        Parameters->Buffers = Request->Datagram.BufferArray;
        Parameters->BufferCount = Request->Datagram.BufferCount;
        Parameters->AfdFlags = Request->Datagram.AfdFlags;
        Parameters->Receiver = Request->Datagram.TdiConnection.RemoteAddress;
        Parameters->Control = Request->Datagram.TdiConnection.Options;
        Parameters->ControlLength = Request->Datagram.TdiConnection.OptionsLength;
        return;
    }
    Parameters->Buffers = Request->Stream.BufferArray;
    Parameters->BufferCount = Request->Stream.BufferCount;
    Parameters->AfdFlags = Request->Stream.AfdFlags;
    Parameters->TdiFlags = Request->Stream.TdiFlags;
}

#ifdef _WIN64
static VOID
AfdTakeParameters32(const AFD_ANY_SEND_REQUEST *Request, BOOLEAN Datagram, PAFD_SEND_PARAMETERS Parameters)
{
    if (Datagram)
    {
        Parameters->Buffers = ULongToPtr(Request->Datagram32.Buffers);
        Parameters->BufferCount = Request->Datagram32.BufferCount;
        Parameters->AfdFlags = Request->Datagram32.AfdFlags;
        Parameters->Receiver = ULongToPtr(Request->Datagram32.RemoteAddress);
        Parameters->Control = ULongToPtr(Request->Datagram32.Options);
        Parameters->ControlLength = Request->Datagram32.OptionsLength;
        return;
    }
    Parameters->Buffers = ULongToPtr(Request->Stream32.Buffers);
    Parameters->BufferCount = Request->Stream32.BufferCount;
    Parameters->AfdFlags = Request->Stream32.AfdFlags;
    Parameters->TdiFlags = Request->Stream32.TdiFlags;
}
#endif

/* A write to the file of a socket has no request, AfdCaptureSend knows its buffer */
NTSTATUS
AfdReadSendParameters(PIRP Irp, PIO_STACK_LOCATION IrpSp, PAFD_SEND_PARAMETERS Parameters)
{
    const VOID *Input = IrpSp->Parameters.DeviceIoControl.Type3InputBuffer;
    AFD_ANY_SEND_REQUEST Request;
    BOOLEAN Datagram;
    NTSTATUS Status;
    ULONG Size;

    RtlZeroMemory(Parameters, sizeof(*Parameters));
    if (IrpSp->MajorFunction == IRP_MJ_WRITE)
        return STATUS_SUCCESS;

    Datagram = IrpSp->Parameters.DeviceIoControl.IoControlCode == IOCTL_AFD_SEND_DATAGRAM;
    Size = Datagram ? sizeof(Request.Datagram) : sizeof(Request.Stream);
#ifdef _WIN64
    if (AfdIs32bitIoctl(Irp))
        Size = Datagram ? sizeof(Request.Datagram32) : sizeof(Request.Stream32);
#endif
    if (!Input || IrpSp->Parameters.DeviceIoControl.InputBufferLength < Size)
        return STATUS_INVALID_PARAMETER;
    Status = AfdReadMemory(&Request, Input, Size, Irp->RequestorMode);
    if (!NT_SUCCESS(Status))
        return Status;

#ifdef _WIN64
    if (AfdIs32bitIoctl(Irp))
    {
        AfdTakeParameters32(&Request, Datagram, Parameters);
        return STATUS_SUCCESS;
    }
#endif
    AfdTakeParameters(&Request, Datagram, Parameters);
    return STATUS_SUCCESS;
}

/* The address of an empty buffer does not matter */
static NTSTATUS
AfdLockSendBuffer(PAFD_OUTGOING Send, PMDL *Last, const AFD_WSABUF *Buffer, KPROCESSOR_MODE Mode)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PMDL Mdl;

    if (!Buffer->len)
        return STATUS_SUCCESS;
    if (Buffer->len > MAXULONG - Send->Length)
        return STATUS_INVALID_PARAMETER;
    if (!Buffer->buf)
        return STATUS_ACCESS_VIOLATION;
    Mdl = IoAllocateMdl(Buffer->buf, Buffer->len, FALSE, TRUE, NULL);
    if (!Mdl)
        return STATUS_INSUFFICIENT_RESOURCES;

    _SEH2_TRY
    {
        MmProbeAndLockPages(Mdl, Mode, IoReadAccess);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = AfdMemoryError(_SEH2_GetExceptionCode());
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        IoFreeMdl(Mdl);
        return Status;
    }

    if (*Last)
        (*Last)->Next = Mdl;
    else
        Send->Data = Mdl;
    *Last = Mdl;
    Send->Length += Buffer->len;
    if (!MmGetSystemAddressForMdlSafe(Mdl, NormalPagePriority | MdlMappingNoExecute | MdlMappingNoWrite))
        return STATUS_INSUFFICIENT_RESOURCES;
    return STATUS_SUCCESS;
}

static NTSTATUS
AfdLockSendBuffers(PIRP Irp, const AFD_SEND_PARAMETERS *Parameters, PAFD_OUTGOING Send)
{
    const BOOLEAN Is32Bit = AfdIs32bitIoctl(Irp);
    NTSTATUS Status = STATUS_SUCCESS;
    AFD_WSABUF Buffer = { 0 };
    PMDL Last = NULL;
    ULONG Index;

    if (!Parameters->Buffers || !Parameters->BufferCount || Parameters->BufferCount > AFD_MAX_SEND_BUFFERS)
        return STATUS_INVALID_PARAMETER;
    for (Index = 0; NT_SUCCESS(Status) && Index < Parameters->BufferCount; Index++)
    {
        _SEH2_TRY
        {
            AfdReadUserWsaBuf(Parameters->Buffers, Index, Irp->RequestorMode, Is32Bit, &Buffer);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = AfdMemoryError(_SEH2_GetExceptionCode());
        }
        _SEH2_END;
        if (NT_SUCCESS(Status))
            Status = AfdLockSendBuffer(Send, &Last, &Buffer, Irp->RequestorMode);
    }
    return Status;
}

static NTSTATUS
AfdNewSend(PIRP Irp, PAFD_OUTGOING *Send)
{
    *Send = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(**Send), TAG_AFD_WSA_BUFFER);
    if (!*Send)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(*Send, sizeof(**Send));
    Irp->Tail.Overlay.DriverContext[0] = *Send;
    return STATUS_SUCCESS;
}

/* One buffer, which may be empty */
NTSTATUS
AfdCaptureBuffer(PIRP Irp, PVOID Data, ULONG Length, PAFD_OUTGOING *Send)
{
    const AFD_WSABUF Buffer = { Length, Data };
    PMDL Last = NULL;
    NTSTATUS Status = AfdNewSend(Irp, Send);

    if (!NT_SUCCESS(Status))
        return Status;
    Status = AfdLockSendBuffer(*Send, &Last, &Buffer, Irp->RequestorMode);
    if (!NT_SUCCESS(Status))
        AfdReleaseSend(Irp);
    return Status;
}

NTSTATUS
AfdCaptureSend(PIRP Irp, const AFD_SEND_PARAMETERS *Parameters, PAFD_OUTGOING *Send)
{
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    if (IrpSp->MajorFunction == IRP_MJ_WRITE)
        return AfdCaptureBuffer(Irp, Irp->UserBuffer, IrpSp->Parameters.Write.Length, Send);

    Status = AfdNewSend(Irp, Send);
    if (!NT_SUCCESS(Status))
        return Status;
    (*Send)->AfdFlags = Parameters->AfdFlags;
    (*Send)->TdiFlags = Parameters->TdiFlags;
    Status = AfdLockSendBuffers(Irp, Parameters, *Send);
    if (!NT_SUCCESS(Status))
        AfdReleaseSend(Irp);
    return Status;
}

PAFD_OUTGOING
AfdSendOf(PIRP Irp)
{
    ASSERT(Irp->Tail.Overlay.DriverContext[0]);
    return Irp->Tail.Overlay.DriverContext[0];
}

VOID
AfdCopySend(const AFD_OUTGOING *Send, ULONG Skip, PVOID Target, ULONG Length)
{
    PUCHAR Place = Target;
    PMDL Mdl;
    ULONG Part;

    ASSERT(Skip <= Send->Length && Length <= Send->Length - Skip);
    for (Mdl = Send->Data; Length; Mdl = Mdl->Next)
    {
        Part = MmGetMdlByteCount(Mdl);
        if (Skip >= Part)
        {
            Skip -= Part;
            continue;
        }
        Part = min(Part - Skip, Length);
        RtlCopyMemory(Place, (PUCHAR)Mdl->MappedSystemVa + Skip, Part);
        Place += Part;
        Length -= Part;
        Skip = 0;
    }
}

static VOID
AfdFreeSendData(PAFD_OUTGOING Send)
{
    PMDL Mdl;

    while ((Mdl = Send->Data) != NULL)
    {
        Send->Data = Mdl->Next;
        if (Mdl->MdlFlags & MDL_PAGES_LOCKED)
            MmUnlockPages(Mdl);
        IoFreeMdl(Mdl);
    }
}

/* A transport takes only one buffer */
BOOLEAN
AfdGatherSend(PAFD_OUTGOING Send)
{
    PVOID Data;
    PMDL Mdl;

    if (!Send->Data || !Send->Data->Next)
        return TRUE;
    Data = ExAllocatePoolWithTag(NonPagedPoolNx, Send->Length, TAG_AFD_DATA_BUFFER);
    if (!Data)
        return FALSE;
    Mdl = IoAllocateMdl(Data, Send->Length, FALSE, FALSE, NULL);
    if (!Mdl)
    {
        ExFreePoolWithTag(Data, TAG_AFD_DATA_BUFFER);
        return FALSE;
    }
    MmBuildMdlForNonPagedPool(Mdl);
    AfdCopySend(Send, 0, Data, Send->Length);
    AfdFreeSendData(Send);
    Send->Data = Mdl;
    Send->Gathered = Data;
    return TRUE;
}

VOID
AfdReleaseSend(PIRP Irp)
{
    PAFD_OUTGOING Send = AfdSendOf(Irp);

    AfdFreeSendData(Send);
    if (Send->Gathered)
        ExFreePoolWithTag(Send->Gathered, TAG_AFD_DATA_BUFFER);
    ExFreePoolWithTag(Send, TAG_AFD_WSA_BUFFER);
    Irp->Tail.Overlay.DriverContext[0] = NULL;
}

/* For a send that was taken out of its list */
VOID
AfdFinishSend(PIRP Irp, NTSTATUS Status, ULONG_PTR Information)
{
    AfdReleaseSend(Irp);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
}
