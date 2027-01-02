/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS kernel
 * FILE:             drivers/net/afd/afd/context.c
 * PURPOSE:          Ancillary functions driver
 * PROGRAMMER:       Art Yerkes (ayerkes@speakeasy.net)
 * UPDATE HISTORY:
 * 20040708 Created
 * COPYRIGHT:        Copyright 2026 LiberNT
 */

#include "afd.h"
#include "endpoint.h"
#include "usermemory.h"

NTSTATUS
AfdSetContext(PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    PVOID Context;
    NTSTATUS Status;

    AfdLock(FCB);

    Status = AfdReadInput(Irp, IrpSp, AFD_TAG_SOCKET_CONTEXT, &Context);
    if (NT_SUCCESS(Status))
    {
        if (FCB->Context)
            ExFreePoolWithTag(FCB->Context, AFD_TAG_SOCKET_CONTEXT);
        FCB->Context = Context;
        FCB->ContextSize = IrpSp->Parameters.DeviceIoControl.InputBufferLength;
    }
    return AfdUnlockAndComplete(FCB, Irp, Status, 0);
}

/* The library asks for the first part of its context alone when it wants to know the state of the socket, which the driver knows better */
NTSTATUS
AfdGetContext(PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    const ULONG Room = IrpSp->Parameters.DeviceIoControl.OutputBufferLength;
    const ULONG StateSize = AfdIs32bitIoctl(Irp) ? sizeof(SOCK_SHARED_INFO32) : sizeof(SOCK_SHARED_INFO);
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    const VOID *Source;
    NTSTATUS Status;
    ULONG Length;

    AfdLock(FCB);

    Source = Room == StateSize ? &FCB->SharedData : FCB->Context;
    Length = Room == StateSize ? Room : FCB->ContextSize;
    Status = Source ? AfdWriteOutput(Irp, Source, min(Room, Length)) : STATUS_INVALID_PARAMETER;
    if (!NT_SUCCESS(Status))
        Length = 0;
    else if (Room < Length)
        Status = STATUS_BUFFER_OVERFLOW;
    return AfdUnlockAndComplete(FCB, Irp, Status, Length);
}

NTSTATUS
AfdGetContextSize(PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    NTSTATUS Status = STATUS_BUFFER_TOO_SMALL;

    AfdLock(FCB);

    if (IrpSp->Parameters.DeviceIoControl.OutputBufferLength >= sizeof(FCB->ContextSize))
        Status = AfdWriteOutput(Irp, &FCB->ContextSize, sizeof(FCB->ContextSize));
    return AfdUnlockAndComplete(FCB, Irp, Status, NT_SUCCESS(Status) ? sizeof(FCB->ContextSize) : 0);
}
