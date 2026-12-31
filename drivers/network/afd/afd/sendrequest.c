/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The data of a send, from the request of the program until it is completed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "send.h"
#include "usermemory.h"

/* Only the buffers, the flags, the address and its options matter */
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

C_ASSERT(sizeof(AFD_SEND_DATAGRAM_REQUEST32) == 56);

static NTSTATUS
AfdReadDatagramSend(PIRP Irp, PIO_STACK_LOCATION IrpSp, PAFD_SEND_PARAMETERS Parameters)
{
    AFD_SEND_DATAGRAM_REQUEST32 Request32;
    AFD_SEND_INFO_UDP Request;
    NTSTATUS Status;

    if (AfdIs32bitIoctl(Irp))
    {
        Status = AfdReadRequest(Irp, IrpSp, &Request32, sizeof(Request32));
        if (NT_SUCCESS(Status))
        {
            Parameters->Buffers = ULongToPtr(Request32.Buffers);
            Parameters->BufferCount = Request32.BufferCount;
            Parameters->AfdFlags = Request32.AfdFlags;
            Parameters->Receiver = ULongToPtr(Request32.RemoteAddress);
            Parameters->Control = ULongToPtr(Request32.Options);
            Parameters->ControlLength = Request32.OptionsLength;
        }
        return Status;
    }

    Status = AfdReadRequest(Irp, IrpSp, &Request, sizeof(Request));
    if (NT_SUCCESS(Status))
    {
        Parameters->Buffers = Request.BufferArray;
        Parameters->BufferCount = Request.BufferCount;
        Parameters->AfdFlags = Request.AfdFlags;
        Parameters->Receiver = Request.TdiConnection.RemoteAddress;
        Parameters->Control = Request.TdiConnection.Options;
        Parameters->ControlLength = Request.TdiConnection.OptionsLength;
    }
    return Status;
}

/* A write to the file of a socket has no request, AfdCaptureSend knows its buffer */
NTSTATUS
AfdReadSendParameters(PIRP Irp, PIO_STACK_LOCATION IrpSp, PAFD_SEND_PARAMETERS Parameters)
{
    AFD_RECV_INFO Request;
    NTSTATUS Status;

    RtlZeroMemory(Parameters, sizeof(*Parameters));
    if (IrpSp->MajorFunction == IRP_MJ_WRITE)
        return STATUS_SUCCESS;
    if (IrpSp->Parameters.DeviceIoControl.IoControlCode == IOCTL_AFD_SEND_DATAGRAM)
        return AfdReadDatagramSend(Irp, IrpSp, Parameters);

    Status = AfdReadStreamRequest(IrpSp->Parameters.DeviceIoControl.Type3InputBuffer, IrpSp->Parameters.DeviceIoControl.InputBufferLength,
                                  Irp->RequestorMode, AfdIs32bitIoctl(Irp), &Request);
    if (NT_SUCCESS(Status))
    {
        Parameters->Buffers = Request.BufferArray;
        Parameters->BufferCount = Request.BufferCount;
        Parameters->AfdFlags = Request.AfdFlags;
        Parameters->TdiFlags = Request.TdiFlags;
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
    NTSTATUS Status = AfdNewSend(Irp, Send);

    if (!NT_SUCCESS(Status) || !Length)
        return Status;
    (*Send)->Length = Length;
    Status = AfdLockMemory(Data, Length, Irp->RequestorMode, IoReadAccess, &(*Send)->Data);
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
    Status = AfdLockBuffers(Parameters->Buffers, Parameters->BufferCount, Irp->RequestorMode, AfdIs32bitIoctl(Irp), IoReadAccess,
                            &(*Send)->Data, &(*Send)->Length);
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
    AfdUnlockMemory(&Send->Data);
    Send->Data = Mdl;
    Send->Gathered = Data;
    return TRUE;
}

VOID
AfdReleaseSend(PIRP Irp)
{
    PAFD_OUTGOING Send = AfdSendOf(Irp);

    AfdUnlockMemory(&Send->Data);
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
