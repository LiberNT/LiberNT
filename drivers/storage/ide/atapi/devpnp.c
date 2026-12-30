/*
 * PROJECT:     LiberNT ATA Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A disk or a CD-ROM drive is started, stopped and removed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "atapi.h"
#include "device.h"

/* START **********************************************************************/

/* A device that was removed comes back with a start, unless the port has found out that it is gone */
static
DECLSPEC_NOINLINE_FROM_PAGED
BOOLEAN
AtaDevTakeBack(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    PATAPORT_CHANNEL_EXTENSION ChanExt = DevExt->Common.FdoExt;
    BOOLEAN IsGone;
    KIRQL OldIrql;

    /* The port thread marks a device as gone under this lock before it freezes the queue */
    KeAcquireSpinLock(&ChanExt->PdoListLock, &OldIrql);
    IsGone = DevExt->RemovalPending || DevExt->ReportedMissing;
    if (!IsGone)
        _InterlockedAnd(&DevExt->Device.QueueFlags, ~QUEUE_FLAG_FROZEN_REMOVED);
    KeReleaseSpinLock(&ChanExt->PdoListLock, OldIrql);

    return !IsGone;
}

/* The drivers that put the device to sleep are gone, and the first command of the new ones wakes the drive */
static
DECLSPEC_NOINLINE_FROM_PAGED
VOID
AtaDevSetWorking(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    PATAPORT_IO_CONTEXT Device = &DevExt->Device;
    POWER_STATE PowerState;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Device->QueueLock, &OldIrql);
    DevExt->Common.DevicePowerState = PowerDeviceD0;
    DevExt->Common.SystemPowerState = PowerSystemWorking;
    _InterlockedAnd(&Device->QueueFlags, ~QUEUE_FLAG_FROZEN_POWER);
    KeReleaseSpinLock(&Device->QueueLock, OldIrql);

    PowerState.DeviceState = PowerDeviceD0;
    PoSetPowerState(DevExt->Common.Self, DevicePowerState, PowerState);
}

/* The port thread sets DEVICE_PNP_STARTED when it has configured the drive */
static
CODE_SEG("PAGE")
VOID
AtaDevSetUp(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    PATAPORT_PORT_DATA PortData = DevExt->Device.PortData;
    PDEVICE_OBJECT Pdo = DevExt->Common.Self;

    PAGED_CODE();

    AtaDevSetWorking(DevExt);
    AtaPdoWmiRegistration(DevExt, TRUE);

    PortData->SetDeviceData(PortData->ChannelContext, Pdo, &DevExt->IdentifyDeviceData);
    if (!DevExt->GtfDataBuffer)
        DevExt->GtfDataBuffer = PortData->GetInitTaskFile(PortData->ChannelContext, Pdo);

    /* The power policy of the system says how long a disk may be idle */
    DevExt->Device.PowerIdleCounter = PoRegisterDeviceForIdleDetection(Pdo, MAXULONG, MAXULONG, PowerDeviceD3);

    KeClearEvent(&DevExt->Worker.ConfigureEvent);
    AtaDeviceQueueEvent(PortData, DevExt, ACTION_DEVICE_CONFIG);
    KeWaitForSingleObject(&DevExt->Worker.ConfigureEvent, Executive, KernelMode, FALSE, NULL);
}

/* A device that was only stopped keeps its settings, and so does one that is restarted in place */
static
CODE_SEG("PAGE")
NTSTATUS
AtaDevStart(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    PAGED_CODE();

    if (!AtaDevIsStarted(DevExt))
    {
        if (!AtaDevTakeBack(DevExt))
            return STATUS_NO_SUCH_DEVICE;

        AtaDevSetUp(DevExt);

        if (DevExt->Device.QueueFlags & QUEUE_FLAG_FROZEN_REMOVED)
            return STATUS_NO_SUCH_DEVICE;
    }

    AtaReqThawQueue(DevExt, QUEUE_FLAG_FROZEN_PNP);
    return STATUS_SUCCESS;
}

/* STOP AND REMOVE ************************************************************/

static
CODE_SEG("PAGE")
NTSTATUS
AtaDevStop(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    PAGED_CODE();

    AtaReqFreezeQueue(DevExt, QUEUE_FLAG_FROZEN_PNP);
    AtaReqWaitForOutstandingIoToComplete(&DevExt->Device, NULL);

    return STATUS_SUCCESS;
}

/* Memory pages of these files could not be reached without the device */
static
CODE_SEG("PAGE")
NTSTATUS
AtaDevQueryLeave(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    PATAPORT_COMMON_EXTENSION Common = &DevExt->Common;

    PAGED_CODE();

    return (Common->PageFiles || Common->HibernateFiles || Common->DumpFiles) ? STATUS_DEVICE_BUSY : STATUS_SUCCESS;
}

/* The device accepts no command any more, and what the start has set up is taken back. A command at the drive goes on */
static
CODE_SEG("PAGE")
VOID
AtaDevTakeDown(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    PAGED_CODE();

    AtaReqFreezeQueue(DevExt, QUEUE_FLAG_FROZEN_PNP | QUEUE_FLAG_FROZEN_REMOVED);
    AtaReqFlushDeviceQueue(&DevExt->Device);

    if (DevExt->Device.PowerIdleCounter)
    {
        PoRegisterDeviceForIdleDetection(DevExt->Common.Self, 0, 0, PowerDeviceD3);
        DevExt->Device.PowerIdleCounter = NULL;
    }
    AtaPdoWmiRegistration(DevExt, FALSE);

    /* Not every class driver releases the device, and the next one has to get it */
    DevExt->DeviceClaimed = FALSE;
}

/* A device that is still there keeps its object: it was disabled, and it may be started again */
static
CODE_SEG("PAGE")
NTSTATUS
AtaDevRemove(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _Inout_ PIRP Irp)
{
    BOOLEAN IsMissing = DevExt->ReportedMissing;

    PAGED_CODE();

    AtaDevTakeDown(DevExt);
    AtaReqWaitForOutstandingIoToComplete(&DevExt->Device, NULL);

    /* These belong to the drivers that go now */
    AtaReqThawQueue(DevExt, QUEUE_FLAG_FROZEN_QUEUE_FREEZE | QUEUE_FLAG_FROZEN_QUEUE_LOCK);

    if (IsMissing)
    {
        IoReleaseRemoveLockAndWait(&DevExt->Common.RemoveLock, Irp);
        AtaFdoDeviceListInsert(DevExt->Common.FdoExt, DevExt, FALSE);
        AtaPdoFreeDevice(DevExt);
    }

    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);

    if (!IsMissing)
        IoReleaseRemoveLock(&DevExt->Common.RemoveLock, Irp);

    return STATUS_SUCCESS;
}

/* DISPATCH *******************************************************************/

/* For a request that AtaPnpRepeatRequest sends to the parent: the sender owns it, and waits only if it was pending */
NTSTATUS
NTAPI
AtaPdoCompletionRoutine(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_reads_opt_(_Inexpressible_("varies")) PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    if (Irp->PendingReturned)
        KeSetEvent(Context, IO_NO_INCREMENT, FALSE);

    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
CODE_SEG("PAGE")
NTSTATUS
AtaDevPnp(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    PAGED_CODE();

    INFO("(%p, %p) Tid.%lu %s\n",
         DevExt->Common.Self,
         Irp,
         DevExt->Device.AtaScsiAddress.TargetId,
         GetIRPMinorFunctionString(IoStack->MinorFunction));

    Status = IoAcquireRemoveLock(&DevExt->Common.RemoveLock, Irp);
    if (!NT_SUCCESS(Status))
    {
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    switch (IoStack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            Status = AtaDevStart(DevExt);
            break;

        case IRP_MN_STOP_DEVICE:
            Status = AtaDevStop(DevExt);
            break;

        case IRP_MN_REMOVE_DEVICE:
            return AtaDevRemove(DevExt, Irp);

        /* The removal of the port ends the commands at the drive. Without that they end by themselves */
        case IRP_MN_SURPRISE_REMOVAL:
            AtaDevTakeDown(DevExt);
            Status = STATUS_SUCCESS;
            break;

        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_QUERY_REMOVE_DEVICE:
            Status = AtaDevQueryLeave(DevExt);
            break;

        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
            Status = STATUS_SUCCESS;
            break;

        case IRP_MN_QUERY_ID:
            Status = AtaDevQueryId(DevExt, Irp);
            break;

        case IRP_MN_QUERY_DEVICE_TEXT:
            Status = AtaDevQueryText(DevExt, Irp);
            break;

        case IRP_MN_QUERY_CAPABILITIES:
            Status = AtaDevQueryCapabilities(DevExt, Irp);
            break;

        case IRP_MN_QUERY_DEVICE_RELATIONS:
            Status = AtaDevQueryRelations(DevExt, Irp);
            break;

        case IRP_MN_QUERY_PNP_DEVICE_STATE:
            Status = AtaPnpQueryPnpDeviceState(&DevExt->Common, Irp);
            break;

        case IRP_MN_DEVICE_USAGE_NOTIFICATION:
            Status = AtaPnpQueryDeviceUsageNotification(&DevExt->Common, Irp);
            break;

        default:
            Status = Irp->IoStatus.Status;
            break;
    }

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    IoReleaseRemoveLock(&DevExt->Common.RemoveLock, Irp);

    return Status;
}

CODE_SEG("PAGE")
NTSTATUS
NTAPI
AtaDispatchPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PAGED_CODE();

    if (IS_FDO(DeviceObject->DeviceExtension))
        return AtaFdoPnp(DeviceObject->DeviceExtension, Irp);

    return AtaDevPnp(DeviceObject->DeviceExtension, Irp);
}
