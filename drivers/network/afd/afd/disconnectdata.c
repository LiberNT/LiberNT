/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Data and options that go with the end of a connection, and those that come back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "endpoint.h"
#include "usermemory.h"

typedef struct _AFD_DISCONNECT_BYTES
{
    PVOID *Buffer;
    PUINT Size;   /* Of the buffer */
    PUINT Filled; /* By the peer */
    ULONG Tag;
} AFD_DISCONNECT_BYTES, *PAFD_DISCONNECT_BYTES;

static AFD_DISCONNECT_BYTES
AfdDisconnectBytes(PAFD_FCB FCB, BOOLEAN Options)
{
    if (Options)
        return (AFD_DISCONNECT_BYTES){ &FCB->DisconnectOptions, &FCB->DisconnectOptionsSize, &FCB->FilledDisconnectOptions,
                                       TAG_AFD_DISCONNECT_OPTIONS };
    return (AFD_DISCONNECT_BYTES){ &FCB->DisconnectData, &FCB->DisconnectDataSize, &FCB->FilledDisconnectData,
                                   TAG_AFD_DISCONNECT_DATA };
}

static NTSTATUS
AfdReplaceBytes(PAFD_FCB FCB, BOOLEAN Options, const VOID *Source, UINT Size)
{
    AFD_DISCONNECT_BYTES Bytes = AfdDisconnectBytes(FCB, Options);

    /* The transport has the old buffer */
    if (FCB->DisconnectIrp.InFlightRequest)
        return STATUS_INVALID_PARAMETER;

    if (*Bytes.Buffer)
        ExFreePoolWithTag(*Bytes.Buffer, Bytes.Tag);
    *Bytes.Size = *Bytes.Filled = 0;
    *Bytes.Buffer = ExAllocatePoolWithTag(PagedPool, Size, Bytes.Tag);
    if (!*Bytes.Buffer)
        return STATUS_NO_MEMORY;

    if (Source)
        RtlCopyMemory(*Bytes.Buffer, Source, Size);
    else
        RtlZeroMemory(*Bytes.Buffer, Size);
    *Bytes.Size = Size;
    return STATUS_SUCCESS;
}

NTSTATUS
AfdSetDisconnectBytes(PIRP Irp, PIO_STACK_LOCATION IrpSp, BOOLEAN Options)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    PVOID Data;

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);

    Data = LockRequest(Irp, IrpSp, FALSE, NULL);
    if (!Data)
        return UnlockAndMaybeComplete(FCB, STATUS_NO_MEMORY, Irp, 0);
    return UnlockAndMaybeComplete(FCB, AfdReplaceBytes(FCB, Options, Data, IrpSp->Parameters.DeviceIoControl.InputBufferLength), Irp, 0);
}

NTSTATUS
AfdSetDisconnectBytesSize(PIRP Irp, PIO_STACK_LOCATION IrpSp, BOOLEAN Options)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    PULONG Size;

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);

    Size = LockRequest(Irp, IrpSp, FALSE, NULL);
    if (!Size)
        return UnlockAndMaybeComplete(FCB, STATUS_NO_MEMORY, Irp, 0);
    if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(*Size))
        return UnlockAndMaybeComplete(FCB, STATUS_BUFFER_TOO_SMALL, Irp, 0);
    return UnlockAndMaybeComplete(FCB, AfdReplaceBytes(FCB, Options, NULL, *Size), Irp, 0);
}

NTSTATUS
AfdGetDisconnectBytes(PIRP Irp, PIO_STACK_LOCATION IrpSp, BOOLEAN Options)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    AFD_DISCONNECT_BYTES Bytes;
    NTSTATUS Status;
    UINT Length;

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);

    Bytes = AfdDisconnectBytes(FCB, Options);
    if (!*Bytes.Size)
        return UnlockAndMaybeComplete(FCB, STATUS_INVALID_PARAMETER, Irp, 0);
    Length = min(*Bytes.Filled, IrpSp->Parameters.DeviceIoControl.OutputBufferLength);
    Status = AfdWriteOutput(Irp, *Bytes.Buffer, Length);
    return UnlockAndMaybeComplete(FCB, Status, Irp, NT_SUCCESS(Status) ? Length : 0);
}

VOID
AfdOfferDisconnectBytes(PAFD_FCB FCB)
{
    if (FCB->ConnectReturnInfo)
        FCB->ConnectReturnInfo->UserDataLength = FCB->ConnectReturnInfo->OptionsLength = 0;
    if (!FCB->ConnectCallInfo)
        return;
    FCB->ConnectCallInfo->UserData = FCB->DisconnectData;
    FCB->ConnectCallInfo->UserDataLength = FCB->DisconnectDataSize;
    FCB->ConnectCallInfo->Options = FCB->DisconnectOptions;
    FCB->ConnectCallInfo->OptionsLength = FCB->DisconnectOptionsSize;
}

static VOID
AfdTakeBytes(PAFD_FCB FCB, BOOLEAN Options, const VOID *Source, LONG Length)
{
    AFD_DISCONNECT_BYTES Bytes = AfdDisconnectBytes(FCB, Options);

    *Bytes.Filled = Source && Length > 0 ? min(*Bytes.Size, (UINT)Length) : 0;
    if (*Bytes.Filled)
        RtlCopyMemory(*Bytes.Buffer, Source, *Bytes.Filled);
}

VOID
AfdTakeDisconnectBytes(PAFD_FCB FCB)
{
    PTDI_CONNECTION_INFORMATION Info = FCB->ConnectReturnInfo;

    if (!Info)
        return;
    AfdTakeBytes(FCB, FALSE, Info->UserData, Info->UserDataLength);
    AfdTakeBytes(FCB, TRUE, Info->Options, Info->OptionsLength);
}
