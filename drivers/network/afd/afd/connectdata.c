/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Data and options that go with the begin and the end of a connection, and those that come back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "endpoint.h"
#include "usermemory.h"

#define AFD_MAX_RECEIVED_BYTES 0x10000

/* The codes of the requests count through the four kinds, once for each of the three things to do with them */
#define AFD_BYTES_REQUEST(Code) (((Code) - IOCTL_AFD_SET_CONNECT_DATA) >> 2)
#define AFD_BYTES_SET  0
#define AFD_BYTES_GET  1
#define AFD_BYTES_SIZE 2

C_ASSERT(AFD_BYTES_REQUEST(IOCTL_AFD_SET_CONNECT_DATA) == AFD_BYTES_SET * AFD_BYTES_KINDS + AFD_CONNECT_DATA);
C_ASSERT(AFD_BYTES_REQUEST(IOCTL_AFD_SET_CONNECT_OPTIONS) == AFD_BYTES_SET * AFD_BYTES_KINDS + AFD_CONNECT_OPTIONS);
C_ASSERT(AFD_BYTES_REQUEST(IOCTL_AFD_SET_DISCONNECT_DATA) == AFD_BYTES_SET * AFD_BYTES_KINDS + AFD_DISCONNECT_DATA);
C_ASSERT(AFD_BYTES_REQUEST(IOCTL_AFD_SET_DISCONNECT_OPTIONS) == AFD_BYTES_SET * AFD_BYTES_KINDS + AFD_DISCONNECT_OPTIONS);
C_ASSERT(AFD_BYTES_REQUEST(IOCTL_AFD_GET_CONNECT_DATA) == AFD_BYTES_GET * AFD_BYTES_KINDS + AFD_CONNECT_DATA);
C_ASSERT(AFD_BYTES_REQUEST(IOCTL_AFD_GET_DISCONNECT_OPTIONS) == AFD_BYTES_GET * AFD_BYTES_KINDS + AFD_DISCONNECT_OPTIONS);
C_ASSERT(AFD_BYTES_REQUEST(IOCTL_AFD_SET_CONNECT_DATA_SIZE) == AFD_BYTES_SIZE * AFD_BYTES_KINDS + AFD_CONNECT_DATA);
C_ASSERT(AFD_BYTES_REQUEST(IOCTL_AFD_SET_DISCONNECT_OPTIONS_SIZE) == AFD_BYTES_SIZE * AFD_BYTES_KINDS + AFD_DISCONNECT_OPTIONS);

static VOID
AfdReplaceBytes(PAFD_BYTES Bytes, PVOID Data, ULONG Length)
{
    AfdFreeIfSet(Bytes->Data, TAG_AFD_CONNECT_BYTES);
    Bytes->Data = Data;
    Bytes->Length = Length;
}

VOID
AfdFreeBytes(PAFD_FCB FCB)
{
    ULONG Kind;

    for (Kind = 0; Kind < AFD_BYTES_KINDS; Kind++)
    {
        AfdReplaceBytes(&FCB->SentBytes[Kind], NULL, 0);
        AfdReplaceBytes(&FCB->ReceivedBytes[Kind], NULL, 0);
    }
}

/* Not while the transport has them */
static BOOLEAN
AfdMaySetBytes(PAFD_FCB FCB)
{
    return !(FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS) && !FCB->ConnectIrp.InFlightRequest && !FCB->DisconnectIrp.InFlightRequest;
}

static NTSTATUS
AfdSetBytes(PAFD_FCB FCB, ULONG Kind, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    const ULONG Length = IrpSp->Parameters.DeviceIoControl.InputBufferLength;
    NTSTATUS Status = STATUS_SUCCESS;
    PVOID Data = NULL;

    if (!AfdMaySetBytes(FCB))
        return STATUS_INVALID_PARAMETER;
    if (Length)
        Status = AfdReadInput(Irp, IrpSp, TAG_AFD_CONNECT_BYTES, &Data);
    if (NT_SUCCESS(Status))
        AfdReplaceBytes(&FCB->SentBytes[Kind], Data, Length);
    return Status;
}

/* The room for what the peer sends is all zero until then */
/* TODO: pass the room to the transport. A program gets everything that comes, also what is longer */
static NTSTATUS
AfdSetSize(PAFD_FCB FCB, ULONG Kind, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PVOID Request, Room = NULL;
    NTSTATUS Status;
    ULONG Size;

    if (!AfdMaySetBytes(FCB) || IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(Size))
        return STATUS_INVALID_PARAMETER;
    Status = AfdReadInput(Irp, IrpSp, TAG_AFD_CONNECT_BYTES, &Request);
    if (!NT_SUCCESS(Status))
        return Status;
    Size = *(PULONG)Request;
    ExFreePoolWithTag(Request, TAG_AFD_CONNECT_BYTES);

    if (Size)
    {
        Room = ExAllocatePoolWithTag(PagedPool, Size, TAG_AFD_CONNECT_BYTES);
        if (!Room)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlZeroMemory(Room, Size);
    }
    AfdReplaceBytes(&FCB->ReceivedBytes[Kind], Room, Size);
    return STATUS_SUCCESS;
}

NTSTATUS
AfdConnectBytes(PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    const ULONG Request = AFD_BYTES_REQUEST(IrpSp->Parameters.DeviceIoControl.IoControlCode), Kind = Request % AFD_BYTES_KINDS;
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    const AFD_BYTES *Bytes;
    NTSTATUS Status;

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);
    if (Request / AFD_BYTES_KINDS == AFD_BYTES_SET)
        return UnlockAndMaybeComplete(FCB, AfdSetBytes(FCB, Kind, Irp, IrpSp), Irp, 0);
    if (Request / AFD_BYTES_KINDS == AFD_BYTES_SIZE)
        return UnlockAndMaybeComplete(FCB, AfdSetSize(FCB, Kind, Irp, IrpSp), Irp, 0);

    Bytes = &FCB->ReceivedBytes[Kind];
    if (!Bytes->Length)
        return UnlockAndMaybeComplete(FCB, STATUS_SUCCESS, Irp, 0);
    if (IrpSp->Parameters.DeviceIoControl.OutputBufferLength < Bytes->Length)
        return UnlockAndMaybeComplete(FCB, STATUS_BUFFER_TOO_SMALL, Irp, 0);
    Status = AfdWriteOutput(Irp, Bytes->Data, Bytes->Length);
    return UnlockAndMaybeComplete(FCB, Status, Irp, NT_SUCCESS(Status) ? Bytes->Length : 0);
}

VOID
AfdOfferBytes(PAFD_FCB FCB, BOOLEAN AtEnd)
{
    PTDI_CONNECTION_INFORMATION Call = FCB->ConnectCallInfo, Return = FCB->ConnectReturnInfo;
    const AFD_BYTES *Data = &FCB->SentBytes[AtEnd ? AFD_DISCONNECT_DATA : AFD_CONNECT_DATA];
    const AFD_BYTES *Options = &FCB->SentBytes[AtEnd ? AFD_DISCONNECT_OPTIONS : AFD_CONNECT_OPTIONS];

    Call->UserData = Data->Data;
    Call->UserDataLength = (LONG)Data->Length;
    Call->Options = Options->Data;
    Call->OptionsLength = (LONG)Options->Length;
    Return->UserData = Return->Options = NULL;
    Return->UserDataLength = Return->OptionsLength = 0;
}

/* Without memory for them they are lost, the connection does not suffer from that */
static VOID
AfdKeepReceived(PAFD_BYTES Bytes, const VOID *Source, LONG Length)
{
    PVOID Data = NULL;

    if (Source && Length > 0 && Length <= AFD_MAX_RECEIVED_BYTES)
        Data = ExAllocatePoolWithTag(PagedPool, Length, TAG_AFD_CONNECT_BYTES);
    if (Data)
        RtlCopyMemory(Data, Source, Length);
    AfdReplaceBytes(Bytes, Data, Data ? Length : 0);
}

VOID
AfdTakeBytes(PAFD_FCB FCB, BOOLEAN AtEnd)
{
    const TDI_CONNECTION_INFORMATION *Return = FCB->ConnectReturnInfo;

    AfdKeepReceived(&FCB->ReceivedBytes[AtEnd ? AFD_DISCONNECT_DATA : AFD_CONNECT_DATA], Return->UserData, Return->UserDataLength);
    AfdKeepReceived(&FCB->ReceivedBytes[AtEnd ? AFD_DISCONNECT_OPTIONS : AFD_CONNECT_OPTIONS], Return->Options, Return->OptionsLength);
}
