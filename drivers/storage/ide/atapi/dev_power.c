/*
 * PROJECT:     ReactOS ATA Port Driver
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Power management
 * COPYRIGHT:   Copyright 2026 Dmitry Borisov <di.sean@protonmail.com>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "atapi.h"
#include "atairp.h"
#include "ataqueue.h"
#include "device.h"

#define ATA_FLUSH_TIMEOUT    30
#define ATA_POWER_TIMEOUT    20

static REQUEST_POWER_COMPLETE AtaPowerSystemDone;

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

    AtaIrpEnd(&DevExt->Common, Irp, Status, IO_NO_INCREMENT);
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

/* For commands without data */
static
NTSTATUS
AtaPowerSendCommand(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ UCHAR Command,
    _In_ ULONG Seconds)
{
    PATAPORT_PORT_DATA Port = DevExt->Device.PortData;
    const ATA_TASKFILE TaskFile = { .Command = Command };

    Port->Worker.InternalRequest.TaskFile = TaskFile;
    Port->Worker.InternalRequest.TimeOut = Seconds;
    Port->Worker.InternalRequest.Flags = 0;

    return AtaPortSendRequest(Port, DevExt);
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
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    UCHAR FlushCommand = AtaDeviceGetFlushCacheCommand(DevExt);
    POWER_STATE PowerState;
    NTSTATUS Status = STATUS_SUCCESS;

    PowerState.DeviceState = PowerDeviceD3;
    PoSetPowerState(DevExt->Common.Self, DevicePowerState, PowerState);

    AtaReqFreezeQueue(DevExt, QUEUE_FLAG_FROZEN_POWER);

    if (FlushCommand)
        Status = AtaPowerSendCommand(DevExt, FlushCommand, ATA_FLUSH_TIMEOUT);
    if (Status != STATUS_ADAPTER_HARDWARE_ERROR)
        Status = AtaPowerSendCommand(DevExt, IDE_COMMAND_STANDBY_IMMEDIATE, ATA_POWER_TIMEOUT);
    if (Status == STATUS_ADAPTER_HARDWARE_ERROR)
        return Status;

    AtaPowerSetState(DevExt, PowerDeviceD3);

    return STATUS_SUCCESS;
}

static
NTSTATUS
AtaPowerUp(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ DEVICE_POWER_STATE NewState)
{
    POWER_STATE PowerState;
    NTSTATUS Status;

    /* A device that refuses the command wakes with its next access to the media */
    Status = AtaPowerSendCommand(DevExt, IDE_COMMAND_IDLE_IMMEDIATE, ATA_POWER_TIMEOUT);
    if (Status == STATUS_ADAPTER_HARDWARE_ERROR)
        return Status;

    AtaPowerSetState(DevExt, NewState);

    PowerState.DeviceState = NewState;
    PoSetPowerState(DevExt->Common.Self, DevicePowerState, PowerState);

    AtaDevThaw(&DevExt->Device, QUEUE_FLAG_FROZEN_POWER);

    /* The settings may be lost. Those of a device that is not started are not known yet */
    if (AtaDevIsStarted(DevExt))
    {
        _InterlockedOr(&DevExt->Worker.EventsPending, ACTION_DEVICE_CONFIG);
        _InterlockedOr(&DevExt->Device.PortData->Worker.EventsPending, ACTION_DEVICE_CONFIG);
    }

    return STATUS_SUCCESS;
}

/* One event stands for all requests that have come */
NTSTATUS
AtaPowerServe(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    DEVICE_POWER_STATE NewState;
    NTSTATUS Status = STATUS_SUCCESS;
    PIRP Irp;

    while ((Irp = AtaPowerFirstIrp(DevExt)) != NULL)
    {
        NewState = IoGetCurrentIrpStackLocation(Irp)->Parameters.Power.State.DeviceState;

        if (NewState != DevExt->Common.DevicePowerState)
            Status = (NewState == PowerDeviceD3) ? AtaPowerDown(DevExt) : AtaPowerUp(DevExt, NewState);

        if (Status == STATUS_ADAPTER_HARDWARE_ERROR)
            return Status;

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
    UNREFERENCED_PARAMETER(PortData);

    return (DevExt->Common.DevicePowerState == PowerDeviceD0) ? STATUS_SUCCESS : AtaPowerUp(DevExt, PowerDeviceD0);
}

/* DEVICE OBJECTS *************************************************************/

/* The port thread serves the requests in their order, also those that change nothing by then */
static
NTSTATUS
AtaPowerSetDevice(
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
        AtaIrpEnd(&DevExt->Common, Irp, Status, IO_NO_INCREMENT);

    return STATUS_PENDING;
}

/* The device request that belongs to a system request has ended, and its result is that of the system request */
static
VOID
NTAPI
AtaPowerSystemDone(
    _In_ PDEVICE_OBJECT Pdo,
    _In_ UCHAR Minor,
    _In_ POWER_STATE State,
    _In_opt_ PVOID SystemIrp,
    _In_ PIO_STATUS_BLOCK IoStatus)
{
    UNREFERENCED_PARAMETER(Minor);
    UNREFERENCED_PARAMETER(State);

    AtaIrpEnd(Pdo->DeviceExtension, SystemIrp, IoStatus->Status, IO_NO_INCREMENT);
}

/* A device sleeps with the system. After that it wakes for its first command */
static
NTSTATUS
AtaPowerSetSystem(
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
    DevExt->Common.SystemPowerState = IoStack->Parameters.Power.State.SystemState;
    KeReleaseSpinLock(&DevExt->Device.QueueLock, OldIrql);

    if (OldState != PowerState.SystemState)
        PoSetPowerState(DevExt->Common.Self, SystemPowerState, PowerState);

    if (OldState != PowerSystemWorking ||
        PowerState.SystemState == PowerSystemWorking ||
        !AtaDevIsStarted(DevExt))
    {
        AtaPowerWakeForWork(DevExt);
        AtaIrpEnd(&DevExt->Common, Irp, STATUS_SUCCESS, IO_NO_INCREMENT);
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

    Status = PoRequestPowerIrp(DevExt->Common.Self, IRP_MN_SET_POWER, PowerState, AtaPowerSystemDone, Irp, NULL);
    if (!NT_SUCCESS(Status))
        AtaIrpEnd(&DevExt->Common, Irp, Status, IO_NO_INCREMENT);

    return STATUS_PENDING;
}

static
NTSTATUS
AtaPowerDevice(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = Irp->IoStatus.Status;

    if (IoStack->MinorFunction == IRP_MN_SET_POWER && IoStack->Parameters.Power.Type == SystemPowerState)
        return AtaPowerSetSystem(DevExt, Irp);

    if (IoStack->MinorFunction == IRP_MN_SET_POWER && IoStack->Parameters.Power.Type == DevicePowerState)
        return AtaPowerSetDevice(DevExt, Irp);

    if (IoStack->MinorFunction == IRP_MN_QUERY_POWER)
        Status = STATUS_SUCCESS;

    return AtaIrpEnd(&DevExt->Common, Irp, Status, IO_NO_INCREMENT);
}

/* TODO: A sleeping system does not ask for a power state of the channel, so the channel stays in D0 */
static
NTSTATUS
AtaPowerChannel(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt,
    _Inout_ PIRP Irp)
{
    if (IoGetCurrentIrpStackLocation(Irp)->MinorFunction == IRP_MN_QUERY_POWER)
        Irp->IoStatus.Status = STATUS_SUCCESS;

    return AtaIrpPassDown(&ChanExt->Common, Irp);
}

NTSTATUS
NTAPI
AtaDispatchPower(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    NTSTATUS Status = AtaIrpBegin(DeviceObject->DeviceExtension, Irp);

    if (!NT_SUCCESS(Status))
        return Status;

    if (IS_FDO(DeviceObject->DeviceExtension))
        return AtaPowerChannel(DeviceObject->DeviceExtension, Irp);

    return AtaPowerDevice(DeviceObject->DeviceExtension, Irp);
}
