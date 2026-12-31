/*
 * PROJECT:     ReactOS ATA Port Driver
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     ATA channel device object (FDO) dispatch routines
 * COPYRIGHT:   Copyright 2026 Dmitry Borisov <di.sean@protonmail.com>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "atapi.h"
#include "atairp.h"
#include "channel.h"

/* The drivers below start first */
static
CODE_SEG("PAGE")
NTSTATUS
AtaChanStartRequest(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt,
    _Inout_ PIRP Irp)
{
    NTSTATUS Status = STATUS_UNSUCCESSFUL;

    PAGED_CODE();

    if (IoForwardIrpSynchronously(ChanExt->Common.LowerDeviceObject, Irp))
        Status = Irp->IoStatus.Status;

    if (NT_SUCCESS(Status))
        Status = AtaChanStart(ChanExt);

    return AtaIrpEnd(&ChanExt->Common, Irp, Status, IO_NO_INCREMENT);
}

static
CODE_SEG("PAGE")
NTSTATUS
AtaChanRemoveRequest(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt,
    _Inout_ PIRP Irp)
{
    PDEVICE_OBJECT LowerDeviceObject = ChanExt->Common.LowerDeviceObject;
    NTSTATUS Status;

    PAGED_CODE();

    AtaChanClose(ChanExt);
    IoReleaseRemoveLockAndWait(&ChanExt->Common.RemoveLock, Irp);
    AtaChanFree(ChanExt);

    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoSkipCurrentIrpStackLocation(Irp);
    Status = IoCallDriver(LowerDeviceObject, Irp);

    IoDetachDevice(LowerDeviceObject);
    IoDeleteDevice(ChanExt->Common.Self);

    return Status;
}

static
CODE_SEG("PAGE")
VOID
AtaChanFreeRelations(
    _In_opt_ PDEVICE_RELATIONS Relations)
{
    ULONG i;

    PAGED_CODE();

    if (!Relations)
        return;

    for (i = 0; i < Relations->Count; ++i)
        ObDereferenceObject(Relations->Objects[i]);

    ExFreePool(Relations);
}

/* Returns one list with the objects of both, or NULL. The references go over to it */
static
CODE_SEG("PAGE")
PDEVICE_RELATIONS
AtaChanJoinRelations(
    _In_ PDEVICE_RELATIONS First,
    _In_ PDEVICE_RELATIONS Second)
{
    PDEVICE_RELATIONS Joined;

    PAGED_CODE();

    Joined = ExAllocatePoolUninitialized(PagedPool,
                                         FIELD_OFFSET(DEVICE_RELATIONS, Objects[First->Count + Second->Count]),
                                         ATAPORT_TAG);
    if (!Joined)
        return NULL;

    Joined->Count = First->Count + Second->Count;
    RtlCopyMemory(&Joined->Objects[0], First->Objects, First->Count * sizeof(PDEVICE_OBJECT));
    RtlCopyMemory(&Joined->Objects[First->Count], Second->Objects, Second->Count * sizeof(PDEVICE_OBJECT));

    ExFreePool(First);
    ExFreePool(Second);

    return Joined;
}

/* A driver above the port may have reported devices of its own */
static
CODE_SEG("PAGE")
NTSTATUS
AtaChanBusRelationsRequest(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt,
    _Inout_ PIRP Irp)
{
    PDEVICE_RELATIONS Joined, Own, Others = (PDEVICE_RELATIONS)Irp->IoStatus.Information;
    NTSTATUS Status;

    PAGED_CODE();

    /* The port thread does the scan, and a channel that is not started has none */
    if (!(ChanExt->PortData.PortFlags & PORT_FLAG_CHANNEL_ATTACHED))
        return AtaIrpPassDown(&ChanExt->Common, Irp);

    Irp->IoStatus.Information = 0;
    Status = AtaFdoQueryBusRelations(ChanExt, Irp);
    if (NT_SUCCESS(Status) && Others)
    {
        Own = (PDEVICE_RELATIONS)Irp->IoStatus.Information;
        Joined = AtaChanJoinRelations(Others, Own);
        if (!Joined)
        {
            AtaChanFreeRelations(Own);
            Status = STATUS_INSUFFICIENT_RESOURCES;
        }
        Irp->IoStatus.Information = (ULONG_PTR)Joined;
    }

    if (!NT_SUCCESS(Status))
    {
        AtaChanFreeRelations(Others);
        return AtaIrpEnd(&ChanExt->Common, Irp, Status, IO_NO_INCREMENT);
    }

    Irp->IoStatus.Status = STATUS_SUCCESS;
    return AtaIrpPassDown(&ChanExt->Common, Irp);
}

/* A request that the port agrees to goes on to the drivers below with STATUS_SUCCESS */
CODE_SEG("PAGE")
NTSTATUS
AtaChanPnp(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    switch (IoStack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            return AtaChanStartRequest(ChanExt, Irp);

        case IRP_MN_REMOVE_DEVICE:
            return AtaChanRemoveRequest(ChanExt, Irp);

        case IRP_MN_STOP_DEVICE:
            AtaChanStop(ChanExt);
            break;

        case IRP_MN_SURPRISE_REMOVAL:
            AtaChanClose(ChanExt);
            break;

        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
            break;

        case IRP_MN_DEVICE_USAGE_NOTIFICATION:
            /* The drivers below have had the request when this returns */
            Irp->IoStatus.Status = STATUS_SUCCESS;
            Status = AtaPnpQueryDeviceUsageNotification(&ChanExt->Common, Irp);
            return AtaIrpEnd(&ChanExt->Common, Irp, Status, IO_NO_INCREMENT);

        case IRP_MN_QUERY_DEVICE_RELATIONS:
            if (IoStack->Parameters.QueryDeviceRelations.Type == BusRelations)
                return AtaChanBusRelationsRequest(ChanExt, Irp);
            return AtaIrpPassDown(&ChanExt->Common, Irp);

        case IRP_MN_QUERY_PNP_DEVICE_STATE:
            /* This sets the status itself */
            AtaPnpQueryPnpDeviceState(&ChanExt->Common, Irp);
            return AtaIrpPassDown(&ChanExt->Common, Irp);

        default:
            return AtaIrpPassDown(&ChanExt->Common, Irp);
    }

    Irp->IoStatus.Status = Status;
    return AtaIrpPassDown(&ChanExt->Common, Irp);
}
