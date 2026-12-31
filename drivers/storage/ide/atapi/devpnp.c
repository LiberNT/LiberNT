/*
 * PROJECT:     LiberNT ATA Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A disk or a CD-ROM drive is started, stopped and removed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "atapi.h"
#include "atairp.h"
#include "ataqueue.h"
#include "channel.h"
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

    /* The class driver sends its first command after the start */
    AtaDevThaw(&DevExt->Device, QUEUE_FLAG_FROZEN_PNP);

    return STATUS_SUCCESS;
}

/* STOP AND REMOVE ************************************************************/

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
    AtaDevAbortWaiting(&DevExt->Device);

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
    AtaDevDrain(&DevExt->Device);

    /* These belong to the drivers that go now */
    AtaDevThaw(&DevExt->Device, QUEUE_FLAG_FROZEN_QUEUE_FREEZE | QUEUE_FLAG_FROZEN_QUEUE_LOCK);

    if (!IsMissing)
        return AtaIrpEnd(&DevExt->Common, Irp, STATUS_SUCCESS, IO_NO_INCREMENT);

    IoReleaseRemoveLockAndWait(&DevExt->Common.RemoveLock, Irp);
    AtaFdoDeviceListInsert(DevExt->Common.FdoExt, DevExt, FALSE);
    AtaPdoFreeDevice(DevExt);

    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);

    return STATUS_SUCCESS;
}

/* DISPATCH *******************************************************************/

/* For a request that AtaPnpRepeatRequest sends to the parent: the sender owns it, and waits only if it was pending */
NTSTATUS
NTAPI
AtaPdoCompletionRoutine(
    _In_ PDEVICE_OBJECT Unused,
    _In_ PIRP Irp,
    _In_reads_opt_(_Inexpressible_("varies")) PVOID SenderEvent)
{
    UNREFERENCED_PARAMETER(Unused);

    if (Irp->PendingReturned)
        KeSetEvent(SenderEvent, IO_NO_INCREMENT, FALSE);

    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* The requests that every device object answers for itself. All others keep their status */
static
CODE_SEG("PAGE")
NTSTATUS
AtaDevAnswerQuery(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _Inout_ PIRP Irp)
{
    PAGED_CODE();

    switch (IoGetCurrentIrpStackLocation(Irp)->MinorFunction)
    {
        case IRP_MN_QUERY_ID:
            return AtaDevQueryId(DevExt, Irp);

        case IRP_MN_QUERY_DEVICE_TEXT:
            return AtaDevQueryText(DevExt, Irp);

        case IRP_MN_QUERY_CAPABILITIES:
            return AtaDevQueryCapabilities(DevExt, Irp);

        case IRP_MN_QUERY_DEVICE_RELATIONS:
            return AtaDevQueryRelations(DevExt, Irp);

        case IRP_MN_QUERY_PNP_DEVICE_STATE:
            return AtaPnpQueryPnpDeviceState(&DevExt->Common, Irp);

        case IRP_MN_DEVICE_USAGE_NOTIFICATION:
            return AtaPnpQueryDeviceUsageNotification(&DevExt->Common, Irp);

        default:
            return Irp->IoStatus.Status;
    }
}

static
CODE_SEG("PAGE")
NTSTATUS
AtaDevPnp(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _Inout_ PIRP Irp)
{
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    switch (IoGetCurrentIrpStackLocation(Irp)->MinorFunction)
    {
        case IRP_MN_REMOVE_DEVICE:
            return AtaDevRemove(DevExt, Irp);

        case IRP_MN_START_DEVICE:
            Status = AtaDevStart(DevExt);
            break;

        case IRP_MN_STOP_DEVICE:
            AtaReqFreezeQueue(DevExt, QUEUE_FLAG_FROZEN_PNP);
            AtaDevDrain(&DevExt->Device);
            break;

        /* The removal of the port ends the commands at the drive. Without that they end by themselves */
        case IRP_MN_SURPRISE_REMOVAL:
            AtaDevTakeDown(DevExt);
            break;

        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_QUERY_REMOVE_DEVICE:
            Status = AtaDevQueryLeave(DevExt);
            break;

        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
            break;

        default:
            Status = AtaDevAnswerQuery(DevExt, Irp);
            break;
    }

    return AtaIrpEnd(&DevExt->Common, Irp, Status, IO_NO_INCREMENT);
}

CODE_SEG("PAGE")
NTSTATUS
NTAPI
AtaDispatchPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    NTSTATUS Status;

    PAGED_CODE();

    INFO("Device object %p: %s\n",
         DeviceObject,
         GetIRPMinorFunctionString(IoGetCurrentIrpStackLocation(Irp)->MinorFunction));

    Status = AtaIrpBegin(DeviceObject->DeviceExtension, Irp);
    if (!NT_SUCCESS(Status))
        return Status;

    return IS_FDO(DeviceObject->DeviceExtension) ? AtaChanPnp(DeviceObject->DeviceExtension, Irp)
                                                 : AtaDevPnp(DeviceObject->DeviceExtension, Irp);
}
