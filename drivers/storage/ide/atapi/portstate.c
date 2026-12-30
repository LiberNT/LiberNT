/*
 * PROJECT:     LiberNT ATA Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The thread of a port: resets, scans, configuration, error handling and power changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "atapi.h"
#include "ataqueue.h"

#define DEVICE_RESET_LIMIT 4
#define PORT_RESET_LIMIT   10
#define STATE_LOOP_LIMIT   1500

/* The last action, after those of ATA_PORT_ACTION: the link has changed, so there may be a new device */
#define ACTION_FIND_NEW_DEVICES (1 << 8)

/* ATA_WORKER_CONTEXT.Flags: the PnP manager waits for what this run finds */
#define WORKER_FLAG_PNP_SCAN 0x00000004

static DRIVER_CONTROL AtaPortControllerReady;

/* EVENTS *********************************************************************/

static
BOOLEAN
AtaPortClearEvent(
    _Inout_ volatile LONG *EventsPending,
    _In_ ATA_PORT_ACTION Action)
{
    return (_InterlockedAnd(EventsPending, ~(LONG)Action) & Action) != 0;
}

/* Called with the interrupt lock held. The commands keep their slots until AtaPortResumeIo sends them again */
static
VOID
AtaPortPauseCommands(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ BOOLEAN Reset)
{
    PATA_DEVICE_REQUEST Internal = &PortData->Worker.InternalRequest;

    ASSERT(KeGetCurrentIrql() > DISPATCH_LEVEL);

    if ((PortData->ActiveSlotsBitmap & 1) && (PortData->Slots[0] == Internal))
    {
        if (Reset)
            Internal->SrbStatus = SRB_STATUS_BUS_RESET;

        PortData->ActiveSlotsBitmap &= ~1UL;
        AtaReqStartCompletionDpc(Internal);
    }

    if (PortData->ActiveSlotsBitmap)
    {
        PortData->Worker.PausedSlotsBitmap |= PortData->ActiveSlotsBitmap;
        PortData->ActiveSlotsBitmap = 0;

        /* The port thread may be waiting for these commands */
        KeInsertQueueDpc(&PortData->Worker.Dpc, NULL, NULL);
    }

    PortData->AbortChannel(PortData->ChannelContext, Reset);
}

/* Called with the interrupt lock held */
static
VOID
AtaPortRaiseEvents(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_opt_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ ULONG Events)
{
    if (DevExt)
        _InterlockedOr(&DevExt->Worker.EventsPending, Events);
    _InterlockedOr(&PortData->Worker.EventsPending, Events);

    if (PortData->InterruptFlags & PORT_INT_FLAG_IS_IO_ACTIVE)
    {
        _InterlockedAnd(&PortData->InterruptFlags, ~PORT_INT_FLAG_IS_IO_ACTIVE);
        KeInsertQueueDpc(&PortData->Worker.Dpc, NULL, NULL);
    }
}

/* Called with the interrupt lock held. Without a request it is not known which command failed */
static
VOID
AtaPortHandleFailure(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_opt_ PATA_DEVICE_REQUEST Request,
    _In_ BOOLEAN Reset)
{
    PATAPORT_DEVICE_EXTENSION DevExt = NULL;
    ULONG Events = 0;

    if (!Request)
    {
        Reset = TRUE;
    }
    else if (!(Request->Flags & REQUEST_FLAG_INTERNAL))
    {
        ASSERT_REQUEST(Request);
        ASSERT(PortData->Worker.FailedRequest == NULL);

        PortData->Worker.FailedRequest = Request;
        DevExt = CONTAINING_RECORD(Request->Device, ATAPORT_DEVICE_EXTENSION, Device);
        Events = ACTION_DEVICE_ERROR;
    }

    AtaPortPauseCommands(PortData, Reset);
    AtaPortRaiseEvents(PortData, DevExt, Events);
    if (Reset)
        AtaPortRaiseEvents(PortData, NULL, ACTION_PORT_RESET);
}

DECLSPEC_NOINLINE_FROM_PAGED
VOID
AtaDeviceQueueEvent(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_opt_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ ATA_PORT_ACTION Action)
{
    KIRQL OldIrql;

    ASSERT(!(Action & (ACTION_PORT_RESET | ACTION_DEVICE_ERROR)));

    OldIrql = KeAcquireInterruptSpinLock(PortData->InterruptObject);
    AtaPortRaiseEvents(PortData, DevExt, Action);
    KeReleaseInterruptSpinLock(PortData->InterruptObject, OldIrql);
}

/* A reset costs the devices their settings, so they are identified and configured again */
static
VOID
AtaPortNoteReset(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ ULONG DeviceBitmap)
{
    PATAPORT_CHANNEL_EXTENSION ChanExt = CONTAINING_RECORD(PortData, ATAPORT_CHANNEL_EXTENSION, PortData);
    PATAPORT_DEVICE_EXTENSION DevExt;
    ATA_SCSI_ADDRESS Address;
    ULONG Events;

    _InterlockedOr(&PortData->Worker.EventsPending, ACTION_ENUM_DEVICE | ACTION_DEVICE_CONFIG | ACTION_PORT_TIMING);

    Address.AsULONG = 0;
    while ((DevExt = AtaFdoFindNextDeviceByPath(ChanExt, &Address, FALSE, NULL)) != NULL)
    {
        if (!(DeviceBitmap & (1UL << Address.TargetId)))
            continue;

        /* The initial task file of a device is known only after its start */
        Events = ACTION_ENUM_DEVICE;
        if (DevExt->Device.DeviceFlags & DEVICE_PNP_STARTED)
            Events |= ACTION_DEVICE_CONFIG;

        _InterlockedOr(&DevExt->Worker.EventsPending, Events);
    }
}

VOID
__cdecl
AtaPortNotification(
    _In_ PORT_NOTIFICATION_TYPE NotificationType,
    _In_ PVOID PortContext,
    ...)
{
    PATAPORT_PORT_DATA PortData = PortContext;
    ULONG Bitmap, Slot;
    va_list Arguments;

    va_start(Arguments, PortContext);

    switch (NotificationType)
    {
        case AtaRequestComplete:
            ASSERT(KeGetCurrentIrql() > DISPATCH_LEVEL);

            Bitmap = va_arg(Arguments, ULONG);
            PortData->ActiveSlotsBitmap &= ~Bitmap;

            for (; Bitmap != 0; Bitmap &= Bitmap - 1)
            {
                _BitScanForward(&Slot, Bitmap);
                ASSERT(PortData->Slots[Slot] && PortData->Slots[Slot]->Slot == Slot);
                AtaReqStartCompletionDpc(PortData->Slots[Slot]);
            }
            break;

        case AtaRequestFailed:
            AtaPortHandleFailure(PortData, va_arg(Arguments, PATA_DEVICE_REQUEST), FALSE);
            break;

        case AtaBusChangeDetected:
            if (PortData->InterruptFlags & PORT_INT_FLAG_IGNORE_LINK_IRQ)
                break;

            AtaPortPauseCommands(PortData, TRUE);
            AtaPortRaiseEvents(PortData, NULL, ACTION_PORT_RESET | ACTION_FIND_NEW_DEVICES);
            break;

        case AtaResetDetected:
            ASSERT(PortData->Worker.Thread == KeGetCurrentThread());
            ASSERT(!(PortData->InterruptFlags & PORT_INT_FLAG_IS_IO_ACTIVE));

            AtaPortNoteReset(PortData, va_arg(Arguments, ULONG));
            break;

        case AtaAsyncNotificationDetected:
            ASSERT(KeGetCurrentIrql() > DISPATCH_LEVEL);

            KeInsertQueueDpc(&PortData->Worker.NotificationDpc, UlongToPtr(va_arg(Arguments, ULONG)), NULL);
            break;

        default:
            ERR("CH %lu: Unsupported notification %lu\n", PortData->PortNumber, NotificationType);
            break;
    }

    va_end(Arguments);
}

VOID
AtaPortTimeout(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ ULONG Slot)
{
    PATA_DEVICE_REQUEST Request = PortData->Slots[Slot];
    PATAPORT_DEVICE_EXTENSION DevExt;

    ASSERT_REQUEST(Request);

    DevExt = CONTAINING_RECORD(Request->Device, ATAPORT_DEVICE_EXTENSION, Device);

    ERR("CH %lu: Command %02x in slot %lu timed out after %lu s, flags %lx, device %u '%s'\n",
        PortData->PortNumber,
        (Request->Flags & REQUEST_FLAG_PACKET_COMMAND) ? Request->Cdb[0] : Request->TaskFile.Command,
        Slot,
        Request->TimeOut,
        Request->Flags,
        DevExt->Device.AtaScsiAddress.TargetId,
        DevExt->FriendlyName);

    Request->SrbStatus = SRB_STATUS_TIMEOUT;
    Request->Output.Status = IDE_STATUS_ERROR;
    Request->Output.Error = IDE_ERROR_COMMAND_ABORTED;

    AtaPortHandleFailure(PortData, Request, TRUE);
}

/* COMMANDS OF THE PORT THREAD ************************************************/

ATA_COMPLETION_ACTION
AtaPortCompleteInternalRequest(
    _In_ PATA_DEVICE_REQUEST Request)
{
    PATAPORT_PORT_DATA PortData = ((PATAPORT_IO_CONTEXT)Request->Device)->PortData;

    ASSERT(Request->Flags & REQUEST_FLAG_INTERNAL);
    KeSetEvent(&PortData->Worker.CompletionEvent, IO_NO_INCREMENT, FALSE);

    return COMPLETE_IRP;
}

/* The command takes the place of what is in slot 0: the slots belong to the port thread now */
NTSTATUS
AtaPortSendRequest(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    PATA_DEVICE_REQUEST Request = &PortData->Worker.InternalRequest;
    KIRQL OldIrql;

    ASSERT(PortData->QueueFlags & PORT_QUEUE_FLAG_STOPPED);

    KeClearEvent(&PortData->Worker.CompletionEvent);

    Request->Flags |= REQUEST_FLAG_INTERNAL;
    Request->Device = (PATA_IO_CONTEXT_COMMON)&DevExt->Device;

    PortData->Worker.OldRequest = PortData->Slots[0];
    PortData->Slots[0] = Request;

    KeAcquireSpinLock(&PortData->QueueLock, &OldIrql);
    PortData->TimerCount[0] = 0;
    PortData->ActiveTimersBitmap |= 1;
    KeReleaseSpinLockFromDpcLevel(&PortData->QueueLock);

    AtaReqSendRequest(Request);

    KeLowerIrql(OldIrql);

    KeWaitForSingleObject(&PortData->Worker.CompletionEvent, Executive, KernelMode, FALSE, NULL);

    KeAcquireSpinLock(&PortData->QueueLock, &OldIrql);
    PortData->ActiveTimersBitmap &= ~1UL;
    KeReleaseSpinLock(&PortData->QueueLock, OldIrql);

    PortData->Slots[0] = PortData->Worker.OldRequest;

    switch (Request->SrbStatus)
    {
        case SRB_STATUS_SUCCESS:
            return STATUS_SUCCESS;

        case SRB_STATUS_TIMEOUT:
        case SRB_STATUS_BUS_RESET:
            return STATUS_ADAPTER_HARDWARE_ERROR;

        default:
            return STATUS_IO_DEVICE_ERROR;
    }
}

/* ACTIONS ********************************************************************/

/* Finds a device that waits for the action. When there is none, the action is done for the whole port */
static
PATAPORT_DEVICE_EXTENSION
AtaPortFindDevice(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ ATA_PORT_ACTION Action)
{
    PATAPORT_CHANNEL_EXTENSION ChanExt = CONTAINING_RECORD(PortData, ATAPORT_CHANNEL_EXTENSION, PortData);
    PATAPORT_DEVICE_EXTENSION DevExt, Found = NULL;
    PSINGLE_LIST_ENTRY Entry;
    KIRQL OldIrql, OldLevel;

    KeAcquireSpinLock(&ChanExt->PdoListLock, &OldIrql);
    OldLevel = KeAcquireInterruptSpinLock(PortData->InterruptObject);

    for (Entry = ChanExt->PdoList.Next; Entry != NULL && !Found; Entry = Entry->Next)
    {
        DevExt = CONTAINING_RECORD(Entry, ATAPORT_DEVICE_EXTENSION, ListEntry);

        if (DevExt->Device.AtaScsiAddress.PathId == PortData->PortNumber &&
            !DevExt->ReportedMissing &&
            !(DevExt->Worker.Flags & DEV_WORKER_FLAG_REMOVED) &&
            (DevExt->Worker.EventsPending & Action))
        {
            Found = DevExt;
        }
    }

    if (!Found)
        AtaPortClearEvent(&PortData->Worker.EventsPending, Action);

    KeReleaseInterruptSpinLock(PortData->InterruptObject, OldLevel);
    KeReleaseSpinLock(&ChanExt->PdoListLock, OldIrql);

    return Found;
}

/* A device that fails again and again is left alone */
static
VOID
AtaPortCountDeviceFailure(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    ULONG TargetId = DevExt->Device.AtaScsiAddress.TargetId;

    if (++DevExt->Worker.ResetRetryCount < DEVICE_RESET_LIMIT)
        return;

    ERR("CH %lu: Too many reset attempts for the device %lu, giving up\n", PortData->PortNumber, TargetId);

    DevExt->Worker.Flags |= DEV_WORKER_FLAG_REMOVED;
    PortData->Worker.BadDeviceBitmap |= 1UL << TargetId;
}

static
VOID
AtaPortCountDevices(
    _In_ PATAPORT_PORT_DATA PortData)
{
    PATAPORT_CHANNEL_EXTENSION ChanExt = CONTAINING_RECORD(PortData, ATAPORT_CHANNEL_EXTENSION, PortData);
    PATAPORT_DEVICE_EXTENSION DevExt;
    ATA_SCSI_ADDRESS Address;

    _InterlockedOr(&PortData->InterruptFlags, PORT_INT_FLAG_IGNORE_LINK_IRQ);
    PortData->Worker.DeviceCount = PortData->EnumerateChannel(PortData->ChannelContext);
    _InterlockedAnd(&PortData->InterruptFlags, ~PORT_INT_FLAG_IGNORE_LINK_IRQ);

    /* The PnP manager gets its answer when the devices can be used again */
    if (AtaPortClearEvent(&PortData->Worker.EventsPending, ACTION_ENUM_PORT))
        PortData->Worker.Flags |= WORKER_FLAG_COMPLETE_PORT_ENUM_EVENT | WORKER_FLAG_PNP_SCAN;

    Address.AsULONG = 0;
    while ((DevExt = AtaFdoFindNextDeviceByPath(ChanExt, &Address, FALSE, NULL)) != NULL)
    {
        if (Address.TargetId >= PortData->Worker.DeviceCount)
            DevExt->Worker.Flags |= DEV_WORKER_FLAG_REMOVED;
    }
}

/* A new device that is bad resets the port each time it is scanned, so the scan itself asks for no other one */
static
VOID
AtaPortFindNewDevices(
    _In_ PATAPORT_PORT_DATA PortData)
{
    PATAPORT_CHANNEL_EXTENSION ChanExt = CONTAINING_RECORD(PortData, ATAPORT_CHANNEL_EXTENSION, PortData);
    ULONG TargetId;

    AtaPortClearEvent(&PortData->Worker.EventsPending, ACTION_FIND_NEW_DEVICES);

    if (PortData->Worker.Flags & WORKER_FLAG_PNP_SCAN)
        return;

    for (TargetId = 0; TargetId < PortData->Worker.DeviceCount; TargetId++)
    {
        if (!AtaFdoFindDeviceByPath(ChanExt, AtaMarshallScsiAddress(PortData->PortNumber, TargetId, 0), NULL))
            PortData->Worker.Flags |= WORKER_FLAG_NEED_RESCAN;
    }
}

static
VOID
AtaPortReset(
    _In_ PATAPORT_PORT_DATA PortData)
{
    /* A link that changes after this reset needs another one, so the event goes first */
    _InterlockedOr(&PortData->InterruptFlags, PORT_INT_FLAG_IGNORE_LINK_IRQ);
    AtaPortClearEvent(&PortData->Worker.EventsPending, ACTION_PORT_RESET);
    PortData->ResetChannel(PortData->ChannelContext);
    _InterlockedAnd(&PortData->InterruptFlags, ~PORT_INT_FLAG_IGNORE_LINK_IRQ);

    AtaPortCountDevices(PortData);
    AtaPortNoteReset(PortData, MAXULONG);

    /* The devices may be back in their slowest mode, and they are identified before the timings are set */
    AtaPortSelectTimings(PortData, TRUE);

    if (++PortData->Worker.ResetRetryCount >= PORT_RESET_LIMIT)
    {
        ERR("CH %lu: Too many port reset attempts, giving up\n", PortData->PortNumber);
        PortData->Worker.BadDeviceBitmap = MAXULONG;
    }
}

static
NTSTATUS
AtaPortScanDevice(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ ATA_PORT_ACTION Action)
{
    PATAPORT_DEVICE_EXTENSION DevExt;
    ATA_DEVICE_STATUS EnumStatus = DEV_STATUS_NO_DEVICE;

    if (Action == ACTION_ENUM_DEVICE_NEW)
    {
        /* This device is not in the list yet */
        DevExt = PortData->Worker.EnumDevExt;
        AtaReqFreezeQueue(DevExt, QUEUE_FLAG_FROZEN_PORT_BUSY);
        PortData->Worker.Flags |= WORKER_FLAG_PNP_SCAN;
    }
    else
    {
        DevExt = AtaPortFindDevice(PortData, Action);
        if (!DevExt)
            return STATUS_SUCCESS;
    }

    if (!(PortData->Worker.BadDeviceBitmap & (1UL << DevExt->Device.AtaScsiAddress.TargetId)))
        EnumStatus = AtaPortIdentifyDevice(PortData, DevExt);

    DevExt->Worker.EnumStatus = EnumStatus;

    if (EnumStatus == DEV_STATUS_FAILED)
    {
        AtaPortCountDeviceFailure(PortData, DevExt);
        return STATUS_ADAPTER_HARDWARE_ERROR;
    }

    if ((EnumStatus != DEV_STATUS_SAME_DEVICE) && !(DevExt->Device.DeviceFlags & DEVICE_UNINITIALIZED))
        DevExt->Worker.Flags |= DEV_WORKER_FLAG_REMOVED;

    /* The event goes last: to identify a device behind a port multiplier resets it, which raises the event again */
    if (AtaPortClearEvent(&DevExt->Worker.EventsPending, Action))
    {
        if (Action == ACTION_ENUM_DEVICE_NEW)
            AtaPortClearEvent(&PortData->Worker.EventsPending, Action);

        KeSetEvent(&DevExt->Worker.EnumerationEvent, IO_NO_INCREMENT, FALSE);
    }

    return STATUS_SUCCESS;
}

static
NTSTATUS
AtaPortServeDevice(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ ATA_PORT_ACTION Action)
{
    PATAPORT_DEVICE_EXTENSION DevExt;
    NTSTATUS Status;

    DevExt = AtaPortFindDevice(PortData, Action);
    if (!DevExt)
        return STATUS_SUCCESS;

    if (Action == ACTION_DEVICE_CONFIG)
        Status = AtaPortDeviceProcessConfig(PortData, DevExt);
    else if (Action == ACTION_DEVICE_ERROR)
        Status = AtaPortDeviceProcessError(PortData, DevExt);
    else
        Status = AtaPortDeviceProcessPowerChange(PortData, DevExt);

    /* The event stays, and the action is repeated after the reset */
    if (Status == STATUS_ADAPTER_HARDWARE_ERROR)
    {
        AtaPortCountDeviceFailure(PortData, DevExt);
        return Status;
    }

    if (AtaPortClearEvent(&DevExt->Worker.EventsPending, Action) && Action == ACTION_DEVICE_CONFIG)
        KeSetEvent(&DevExt->Worker.ConfigureEvent, IO_NO_INCREMENT, FALSE);

    return STATUS_SUCCESS;
}

/* STATE MACHINE **************************************************************/

/* Called with the queue lock and the interrupt lock held */
static
VOID
AtaPortResumeIo(
    _In_ PATAPORT_PORT_DATA PortData)
{
    PATA_DEVICE_REQUEST Request = PortData->Worker.FailedRequest;
    ULONG Slot, Paused = PortData->Worker.PausedSlotsBitmap;

    ASSERT(!(PortData->InterruptFlags & PORT_INT_FLAG_IS_IO_ACTIVE));

    PortData->Worker.FailedRequest = NULL;
    PortData->Worker.PausedSlotsBitmap = 0;
    PortData->QueueFlags &= ~PORT_QUEUE_FLAG_STOPPED;
    _InterlockedOr(&PortData->InterruptFlags, PORT_INT_FLAG_IS_IO_ACTIVE);

    /* The error handling has taken a request that ends with an error out of the paused ones */
    if (Request && !(Paused & (1UL << Request->Slot)))
        AtaReqStartCompletionDpc(Request);

    for (; Paused != 0; Paused &= Paused - 1)
    {
        _BitScanForward(&Slot, Paused);

        Request = PortData->Slots[Slot];
        ASSERT_REQUEST(Request);

        Request->SrbStatus = SRB_STATUS_BUSY;
        Request->InternalState = REQUEST_STATE_REQUEUE;
        AtaReqStartCompletionDpc(Request);
    }
}

/* Returns the most urgent action, or 0 when there is none and the port works again */
static
ULONG
AtaPortNextAction(
    _In_ PATAPORT_PORT_DATA PortData)
{
    ULONG Action;
    KIRQL OldIrql, OldLevel;

    KeAcquireSpinLock(&PortData->QueueLock, &OldIrql);
    OldLevel = KeAcquireInterruptSpinLock(PortData->InterruptObject);

    Action = PortData->Worker.EventsPending;
    Action &= 0 - Action;
    if (!Action)
        AtaPortResumeIo(PortData);

    KeReleaseInterruptSpinLock(PortData->InterruptObject, OldLevel);
    KeReleaseSpinLock(&PortData->QueueLock, OldIrql);

    return Action;
}

static
VOID
AtaPortRunActions(
    _In_ PATAPORT_PORT_DATA PortData)
{
    ULONG Action;
    NTSTATUS Status;

    while ((Action = AtaPortNextAction(PortData)) != 0)
    {
#if DBG
        ASSERT(PortData->Worker.StateLoopCount++ <= STATE_LOOP_LIMIT);
#endif
        Status = STATUS_SUCCESS;

        switch (Action)
        {
            case ACTION_PORT_RESET:
                AtaPortReset(PortData);
                break;

            case ACTION_ENUM_PORT:
                AtaPortCountDevices(PortData);
                break;

            case ACTION_ENUM_DEVICE_NEW:
            case ACTION_ENUM_DEVICE:
                Status = AtaPortScanDevice(PortData, Action);
                break;

            case ACTION_PORT_TIMING:
                /* A device that arrives meanwhile asks again, so the event goes first */
                AtaPortClearEvent(&PortData->Worker.EventsPending, ACTION_PORT_TIMING);
                AtaPortSelectTimings(PortData, FALSE);
                break;

            case ACTION_DEVICE_CONFIG:
            case ACTION_DEVICE_ERROR:
            case ACTION_DEVICE_POWER:
                Status = AtaPortServeDevice(PortData, Action);
                break;

            case ACTION_FIND_NEW_DEVICES:
                AtaPortFindNewDevices(PortData);
                break;

            default:
                ASSERT(FALSE);
                UNREACHABLE;
        }

        if (Status == STATUS_ADAPTER_HARDWARE_ERROR)
            _InterlockedOr(&PortData->Worker.EventsPending, ACTION_PORT_RESET);
    }
}

static
VOID
AtaPortHoldDevices(
    _In_ PATAPORT_PORT_DATA PortData)
{
    PATAPORT_CHANNEL_EXTENSION ChanExt = CONTAINING_RECORD(PortData, ATAPORT_CHANNEL_EXTENSION, PortData);
    PATAPORT_DEVICE_EXTENSION DevExt;
    ATA_SCSI_ADDRESS Address;

    Address.AsULONG = 0;
    while ((DevExt = AtaFdoFindNextDeviceByPath(ChanExt, &Address, FALSE, AtaPortWorkerThread)) != NULL)
    {
        DevExt->Worker.Flags = DEV_WORKER_FLAG_HOLD_REFERENCE;
        DevExt->Worker.ResetRetryCount = 0;

        if (DevExt->Device.QueueFlags & QUEUE_FLAG_FROZEN_REMOVED)
        {
            DevExt->Worker.Flags |= DEV_WORKER_FLAG_REMOVED;
            continue;
        }

        AtaReqFreezeQueue(DevExt, QUEUE_FLAG_FROZEN_PORT_BUSY);

        /* A power down request in the middle of the work is less likely for a busy device */
        if (DevExt->Device.PowerIdleCounter)
            PoSetDeviceBusy(DevExt->Device.PowerIdleCounter);
    }
}

static
VOID
AtaPortDropDevice(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    PATAPORT_CHANNEL_EXTENSION ChanExt = CONTAINING_RECORD(PortData, ATAPORT_CHANNEL_EXTENSION, PortData);
    KIRQL OldIrql;

    KeAcquireSpinLock(&ChanExt->PdoListLock, &OldIrql);
    if (!DevExt->RemovalPending)
        PortData->Worker.Flags |= WORKER_FLAG_NEED_RESCAN;
    DevExt->RemovalPending = TRUE;
    KeReleaseSpinLock(&ChanExt->PdoListLock, OldIrql);

    AtaReqFreezeQueue(DevExt, QUEUE_FLAG_FROZEN_REMOVED);
    AtaReqFlushDeviceQueue(&DevExt->Device);
    AtaDeviceFlushPowerIrpQueue(DevExt);

    DevExt->Worker.EnumStatus = DEV_STATUS_NO_DEVICE;
    KeSetEvent(&DevExt->Worker.ConfigureEvent, IO_NO_INCREMENT, FALSE);
    KeSetEvent(&DevExt->Worker.EnumerationEvent, IO_NO_INCREMENT, FALSE);
}

static
VOID
AtaPortReleaseDevices(
    _In_ PATAPORT_PORT_DATA PortData)
{
    PATAPORT_CHANNEL_EXTENSION ChanExt = CONTAINING_RECORD(PortData, ATAPORT_CHANNEL_EXTENSION, PortData);
    PATAPORT_DEVICE_EXTENSION DevExt;
    ATA_SCSI_ADDRESS Address;

    Address.AsULONG = 0;
    while ((DevExt = AtaFdoFindNextDeviceByPath(ChanExt, &Address, TRUE, NULL)) != NULL)
    {
        if (DevExt->Worker.Flags & DEV_WORKER_FLAG_REMOVED)
            AtaPortDropDevice(PortData, DevExt);
        else
            AtaReqThawQueue(DevExt, QUEUE_FLAG_FROZEN_PORT_BUSY);

        /* A device that came in the meantime has no reference */
        if (DevExt->Worker.Flags & DEV_WORKER_FLAG_HOLD_REFERENCE)
        {
            DevExt->Worker.Flags &= ~DEV_WORKER_FLAG_HOLD_REFERENCE;
            IoReleaseRemoveLock(&DevExt->Common.RemoveLock, AtaPortWorkerThread);
        }
    }

    /* A PnP manager that waits for the scan finds the missing devices by itself */
    if (PortData->Worker.Flags & WORKER_FLAG_COMPLETE_PORT_ENUM_EVENT)
        KeSetEvent(&PortData->Worker.EnumerationEvent, IO_NO_INCREMENT, FALSE);
    else if (PortData->Worker.Flags & WORKER_FLAG_NEED_RESCAN)
        IoInvalidateDeviceRelations(ChanExt->Pdo, BusRelations);
}

static
IO_ALLOCATION_ACTION
NTAPI
AtaPortControllerReady(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp,
    _In_ PVOID MapRegisterBase,
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);
    UNREFERENCED_PARAMETER(MapRegisterBase);

    KeSetEvent(Context, IO_NO_INCREMENT, FALSE);
    return KeepObject;
}

/* The channels of a simplex adapter take turns. A paused command still has the turn of this port */
static
BOOLEAN
AtaPortTakeController(
    _In_ PATAPORT_PORT_DATA PortData)
{
    KEVENT Ready;
    KIRQL OldIrql;

    if (!(PortData->PortFlags & PORT_FLAG_IS_SIMPLEX) || PortData->Worker.PausedSlotsBitmap)
        return FALSE;

    KeInitializeEvent(&Ready, NotificationEvent, FALSE);

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    IoAllocateController(PortData->HwSyncObject, PortData->ChannelObject, AtaPortControllerReady, &Ready);
    KeLowerIrql(OldIrql);

    KeWaitForSingleObject(&Ready, Executive, KernelMode, FALSE, NULL);
    return TRUE;
}

static
VOID
AtaPortHandleEvents(
    _In_ PATAPORT_PORT_DATA PortData)
{
    BOOLEAN HasController;
    KIRQL OldIrql;

    AtaPortHoldDevices(PortData);
    AtaPortStopQueue(PortData);
    HasController = AtaPortTakeController(PortData);

    PortData->Worker.Flags = 0;
    PortData->Worker.BadDeviceBitmap = 0;
    PortData->Worker.ResetRetryCount = 0;
#if DBG
    PortData->Worker.StateLoopCount = 0;
#endif

    AtaPortRunActions(PortData);

    if (HasController)
    {
        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
        IoFreeController(PortData->HwSyncObject);
        KeLowerIrql(OldIrql);
    }

    AtaPortReleaseDevices(PortData);
}

/* THREAD *********************************************************************/

DECLSPEC_NOINLINE_FROM_PAGED
VOID
AtaPortSignalWorkerThread(
    _In_ PATAPORT_PORT_DATA PortData)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&PortData->Worker.Lock, &OldIrql);
    KeSetEvent(&PortData->Worker.ThreadEvent, IO_NO_INCREMENT, FALSE);
    KeReleaseSpinLock(&PortData->Worker.Lock, OldIrql);
}

VOID
NTAPI
AtaPortWorkerSignalDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PATAPORT_PORT_DATA PortData = DeferredContext;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    AtaPortCheckIdle(PortData);
    AtaPortSignalWorkerThread(PortData);
}

/* The signal goes before the thread looks for work, so that nothing which comes later is missed */
static
BOOLEAN
AtaPortTakeSignal(
    _In_ PATAPORT_PORT_DATA PortData)
{
    BOOLEAN HasWork;
    KIRQL OldIrql;

    KeAcquireSpinLock(&PortData->Worker.Lock, &OldIrql);
    KeClearEvent(&PortData->Worker.ThreadEvent);
    KeReleaseSpinLock(&PortData->Worker.Lock, OldIrql);

    OldIrql = KeAcquireInterruptSpinLock(PortData->InterruptObject);
    HasWork = !(PortData->InterruptFlags & PORT_INT_FLAG_IS_IO_ACTIVE);
    KeReleaseInterruptSpinLock(PortData->InterruptObject, OldIrql);

    return HasWork;
}

VOID
NTAPI
AtaPortWorkerThread(
    _In_ PVOID StartContext)
{
    PATAPORT_PORT_DATA PortData = StartContext;
    BOOLEAN HasWork;

    while (TRUE)
    {
        KeWaitForSingleObject(&PortData->Worker.ThreadEvent, Executive, KernelMode, FALSE, NULL);

        HasWork = AtaPortTakeSignal(PortData);
        if (PortData->PortFlags & PORT_FLAG_EXIT_THREAD)
            break;

        if (HasWork)
            AtaPortHandleEvents(PortData);
    }

    PsTerminateSystemThread(STATUS_SUCCESS);
}
