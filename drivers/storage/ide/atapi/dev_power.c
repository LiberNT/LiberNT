/*
 * PROJECT:     LiberNT ATA Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Power requests of the devices and of the channel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "atapi.h"

#define ATA_FLUSH_TIMEOUT    30
#define ATA_POWER_TIMEOUT    20

static REQUEST_POWER_COMPLETE AtaPdoSystemPowerDone;

static
NTSTATUS
AtaPowerComplete(
    _In_ PATAPORT_COMMON_EXTENSION CommonExt,
    _Inout_ PIRP Irp,
    _In_ NTSTATUS Status)
{
    Irp->IoStatus.Status = Status;

    PoStartNextPowerIrp(Irp);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);

    IoReleaseRemoveLock(&CommonExt->RemoveLock, Irp);

    return Status;
}

/* A command that came while nobody could ask for power still waits for it */
static
VOID
AtaPowerWakeForWork(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    PATAPORT_IO_CONTEXT Device = &DevExt->Device;
    POWER_STATE PowerState;
    BOOLEAN NeedsPower;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Device->QueueLock, &OldIrql);
    NeedsPower = DevExt->Common.DevicePowerState != PowerDeviceD0 &&
                 DevExt->Common.SystemPowerState == PowerSystemWorking &&
                 !IsListEmpty(&Device->DeviceQueueList);
    KeReleaseSpinLock(&Device->QueueLock, OldIrql);

    if (!NeedsPower)
        return;

    PowerState.DeviceState = PowerDeviceD0;
    (VOID)PoRequestPowerIrp(DevExt->Common.Self, IRP_MN_SET_POWER, PowerState, NULL, NULL, NULL);
}

/* PORT THREAD ****************************************************************/

/* A request stays in the queue until its work is done, because a reset can come in between */
static
PIRP
AtaPowerFirstIrp(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    PIRP Irp = NULL;
    KIRQL OldIrql;

    KeAcquireSpinLock(&DevExt->Device.QueueLock, &OldIrql);
    if (!IsListEmpty(&DevExt->PowerIrpQueueList))
        Irp = CONTAINING_RECORD(DevExt->PowerIrpQueueList.Flink, IRP, Tail.Overlay.ListEntry);
    KeReleaseSpinLock(&DevExt->Device.QueueLock, OldIrql);

    return Irp;
}

static
VOID
AtaPowerEndIrp(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _Inout_ PIRP Irp,
    _In_ NTSTATUS Status)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&DevExt->Device.QueueLock, &OldIrql);
    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
    KeReleaseSpinLock(&DevExt->Device.QueueLock, OldIrql);

    AtaPowerComplete(&DevExt->Common, Irp, Status);
}

/* The device is gone */
VOID
AtaDeviceFlushPowerIrpQueue(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    PIRP Irp;

    while ((Irp = AtaPowerFirstIrp(DevExt)) != NULL)
        AtaPowerEndIrp(DevExt, Irp, STATUS_NO_SUCH_DEVICE);
}

UCHAR
AtaDeviceGetFlushCacheCommand(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    PIDENTIFY_DEVICE_DATA IdentifyData = &DevExt->IdentifyDeviceData;

    if (IS_ATAPI(&DevExt->Device))
        return 0;

    if ((DevExt->Device.DeviceFlags & DEVICE_LBA48) && AtaDevHasFlushCacheExt(IdentifyData))
        return IDE_COMMAND_FLUSH_CACHE_EXT;

    return AtaDevHasFlushCache(IdentifyData) ? IDE_COMMAND_FLUSH_CACHE : 0;
}

static
NTSTATUS
AtaPowerSendCommand(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ UCHAR Command,
    _In_ ULONG TimeOut)
{
    PATA_DEVICE_REQUEST Request = &PortData->Worker.InternalRequest;

    Request->Flags = 0;
    Request->TimeOut = TimeOut;
    RtlZeroMemory(&Request->TaskFile, sizeof(Request->TaskFile));
    Request->TaskFile.Command = Command;

    return AtaPortSendRequest(PortData, DevExt);
}

static
VOID
AtaPowerSetState(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ DEVICE_POWER_STATE State)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&DevExt->Device.QueueLock, &OldIrql);
    DevExt->Common.DevicePowerState = State;
    KeReleaseSpinLock(&DevExt->Device.QueueLock, OldIrql);
}

/* A device may refuse these commands. Only a channel that needs a reset has to repeat them */
static
NTSTATUS
AtaPowerDown(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    UCHAR FlushCommand = AtaDeviceGetFlushCacheCommand(DevExt);
    POWER_STATE PowerState;
    NTSTATUS Status = STATUS_SUCCESS;

    PowerState.DeviceState = PowerDeviceD3;
    PoSetPowerState(DevExt->Common.Self, DevicePowerState, PowerState);

    AtaReqFreezeQueue(DevExt, QUEUE_FLAG_FROZEN_POWER);

    if (FlushCommand)
        Status = AtaPowerSendCommand(PortData, DevExt, FlushCommand, ATA_FLUSH_TIMEOUT);
    if (Status != STATUS_ADAPTER_HARDWARE_ERROR)
        Status = AtaPowerSendCommand(PortData, DevExt, IDE_COMMAND_STANDBY_IMMEDIATE, ATA_POWER_TIMEOUT);
    if (Status == STATUS_ADAPTER_HARDWARE_ERROR)
        return Status;

    AtaPowerSetState(DevExt, PowerDeviceD3);

    return STATUS_SUCCESS;
}

static
NTSTATUS
AtaPowerUp(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ DEVICE_POWER_STATE NewState)
{
    POWER_STATE PowerState;
    NTSTATUS Status;

    /* A device that refuses the command wakes with its next access to the media */
    Status = AtaPowerSendCommand(PortData, DevExt, IDE_COMMAND_IDLE_IMMEDIATE, ATA_POWER_TIMEOUT);
    if (Status == STATUS_ADAPTER_HARDWARE_ERROR)
        return Status;

    AtaPowerSetState(DevExt, NewState);

    PowerState.DeviceState = NewState;
    PoSetPowerState(DevExt->Common.Self, DevicePowerState, PowerState);

    AtaReqThawQueue(DevExt, QUEUE_FLAG_FROZEN_POWER);

    /* The settings may be lost. Those of a device that is not started are not known yet */
    if (DevExt->Device.DeviceFlags & DEVICE_PNP_STARTED)
    {
        _InterlockedOr(&DevExt->Worker.EventsPending, ACTION_DEVICE_CONFIG);
        _InterlockedOr(&PortData->Worker.EventsPending, ACTION_DEVICE_CONFIG);
    }

    return STATUS_SUCCESS;
}

NTSTATUS
AtaPortDeviceProcessPowerChange(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    DEVICE_POWER_STATE NewState;
    NTSTATUS Status = STATUS_SUCCESS;
    PIRP Irp;

    /* One event stands for all requests that have come */
    while ((Irp = AtaPowerFirstIrp(DevExt)) != NULL)
    {
        NewState = IoGetCurrentIrpStackLocation(Irp)->Parameters.Power.State.DeviceState;

        if (NewState != DevExt->Common.DevicePowerState)
        {
            if (NewState == PowerDeviceD3)
                Status = AtaPowerDown(PortData, DevExt);
            else
                Status = AtaPowerUp(PortData, DevExt, NewState);

            if (Status == STATUS_ADAPTER_HARDWARE_ERROR)
                return Status;
        }

        AtaPowerEndIrp(DevExt, Irp, STATUS_SUCCESS);
    }

    AtaPowerWakeForWork(DevExt);

    return STATUS_SUCCESS;
}

/* A scan needs a device that answers */
NTSTATUS
AtaPortCheckDevicePowerState(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    if (DevExt->Common.DevicePowerState == PowerDeviceD0)
        return STATUS_SUCCESS;

    INFO("CH %lu: Powering up idle device '%s'\n", PortData->PortNumber, DevExt->FriendlyName);

    return AtaPowerUp(PortData, DevExt, PowerDeviceD0);
}

/* DEVICE OBJECTS *************************************************************/

/* The port thread serves the requests in their order, also those that change nothing by then */
static
NTSTATUS
AtaPdoSetDevicePower(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _Inout_ PIRP Irp)
{
    PATAPORT_IO_CONTEXT Device = &DevExt->Device;
    NTSTATUS Status = STATUS_PENDING;
    KIRQL OldIrql;

    IoMarkIrpPending(Irp);

    KeAcquireSpinLock(&Device->QueueLock, &OldIrql);

    if (Device->QueueFlags & QUEUE_FLAG_FROZEN_REMOVED)
    {
        Status = STATUS_NO_SUCH_DEVICE;
    }
    else if (!(Device->DeviceFlags & DEVICE_PNP_STARTED))
    {
        Status = STATUS_SUCCESS;
    }
    else
    {
        /* The device may be removed as soon as the request is done, and the lock holds the port thread back */
        InsertTailList(&DevExt->PowerIrpQueueList, &Irp->Tail.Overlay.ListEntry);
        AtaDeviceQueueEvent(Device->PortData, DevExt, ACTION_DEVICE_POWER);
    }

    KeReleaseSpinLock(&Device->QueueLock, OldIrql);

    if (Status != STATUS_PENDING)
        AtaPowerComplete(&DevExt->Common, Irp, Status);

    return STATUS_PENDING;
}

static
VOID
NTAPI
AtaPdoSystemPowerDone(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ UCHAR MinorFunction,
    _In_ POWER_STATE PowerState,
    _In_opt_ PVOID Context,
    _In_ PIO_STATUS_BLOCK IoStatus)
{
    PATAPORT_DEVICE_EXTENSION DevExt = DeviceObject->DeviceExtension;

    UNREFERENCED_PARAMETER(MinorFunction);
    UNREFERENCED_PARAMETER(PowerState);

    AtaPowerComplete(&DevExt->Common, Context, IoStatus->Status);
}

/* A device sleeps with the system. After that it wakes for its first command */
static
NTSTATUS
AtaPdoSetSystemPower(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    POWER_STATE PowerState = IoStack->Parameters.Power.State;
    SYSTEM_POWER_STATE OldState;
    NTSTATUS Status;
    KIRQL OldIrql;

    IoMarkIrpPending(Irp);

    /* From here on a command does not wake the device of a system that goes to sleep */
    KeAcquireSpinLock(&DevExt->Device.QueueLock, &OldIrql);
    OldState = DevExt->Common.SystemPowerState;
    DevExt->Common.SystemPowerState = PowerState.SystemState;
    KeReleaseSpinLock(&DevExt->Device.QueueLock, OldIrql);

    if (OldState != PowerState.SystemState)
        PoSetPowerState(DevExt->Common.Self, SystemPowerState, PowerState);

    if (OldState != PowerSystemWorking ||
        PowerState.SystemState == PowerSystemWorking ||
        !(DevExt->Device.DeviceFlags & DEVICE_PNP_STARTED))
    {
        AtaPowerWakeForWork(DevExt);
        AtaPowerComplete(&DevExt->Common, Irp, STATUS_SUCCESS);
        return STATUS_PENDING;
    }

    /* The firmware looks for the device right after a restart */
    if (PowerState.SystemState == PowerSystemShutdown &&
        IoStack->Parameters.Power.ShutdownType == PowerActionShutdownReset)
    {
        PowerState.DeviceState = PowerDeviceD0;
    }
    else
    {
        PowerState.DeviceState = PowerDeviceD3;
    }

    Status = PoRequestPowerIrp(DevExt->Common.Self,
                               IRP_MN_SET_POWER,
                               PowerState,
                               AtaPdoSystemPowerDone,
                               Irp,
                               NULL);
    if (!NT_SUCCESS(Status))
        AtaPowerComplete(&DevExt->Common, Irp, Status);

    return STATUS_PENDING;
}

static
NTSTATUS
AtaPdoPower(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);

    if (IoStack->MinorFunction == IRP_MN_QUERY_POWER)
        return AtaPowerComplete(&DevExt->Common, Irp, STATUS_SUCCESS);

    if (IoStack->MinorFunction == IRP_MN_SET_POWER)
    {
        if (IoStack->Parameters.Power.Type == SystemPowerState)
            return AtaPdoSetSystemPower(DevExt, Irp);
        if (IoStack->Parameters.Power.Type == DevicePowerState)
            return AtaPdoSetDevicePower(DevExt, Irp);
    }

    return AtaPowerComplete(&DevExt->Common, Irp, Irp->IoStatus.Status);
}

static
NTSTATUS
AtaFdoPower(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt,
    _Inout_ PIRP Irp)
{
    NTSTATUS Status;

    /* TODO: A sleeping system does not ask for a power state of the channel, so the channel stays in D0 */
    if (IoGetCurrentIrpStackLocation(Irp)->MinorFunction == IRP_MN_QUERY_POWER)
        Irp->IoStatus.Status = STATUS_SUCCESS;

    PoStartNextPowerIrp(Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    Status = PoCallDriver(ChanExt->Common.LowerDeviceObject, Irp);

    IoReleaseRemoveLock(&ChanExt->Common.RemoveLock, Irp);

    return Status;
}

NTSTATUS
NTAPI
AtaDispatchPower(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PATAPORT_COMMON_EXTENSION CommonExt = DeviceObject->DeviceExtension;
    NTSTATUS Status;

    Status = IoAcquireRemoveLock(&CommonExt->RemoveLock, Irp);
    if (!NT_SUCCESS(Status))
    {
        Irp->IoStatus.Status = Status;
        PoStartNextPowerIrp(Irp);
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    if (IS_FDO(CommonExt))
        return AtaFdoPower(DeviceObject->DeviceExtension, Irp);

    return AtaPdoPower(DeviceObject->DeviceExtension, Irp);
}
