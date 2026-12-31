/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The places for the data of a receive, from the request of the program until it is completed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "receive.h"
#include "usermemory.h"

/* A program may promise more room than there is, but no address needs more than this */
#define MOST_ADDRESS_ROOM sizeof(SOCKADDR_STORAGE)

typedef struct _AFD_RECEIVE_DATAGRAM_REQUEST32
{
    ULONG Buffers;
    ULONG BufferCount;
    ULONG AfdFlags;
    ULONG TdiFlags;
    ULONG Address;
    ULONG AddressLength;
    ULONG Control;
    ULONG ControlLength;
    ULONG MessageFlags;
} AFD_RECEIVE_DATAGRAM_REQUEST32;

C_ASSERT(FIELD_OFFSET(AFD_RECEIVE_DATAGRAM_REQUEST32, Control) == 24);
C_ASSERT(sizeof(AFD_RECEIVE_DATAGRAM_REQUEST32) == 36);

static NTSTATUS
AfdReadDatagramReceive32(PIRP Irp, PIO_STACK_LOCATION IrpSp, PAFD_RECV_MSG_INFO Request, PBOOLEAN Message)
{
    AFD_RECEIVE_DATAGRAM_REQUEST32 Request32 = { 0 };
    NTSTATUS Status;

    *Message = IrpSp->Parameters.DeviceIoControl.InputBufferLength >= sizeof(Request32);
    Status = AfdReadRequest(Irp, IrpSp, &Request32, *Message ? sizeof(Request32) : FIELD_OFFSET(AFD_RECEIVE_DATAGRAM_REQUEST32, Control));
    Request->Datagram.BufferArray = ULongToPtr(Request32.Buffers);
    Request->Datagram.BufferCount = Request32.BufferCount;
    Request->Datagram.AfdFlags = Request32.AfdFlags;
    Request->Datagram.TdiFlags = Request32.TdiFlags;
    Request->Datagram.Address = ULongToPtr(Request32.Address);
    Request->Datagram.AddressLength = ULongToPtr(Request32.AddressLength);
    Request->ControlBuffer = ULongToPtr(Request32.Control);
    Request->ControlLength = ULongToPtr(Request32.ControlLength);
    Request->MsgFlags = ULongToPtr(Request32.MessageFlags);
    return Status;
}

/* The longer request asks for the control data and the flags of the datagram too */
static NTSTATUS
AfdReadDatagramReceive(PIRP Irp, PIO_STACK_LOCATION IrpSp, PAFD_RECV_MSG_INFO Request, PBOOLEAN Message)
{
    if (AfdIs32bitIoctl(Irp))
        return AfdReadDatagramReceive32(Irp, IrpSp, Request, Message);

    *Message = IrpSp->Parameters.DeviceIoControl.InputBufferLength >= sizeof(*Request);
    return AfdReadRequest(Irp, IrpSp, Request, *Message ? sizeof(*Request) : sizeof(Request->Datagram));
}

/* A number that the driver reads now and writes when the receive ends */
static NTSTATUS
AfdLockNumber(PVOID Address, KPROCESSOR_MODE Mode, PMDL *Mdl, PULONG Number)
{
    NTSTATUS Status = AfdLockMemory(Address, sizeof(*Number), Mode, IoModifyAccess, Mdl);

    if (NT_SUCCESS(Status))
        RtlCopyMemory(Number, (*Mdl)->MappedSystemVa, sizeof(*Number));
    return Status;
}

static NTSTATUS
AfdLockMessage(const AFD_RECV_MSG_INFO *Request, KPROCESSOR_MODE Mode, PAFD_INCOMING Receive)
{
    NTSTATUS Status;
    ULONG Flags, Length;

    Status = AfdLockNumber(Request->MsgFlags, Mode, &Receive->MessageFlags, &Flags);
    if (NT_SUCCESS(Status))
        Status = AfdLockNumber(Request->ControlLength, Mode, &Receive->ControlLength, &Length);
    if (NT_SUCCESS(Status) && Length)
        Status = AfdLockMemory(Request->ControlBuffer, Length, Mode, IoWriteAccess, &Receive->Control);
    return Status;
}

static NTSTATUS
AfdLockAddress(PVOID Address, PVOID AddressLength, KPROCESSOR_MODE Mode, PAFD_INCOMING Receive)
{
    NTSTATUS Status;
    ULONG Length;

    if (!Address && !AddressLength)
        return STATUS_SUCCESS;
    if (!Address || !AddressLength)
        return STATUS_INVALID_PARAMETER;
    Status = AfdLockNumber(AddressLength, Mode, &Receive->AddressLength, &Length);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!Length)
        return STATUS_INVALID_PARAMETER;
    return AfdLockMemory(Address, min(Length, MOST_ADDRESS_ROOM), Mode, IoWriteAccess, &Receive->Address);
}

/* Without buffers only the sender and the rest of the message are wanted */
static NTSTATUS
AfdCaptureDatagramReceive(PIRP Irp, PIO_STACK_LOCATION IrpSp, PAFD_INCOMING Receive)
{
    const KPROCESSOR_MODE Mode = Irp->RequestorMode;
    AFD_RECV_MSG_INFO Request;
    BOOLEAN Message;
    NTSTATUS Status;

    Status = AfdReadDatagramReceive(Irp, IrpSp, &Request, &Message);
    if (NT_SUCCESS(Status) && Message)
        Status = AfdLockMessage(&Request, Mode, Receive);
    if (NT_SUCCESS(Status) && Request.Datagram.BufferArray && Request.Datagram.BufferCount)
        Status = AfdLockBuffers(Request.Datagram.BufferArray, Request.Datagram.BufferCount, Mode, AfdIs32bitIoctl(Irp), IoWriteAccess,
                                &Receive->Data, &Receive->Room);
    if (!NT_SUCCESS(Status))
        return Status;
    if ((Request.Datagram.TdiFlags & (TDI_RECEIVE_NORMAL | TDI_RECEIVE_EXPEDITED)) != TDI_RECEIVE_NORMAL)
        return STATUS_NOT_SUPPORTED;
    Receive->AfdFlags = Request.Datagram.AfdFlags;
    Receive->TdiFlags = Request.Datagram.TdiFlags;
    return AfdLockAddress(Request.Datagram.Address, Request.Datagram.AddressLength, Mode, Receive);
}

static NTSTATUS
AfdCaptureStreamReceive(PIRP Irp, PIO_STACK_LOCATION IrpSp, PAFD_INCOMING Receive)
{
    const BOOLEAN Is32Bit = AfdIs32bitIoctl(Irp);
    AFD_RECV_INFO Request;
    NTSTATUS Status;

    Status = AfdReadStreamRequest(IrpSp->Parameters.DeviceIoControl.Type3InputBuffer, IrpSp->Parameters.DeviceIoControl.InputBufferLength,
                                  Irp->RequestorMode, Is32Bit, &Request);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!(Request.TdiFlags & TDI_RECEIVE_NORMAL) == !(Request.TdiFlags & TDI_RECEIVE_EXPEDITED))
        return STATUS_INVALID_PARAMETER;
    Receive->AfdFlags = Request.AfdFlags;
    Receive->TdiFlags = Request.TdiFlags;
    return AfdLockBuffers(Request.BufferArray, Request.BufferCount, Irp->RequestorMode, Is32Bit, IoWriteAccess, &Receive->Data,
                          &Receive->Room);
}

/* A read of the file always waits, also if the socket is one that does not */
static NTSTATUS
AfdCaptureRead(PIRP Irp, PIO_STACK_LOCATION IrpSp, PAFD_INCOMING Receive)
{
    const ULONG Length = IrpSp->Parameters.Read.Length;

    Receive->AfdFlags = AFD_OVERLAPPED;
    Receive->TdiFlags = TDI_RECEIVE_NORMAL;
    Receive->Room = Length;
    return Length ? AfdLockMemory(Irp->UserBuffer, Length, Irp->RequestorMode, IoWriteAccess, &Receive->Data) : STATUS_SUCCESS;
}

NTSTATUS
AfdCaptureReceive(PIRP Irp, PIO_STACK_LOCATION IrpSp, PAFD_INCOMING *Receive)
{
    NTSTATUS Status;

    *Receive = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(**Receive), TAG_AFD_WSA_BUFFER);
    if (!*Receive)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(*Receive, sizeof(**Receive));
    Irp->Tail.Overlay.DriverContext[0] = *Receive;

    if (IrpSp->MajorFunction == IRP_MJ_READ)
        Status = AfdCaptureRead(Irp, IrpSp, *Receive);
    else if (IrpSp->Parameters.DeviceIoControl.IoControlCode == IOCTL_AFD_RECV_DATAGRAM)
        Status = AfdCaptureDatagramReceive(Irp, IrpSp, *Receive);
    else
        Status = AfdCaptureStreamReceive(Irp, IrpSp, *Receive);
    if (!NT_SUCCESS(Status))
        AfdReleaseReceive(Irp);
    return Status;
}

PAFD_INCOMING
AfdReceiveOf(PIRP Irp)
{
    ASSERT(Irp->Tail.Overlay.DriverContext[0]);
    return Irp->Tail.Overlay.DriverContext[0];
}

ULONG
AfdFillReceive(const AFD_INCOMING *Receive, ULONG Skip, const VOID *Data, ULONG Length)
{
    const UCHAR *Source = Data;
    ULONG Part, Copied = 0;
    PMDL Mdl;

    for (Mdl = Receive->Data; Mdl && Copied < Length; Mdl = Mdl->Next)
    {
        Part = MmGetMdlByteCount(Mdl);
        if (Skip >= Part)
        {
            Skip -= Part;
            continue;
        }
        Part = min(Part - Skip, Length - Copied);
        RtlCopyMemory((PUCHAR)Mdl->MappedSystemVa + Skip, Source + Copied, Part);
        Copied += Part;
        Skip = 0;
    }
    return Copied;
}

VOID
AfdReleaseReceive(PIRP Irp)
{
    PAFD_INCOMING Receive = AfdReceiveOf(Irp);

    AfdUnlockMemory(&Receive->Data);
    AfdUnlockMemory(&Receive->Address);
    AfdUnlockMemory(&Receive->AddressLength);
    AfdUnlockMemory(&Receive->Control);
    AfdUnlockMemory(&Receive->ControlLength);
    AfdUnlockMemory(&Receive->MessageFlags);
    ExFreePoolWithTag(Receive, TAG_AFD_WSA_BUFFER);
    Irp->Tail.Overlay.DriverContext[0] = NULL;
}

/* For a receive that was taken out of its list */
VOID
AfdFinishReceive(PIRP Irp, NTSTATUS Status, ULONG_PTR Information)
{
    AfdReleaseReceive(Irp);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
}
