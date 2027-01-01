/*
 * PROJECT:     ReactOS ATA Port Driver
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Port state machine core logic
 * COPYRIGHT:   Copyright 2026 Dmitry Borisov <di.sean@protonmail.com>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "atapi.h"
#include "ataqueue.h"
#include "channel.h"
#include "device.h"

#define DEVICE_RESET_LIMIT 4
#define PORT_RESET_LIMIT   10
#define STATE_LOOP_LIMIT   1500

/* The last action, after those of ATA_PORT_ACTION: the link has changed, so there may be a new device */
#define ACTION_FIND_NEW_DEVICES (1 << 8)

/* ATA_WORKER_CONTEXT.Flags: the PnP manager waits for what this run finds */
#define WORKER_FLAG_PNP_SCAN 0x00000004

/* The PnP manager waits for the scan of this device */
#define DEV_WORKER_FLAG_SCANNED 0x00000004

/* The work of the port thread from the first event until none is left */
typedef struct _ATA_PORT_RUN
{
    ULONG DeviceCount;

    /* The devices that are given up, one bit for each target */
    ULONG BadDevices;
    ULONG Resets;
    ULONG Steps;
} ATA_PORT_RUN, *PATA_PORT_RUN;

static DRIVER_CONTROL AtaPortControllerReady;

/* EVENTS *********************************************************************/

static
BOOLEAN
AtaPortClearEvent(
    _Inout_ volatile LONG *EventsPending,
    _In_ ULONG Action)
{
    return (_InterlockedAnd(EventsPending, ~(LONG)Action) & Action) != 0;
}

static
VOID
AtaPortWakeWorker(
    _In_ PATA_WORKER_CONTEXT Worker)
{
    KeInsertQueueDpc(&Worker->Dpc, NULL, NULL);
}

/* Called with the interrupt lock held. The commands keep their slots until AtaPortReturnCommands */
static
VOID
AtaPortTakeCommands(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ BOOLEAN Reset)
{
    PATA_DEVICE_REQUEST Internal = &PortData->Worker.InternalRequest;
    ULONG Started;

    ASSERT(KeGetCurrentIrql() > DISPATCH_LEVEL);

    if ((PortData->ActiveSlotsBitmap & 1) && (PortData->Slots[0] == Internal))
    {
        if (Reset)
            Internal->SrbStatus = SRB_STATUS_BUS_RESET;

        PortData->ActiveSlotsBitmap &= ~1UL;
        AtaReqQueueCompletion(Internal);
    }

    Started = PortData->ActiveSlotsBitmap;
    if (!Started)
        return;

    PortData->ActiveSlotsBitmap &= ~Started;
    PortData->Worker.PausedSlotsBitmap |= Started;

    /* The port thread may be waiting for these commands */
    AtaPortWakeWorker(&PortData->Worker);
}

static
VOID
AtaPortPauseCommands(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ BOOLEAN Reset)
{
    AtaPortTakeCommands(PortData, Reset);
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

    /* A thread that works already sees the event by itself */
    if (_InterlockedAnd(&PortData->InterruptFlags, ~PORT_INT_FLAG_IS_IO_ACTIVE) & PORT_INT_FLAG_IS_IO_ACTIVE)
        AtaPortWakeWorker(&PortData->Worker);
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

/* For the requests of the PnP and power managers. What the hardware reports comes from the interrupt side */
DECLSPEC_NOINLINE_FROM_PAGED
VOID
AtaDeviceQueueEvent(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_opt_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ ATA_PORT_ACTION Action)
{
    KIRQL OldLevel;

    ASSERT(!(Action & (ACTION_PORT_RESET | ACTION_DEVICE_ERROR)));

    OldLevel = KeAcquireInterruptSpinLock(PortData->InterruptObject);
    AtaPortRaiseEvents(PortData, DevExt, Action);
    KeReleaseInterruptSpinLock(PortData->InterruptObject, OldLevel);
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

        /* The initial task file of a device is known only after its start, and the start configures the device */
        Events = ACTION_ENUM_DEVICE;
        if (AtaDevIsStarted(DevExt))
            Events |= ACTION_DEVICE_CONFIG;

        _InterlockedOr(&DevExt->Worker.EventsPending, Events);
    }
}

VOID
__cdecl
AtaPortNotification(
    _In_ PORT_NOTIFICATION_TYPE NotificationType,
    _In_ PVOID Port,
    ...)
{
    PATAPORT_PORT_DATA PortData = Port;
    ULONG Bitmap, Slot;
    va_list Arguments;

    va_start(Arguments, Port);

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
                AtaReqQueueCompletion(PortData->Slots[Slot]);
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
            /* Only the port thread resets a device */
            ASSERT(KeGetCurrentThread() == PortData->Worker.Thread);

            AtaPortNoteReset(PortData, va_arg(Arguments, ULONG));
            break;

        case AtaAsyncNotificationDetected:
            KeInsertQueueDpc(&PortData->Worker.NotificationDpc, UlongToPtr(va_arg(Arguments, ULONG)), NULL);
            break;

        default:
            ERR("CH %lu: Notification %lu is not known\n", PortData->PortNumber, NotificationType);
            break;
    }

    va_end(Arguments);
}

/* Called with the interrupt lock held */
VOID
AtaPortHandleTimeout(
    _In_ PATA_DEVICE_REQUEST Request)
{
    PATAPORT_DEVICE_EXTENSION DevExt = CONTAINING_RECORD(Request->Device, ATAPORT_DEVICE_EXTENSION, Device);
    PATAPORT_PORT_DATA PortData = DevExt->Device.PortData;

    ERR("CH %lu: Command %02x in slot %lu timed out after %lu s, flags %lx, device %u '%s'\n",
        PortData->PortNumber,
        (Request->Flags & REQUEST_FLAG_PACKET_COMMAND) ? Request->Cdb[0] : Request->TaskFile.Command,
        Request->Slot,
        Request->TimeOut,
        Request->Flags,
        DevExt->Device.AtaScsiAddress.TargetId,
        DevExt->FriendlyName);

    /* The drive has not answered, so its registers say nothing about this command */
    Request->Output.Error = IDE_ERROR_COMMAND_ABORTED;
    Request->Output.Status = IDE_STATUS_ERROR;
    Request->SrbStatus = SRB_STATUS_TIMEOUT;

    AtaPortHandleFailure(PortData, Request, TRUE);
}

/* COMMANDS OF THE PORT THREAD ************************************************/

static
VOID
AtaPortWatchCommand(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ BOOLEAN Watch)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&PortData->QueueLock, &OldIrql);
    PortData->ActiveTimersBitmap &= ~1UL;
    PortData->ActiveTimersBitmap |= Watch;
    PortData->TimerCount[0] = 0;
    KeReleaseSpinLock(&PortData->QueueLock, OldIrql);
}

/* The slots belong to the port thread now, and its command takes the first one for a while */
NTSTATUS
AtaPortSendRequest(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    PATA_DEVICE_REQUEST Paused = PortData->Slots[0], Command = &PortData->Worker.InternalRequest;
    PRKEVENT Done = &PortData->Worker.CompletionEvent;
    KIRQL OldIrql;

    ASSERT(PortData->QueueFlags & PORT_QUEUE_FLAG_STOPPED);

    Command->Device = (PATA_IO_CONTEXT_COMMON)&DevExt->Device;
    Command->Flags |= REQUEST_FLAG_INTERNAL;
    PortData->Slots[0] = Command;
    KeClearEvent(Done);

    AtaPortWatchCommand(PortData, TRUE);

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    AtaReqSend(Command);
    KeLowerIrql(OldIrql);
    KeWaitForSingleObject(Done, Executive, KernelMode, FALSE, NULL);

    AtaPortWatchCommand(PortData, FALSE);
    PortData->Slots[0] = Paused;

    if (Command->SrbStatus == SRB_STATUS_SUCCESS)
        return STATUS_SUCCESS;

    /* The channel does not answer before its next reset */
    if (Command->SrbStatus == SRB_STATUS_TIMEOUT || Command->SrbStatus == SRB_STATUS_BUS_RESET)
        return STATUS_ADAPTER_HARDWARE_ERROR;

    return STATUS_IO_DEVICE_ERROR;
}

/* ACTIONS ********************************************************************/

/* Finds a device that waits for the action. When there is none, the action is done for the whole port */
static
PATAPORT_DEVICE_EXTENSION
AtaPortFindDevice(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ ULONG Event)
{
    PATAPORT_CHANNEL_EXTENSION ChanExt = CONTAINING_RECORD(PortData, ATAPORT_CHANNEL_EXTENSION, PortData);
    PATAPORT_DEVICE_EXTENSION DevExt;
    KIRQL OldIrql, OldLevel;

    KeAcquireSpinLock(&ChanExt->PdoListLock, &OldIrql);
    OldLevel = KeAcquireInterruptSpinLock(PortData->InterruptObject);

    FOR_EACH_DEVICE(DevExt, ChanExt)
    {
        if (DevExt->Device.AtaScsiAddress.PathId == PortData->PortNumber &&
            !DevExt->ReportedMissing &&
            !(DevExt->Worker.Flags & DEV_WORKER_FLAG_REMOVED) &&
            (DevExt->Worker.EventsPending & Event))
        {
            break;
        }
    }

    if (!DevExt)
        AtaPortClearEvent(&PortData->Worker.EventsPending, Event);

    KeReleaseInterruptSpinLock(PortData->InterruptObject, OldLevel);
    KeReleaseSpinLock(&ChanExt->PdoListLock, OldIrql);

    return DevExt;
}

/* A device that fails again and again is left alone */
static
VOID
AtaPortCountDeviceFailure(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ PATAPORT_DEVICE_EXTENSION Failing,
    _Inout_ PATA_PORT_RUN Run)
{
    ULONG TargetId = Failing->Device.AtaScsiAddress.TargetId;

    if (++Failing->Worker.ResetRetryCount < DEVICE_RESET_LIMIT)
        return;

    ERR("CH %lu: Too many reset attempts for the device %lu, giving up\n", PortData->PortNumber, TargetId);

    Failing->Worker.Flags |= DEV_WORKER_FLAG_REMOVED;
    Run->BadDevices |= 1UL << TargetId;
}

static
ULONG
AtaPortCountDevices(
    _In_ PATAPORT_PORT_DATA PortData)
{
    PATAPORT_CHANNEL_EXTENSION ChanExt = CONTAINING_RECORD(PortData, ATAPORT_CHANNEL_EXTENSION, PortData);
    PATAPORT_DEVICE_EXTENSION Missing;
    ATA_SCSI_ADDRESS Address;
    ULONG DeviceCount;

    _InterlockedOr(&PortData->InterruptFlags, PORT_INT_FLAG_IGNORE_LINK_IRQ);
    DeviceCount = PortData->EnumerateChannel(PortData->ChannelContext);
    _InterlockedAnd(&PortData->InterruptFlags, ~PORT_INT_FLAG_IGNORE_LINK_IRQ);

    /* The PnP manager gets its answer when the devices can be used again */
    if (AtaPortClearEvent(&PortData->Worker.EventsPending, ACTION_ENUM_PORT))
        PortData->Worker.Flags |= WORKER_FLAG_COMPLETE_PORT_ENUM_EVENT | WORKER_FLAG_PNP_SCAN;

    Address.AsULONG = 0;
    while ((Missing = AtaFdoFindNextDeviceByPath(ChanExt, &Address, FALSE, NULL)) != NULL)
    {
        if (Address.TargetId >= DeviceCount)
            Missing->Worker.Flags |= DEV_WORKER_FLAG_REMOVED;
    }

    return DeviceCount;
}

/* A new device that is bad resets the port each time it is scanned, so the scan itself asks for no other one */
static
VOID
AtaPortFindNewDevices(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ ULONG DeviceCount)
{
    PATAPORT_CHANNEL_EXTENSION ChanExt = CONTAINING_RECORD(PortData, ATAPORT_CHANNEL_EXTENSION, PortData);
    ULONG TargetId;

    AtaPortClearEvent(&PortData->Worker.EventsPending, ACTION_FIND_NEW_DEVICES);

    if (PortData->Worker.Flags & WORKER_FLAG_PNP_SCAN)
        return;

    for (TargetId = 0; TargetId < DeviceCount; TargetId++)
    {
        if (!AtaFdoFindDeviceByPath(ChanExt, AtaMarshallScsiAddress(PortData->PortNumber, TargetId, 0), NULL))
            PortData->Worker.Flags |= WORKER_FLAG_NEED_RESCAN;
    }
}

static
VOID
AtaPortResetChannel(
    _In_ PATAPORT_PORT_DATA PortData)
{
    PVOID Channel = PortData->ChannelContext;

    /* A link that changes after this reset needs another one, so the event goes first */
    _InterlockedOr(&PortData->InterruptFlags, PORT_INT_FLAG_IGNORE_LINK_IRQ);
    AtaPortClearEvent(&PortData->Worker.EventsPending, ACTION_PORT_RESET);
    PortData->ResetChannel(Channel);
    _InterlockedAnd(&PortData->InterruptFlags, ~PORT_INT_FLAG_IGNORE_LINK_IRQ);
}

static
VOID
AtaPortReset(
    _In_ PATAPORT_PORT_DATA PortData,
    _Inout_ PATA_PORT_RUN Run)
{
    AtaPortResetChannel(PortData);
    Run->DeviceCount = AtaPortCountDevices(PortData);
    AtaPortNoteReset(PortData, MAXULONG);

    /* The devices may be back in their slowest mode, and they are identified before the timings are set */
    AtaPortSetTimings(PortData, TRUE);

    if (++Run->Resets < PORT_RESET_LIMIT)
        return;

    ERR("CH %lu: %lu resets did not help, the devices are given up\n", PortData->PortNumber, Run->Resets);
    Run->BadDevices = MAXULONG;
}

/* A new device is not in the list yet, and the PnP manager waits for it alone */
static
PATAPORT_DEVICE_EXTENSION
AtaPortTakeNewDevice(
    _In_ PATAPORT_PORT_DATA PortData)
{
    PATAPORT_DEVICE_EXTENSION DevExt = PortData->Worker.EnumDevExt;

    PortData->Worker.Flags |= WORKER_FLAG_PNP_SCAN;
    AtaReqFreezeQueue(DevExt, QUEUE_FLAG_FROZEN_PORT_BUSY);

    return DevExt;
}

static
NTSTATUS
AtaPortScanDevice(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ ULONG Event,
    _Inout_ PATA_PORT_RUN Run)
{
    BOOLEAN IsNew = Event == ACTION_ENUM_DEVICE_NEW;
    PATAPORT_DEVICE_EXTENSION Scanned = IsNew ? AtaPortTakeNewDevice(PortData) : AtaPortFindDevice(PortData, Event);
    ATA_DEVICE_STATUS EnumStatus;

    if (!Scanned)
        return STATUS_SUCCESS;

    if (Run->BadDevices & (1UL << Scanned->Device.AtaScsiAddress.TargetId))
        EnumStatus = DEV_STATUS_NO_DEVICE;
    else
        EnumStatus = AtaPortIdentifyDevice(PortData, Scanned);

    Scanned->Worker.EnumStatus = EnumStatus;

    if (EnumStatus == DEV_STATUS_FAILED)
    {
        AtaPortCountDeviceFailure(PortData, Scanned, Run);
        return STATUS_ADAPTER_HARDWARE_ERROR;
    }

    if ((EnumStatus != DEV_STATUS_SAME_DEVICE) && !(Scanned->Device.DeviceFlags & DEVICE_UNINITIALIZED))
        Scanned->Worker.Flags |= DEV_WORKER_FLAG_REMOVED;

    /* The event goes last: to identify a device behind a port multiplier resets it, which raises the event again */
    if (!AtaPortClearEvent(&Scanned->Worker.EventsPending, Event))
        return STATUS_SUCCESS;

    if (IsNew)
    {
        AtaPortClearEvent(&PortData->Worker.EventsPending, Event);
        KeSetEvent(&Scanned->Worker.EnumerationEvent, IO_NO_INCREMENT, FALSE);
    }
    else
    {
        /* The PnP manager may remove a known device as soon as it has its answer, so the answer waits for the end */
        Scanned->Worker.Flags |= DEV_WORKER_FLAG_SCANNED;
    }

    return STATUS_SUCCESS;
}

static
NTSTATUS
AtaPortStartAction(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ ULONG Event)
{
    switch (Event)
    {
        case ACTION_DEVICE_CONFIG:
            return AtaPortDeviceProcessConfig(PortData, DevExt);

        case ACTION_DEVICE_ERROR:
            return AtaPortDeviceProcessError(PortData, DevExt);

        default:
            return AtaPowerServe(DevExt);
    }
}

static
NTSTATUS
AtaPortServeDevice(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ ULONG Event,
    _Inout_ PATA_PORT_RUN Run)
{
    PATAPORT_DEVICE_EXTENSION DevExt = AtaPortFindDevice(PortData, Event);
    NTSTATUS Status;

    if (!DevExt)
        return STATUS_SUCCESS;

    /* The next power request may come while this one is completed, so the event goes first */
    if (Event == ACTION_DEVICE_POWER)
        AtaPortClearEvent(&DevExt->Worker.EventsPending, Event);

    Status = AtaPortStartAction(PortData, DevExt, Event);

    /* The action is repeated after the reset */
    if (Status == STATUS_ADAPTER_HARDWARE_ERROR)
    {
        _InterlockedOr(&DevExt->Worker.EventsPending, Event);
        AtaPortCountDeviceFailure(PortData, DevExt, Run);
        return Status;
    }

    if (Event == ACTION_DEVICE_POWER)
        return STATUS_SUCCESS;

    /* A reset that comes before the PnP manager goes on with the start has to configure the device again */
    if (Event == ACTION_DEVICE_CONFIG)
        DevExt->Device.DeviceFlags |= DEVICE_PNP_STARTED;

    if (AtaPortClearEvent(&DevExt->Worker.EventsPending, Event) && Event == ACTION_DEVICE_CONFIG)
        KeSetEvent(&DevExt->Worker.ConfigureEvent, IO_NO_INCREMENT, FALSE);

    return STATUS_SUCCESS;
}

/* STATE MACHINE **************************************************************/

/* Called with the queue lock and the interrupt lock held. The commands go back to the queues of their devices */
static
VOID
AtaPortReturnCommands(
    _In_ PATAPORT_PORT_DATA PortData)
{
    PATA_DEVICE_REQUEST Paused, Failed = PortData->Worker.FailedRequest;
    ULONG Slot, Slots = PortData->Worker.PausedSlotsBitmap;

    ASSERT((PortData->InterruptFlags & PORT_INT_FLAG_IS_IO_ACTIVE) == 0);

    PortData->Worker.FailedRequest = NULL;
    PortData->Worker.PausedSlotsBitmap = 0;
    PortData->QueueFlags &= ~PORT_QUEUE_FLAG_STOPPED;

    /* The error handling has taken a request that ends with an error out of the paused ones */
    if (Failed && !(Slots & (1UL << Failed->Slot)))
        AtaReqQueueCompletion(Failed);

    for (; Slots != 0; Slots &= Slots - 1)
    {
        _BitScanForward(&Slot, Slots);

        Paused = PortData->Slots[Slot];
        ASSERT_REQUEST(Paused);

        AtaReqEnd(Paused, SRB_STATUS_BUSY, REQUEST_STATE_REQUEUE);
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
    {
        AtaPortReturnCommands(PortData);
        _InterlockedOr(&PortData->InterruptFlags, PORT_INT_FLAG_IS_IO_ACTIVE);
    }

    KeReleaseInterruptSpinLock(PortData->InterruptObject, OldLevel);
    KeReleaseSpinLock(&PortData->QueueLock, OldIrql);

    return Action;
}

/* STATUS_ADAPTER_HARDWARE_ERROR: a device needs a reset, and only the whole port can be reset */
static
NTSTATUS
AtaPortDoAction(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ ULONG Event,
    _Inout_ PATA_PORT_RUN Run)
{
    switch (Event)
    {
        case ACTION_PORT_RESET:
            AtaPortReset(PortData, Run);
            return STATUS_SUCCESS;

        case ACTION_ENUM_PORT:
            Run->DeviceCount = AtaPortCountDevices(PortData);
            return STATUS_SUCCESS;

        case ACTION_ENUM_DEVICE_NEW:
        case ACTION_ENUM_DEVICE:
            return AtaPortScanDevice(PortData, Event, Run);

        case ACTION_PORT_TIMING:
            /* A device that arrives meanwhile asks again, so the event goes first */
            AtaPortClearEvent(&PortData->Worker.EventsPending, ACTION_PORT_TIMING);
            AtaPortSetTimings(PortData, FALSE);
            return STATUS_SUCCESS;

        case ACTION_FIND_NEW_DEVICES:
            AtaPortFindNewDevices(PortData, Run->DeviceCount);
            return STATUS_SUCCESS;

        default:
            ASSERT(Event & (ACTION_DEVICE_CONFIG | ACTION_DEVICE_ERROR | ACTION_DEVICE_POWER));
            return AtaPortServeDevice(PortData, Event, Run);
    }
}

static
VOID
AtaPortRunActions(
    _In_ PATAPORT_PORT_DATA PortData)
{
    ATA_PORT_RUN Run = { 0 };
    ULONG Event;

    PortData->Worker.Flags = 0;

    while ((Event = AtaPortNextAction(PortData)) != 0)
    {
        Run.Steps++;
        ASSERT(Run.Steps <= STATE_LOOP_LIMIT);

        if (AtaPortDoAction(PortData, Event, &Run) == STATUS_ADAPTER_HARDWARE_ERROR)
            _InterlockedOr(&PortData->Worker.EventsPending, ACTION_PORT_RESET);
    }

    /* Only a scan that is answered changes the count: the PnP manager may still have to read the one before */
    if (PortData->Worker.Flags & WORKER_FLAG_COMPLETE_PORT_ENUM_EVENT)
        PortData->Worker.DeviceCount = Run.DeviceCount;
}

static
VOID
AtaPortHoldDevices(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ ULONG Flags)
{
    PATAPORT_CHANNEL_EXTENSION ChanExt = CONTAINING_RECORD(PortData, ATAPORT_CHANNEL_EXTENSION, PortData);
    PATAPORT_DEVICE_EXTENSION Held;
    ATA_SCSI_ADDRESS Address;
    PULONG IdleCounter;

    /* A device that is disabled is held as well. It is still there, and it can be started again */
    Address.AsULONG = 0;
    while ((Held = AtaFdoFindNextDeviceByPath(ChanExt, &Address, FALSE, AtaPortWorkerThread)) != NULL)
    {
        Held->Worker.Flags = DEV_WORKER_FLAG_HOLD_REFERENCE | Flags;
        Held->Worker.ResetRetryCount = 0;

        AtaReqFreezeQueue(Held, QUEUE_FLAG_FROZEN_PORT_BUSY);

        /* A power down request in the middle of the work is less likely for a busy device */
        IdleCounter = ReadPointerNoFence((PVOID const volatile *)&Held->Device.PowerIdleCounter);
        if (IdleCounter)
            PoSetDeviceBusy(IdleCounter);
    }
}

/* The device is gone. The PnP manager finds that out by the next scan, and removes the device object */
static
VOID
AtaPortDropDevice(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ PATAPORT_DEVICE_EXTENSION Gone)
{
    PATAPORT_CHANNEL_EXTENSION Channel = Gone->Common.FdoExt;
    BOOLEAN IsKnown;
    KIRQL OldIrql;

    /* A start of the device looks at this under the same lock, before it lets commands in */
    KeAcquireSpinLock(&Channel->PdoListLock, &OldIrql);
    IsKnown = Gone->RemovalPending;
    Gone->RemovalPending = TRUE;
    KeReleaseSpinLock(&Channel->PdoListLock, OldIrql);

    if (!IsKnown)
        PortData->Worker.Flags |= WORKER_FLAG_NEED_RESCAN;

    /* No request gets into a queue after the freeze */
    AtaReqFreezeQueue(Gone, QUEUE_FLAG_FROZEN_REMOVED);
    AtaDevAbortWaiting(&Gone->Device);
    AtaDeviceFlushPowerIrpQueue(Gone);

    Gone->Worker.EnumStatus = DEV_STATUS_NO_DEVICE;
    KeSetEvent(&Gone->Worker.ConfigureEvent, IO_NO_INCREMENT, FALSE);
    KeSetEvent(&Gone->Worker.EnumerationEvent, IO_NO_INCREMENT, FALSE);
}

static
VOID
AtaPortReleaseDevices(
    _In_ PATAPORT_PORT_DATA PortData)
{
    PATAPORT_CHANNEL_EXTENSION Channel = CONTAINING_RECORD(PortData, ATAPORT_CHANNEL_EXTENSION, PortData);
    PATAPORT_DEVICE_EXTENSION Held;
    ATA_SCSI_ADDRESS Address;
    ULONG Results;

    /* A device that came in the meantime, or that was dropped before, has no reference, so each one gets one here */
    Address.AsULONG = 0;
    while ((Held = AtaFdoFindNextDeviceByPath(Channel, &Address, TRUE, AtaPortReleaseDevices)) != NULL)
    {
        ULONG Flags = Held->Worker.Flags;

        Held->Worker.Flags &= ~(DEV_WORKER_FLAG_HOLD_REFERENCE | DEV_WORKER_FLAG_SCANNED);

        if (Flags & DEV_WORKER_FLAG_REMOVED)
            AtaPortDropDevice(PortData, Held);
        else
            AtaDevThaw(&Held->Device, QUEUE_FLAG_FROZEN_PORT_BUSY);

        if (Flags & DEV_WORKER_FLAG_SCANNED)
            KeSetEvent(&Held->Worker.EnumerationEvent, IO_NO_INCREMENT, FALSE);

        if (Flags & DEV_WORKER_FLAG_HOLD_REFERENCE)
            IoReleaseRemoveLock(&Held->Common.RemoveLock, AtaPortWorkerThread);
        IoReleaseRemoveLock(&Held->Common.RemoveLock, AtaPortReleaseDevices);
    }

    /* A PnP manager that waits for the scan finds the missing devices by itself */
    Results = PortData->Worker.Flags;
    if (Results & WORKER_FLAG_COMPLETE_PORT_ENUM_EVENT)
        KeSetEvent(&PortData->Worker.EnumerationEvent, IO_NO_INCREMENT, FALSE);
    else if (Results & WORKER_FLAG_NEED_RESCAN)
        IoInvalidateDeviceRelations(Channel->Pdo, BusRelations);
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
    KIRQL OldLevel;

    if (!(PortData->PortFlags & PORT_FLAG_IS_SIMPLEX) || PortData->Worker.PausedSlotsBitmap)
        return FALSE;

    KeInitializeEvent(&Ready, NotificationEvent, FALSE);

    KeRaiseIrql(DISPATCH_LEVEL, &OldLevel);
    IoAllocateController(PortData->HwSyncObject, PortData->ChannelObject, AtaPortControllerReady, &Ready);
    KeLowerIrql(OldLevel);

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

    AtaPortHoldDevices(PortData, 0);
    AtaPortStopQueue(PortData);
    HasController = AtaPortTakeController(PortData);

    AtaPortRunActions(PortData);

    if (HasController)
    {
        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
        IoFreeController(PortData->HwSyncObject);
        KeLowerIrql(OldIrql);
    }

    AtaPortReleaseDevices(PortData);
}

/* The port goes away, and once the thread has ended nothing answers a command. The port accepts none after this */
static
VOID
AtaPortClose(
    _In_ PATAPORT_PORT_DATA PortData)
{
    BOOLEAN IsAttached = (PortData->PortFlags & PORT_FLAG_CHANNEL_ATTACHED) && PortData->AttachChannel;
    KIRQL OldIrql, OldLevel;

    OldLevel = KeAcquireInterruptSpinLock(PortData->InterruptObject);
    _InterlockedAnd(&PortData->InterruptFlags, ~PORT_INT_FLAG_IS_IO_ACTIVE);
    AtaPortTakeCommands(PortData, TRUE);
    if (IsAttached)
        PortData->AbortChannel(PortData->ChannelContext, TRUE);
    KeReleaseInterruptSpinLock(PortData->InterruptObject, OldLevel);

    AtaPortHoldDevices(PortData, DEV_WORKER_FLAG_REMOVED);
    AtaPortStopQueue(PortData);

    /* The channel may still move data for a paused command, and the memory is given back below */
    if (IsAttached)
    {
        if (PortData->Worker.PausedSlotsBitmap)
            AtaPortResetChannel(PortData);

        PortData->AttachChannel(PortData->ChannelContext, FALSE);
        PortData->AttachChannel = NULL;
    }

    /* The devices go first, so that a slot which becomes free is not used again. Nobody scans this port any more */
    PortData->Worker.Flags = WORKER_FLAG_COMPLETE_PORT_ENUM_EVENT;
    AtaPortReleaseDevices(PortData);

    KeAcquireSpinLock(&PortData->QueueLock, &OldIrql);
    OldLevel = KeAcquireInterruptSpinLock(PortData->InterruptObject);
    AtaPortReturnCommands(PortData);
    KeReleaseInterruptSpinLock(PortData->InterruptObject, OldLevel);
    KeReleaseSpinLock(&PortData->QueueLock, OldIrql);

    /* The devices and the port may be deleted as soon as the thread has ended */
    KeFlushQueuedDpcs();
}

/* THREAD *********************************************************************/

DECLSPEC_NOINLINE_FROM_PAGED
static
VOID
AtaPortChangeSignal(
    _Inout_ PATA_WORKER_CONTEXT Worker,
    _In_ BOOLEAN Signal)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&Worker->Lock, &OldIrql);
    if (Signal)
        KeSetEvent(&Worker->ThreadEvent, IO_NO_INCREMENT, FALSE);
    else
        KeClearEvent(&Worker->ThreadEvent);
    KeReleaseSpinLock(&Worker->Lock, OldIrql);
}

VOID
AtaPortSignalWorkerThread(
    _In_ PATAPORT_PORT_DATA PortData)
{
    AtaPortChangeSignal(&PortData->Worker, TRUE);
}

/* Queued by the interrupt side, which may not signal an event itself */
_Use_decl_annotations_
VOID
NTAPI
AtaPortWorkerSignalDpc(
    PKDPC Dpc,
    PVOID Context,
    PVOID Unused1,
    PVOID Unused2)
{
    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(Unused1);
    UNREFERENCED_PARAMETER(Unused2);
    ASSERT(Context != NULL);

    AtaPortCheckIdle(Context);
    AtaPortSignalWorkerThread(Context);
}

/* The signal goes before the thread looks for work, so that nothing which comes later is missed */
static
BOOLEAN
AtaPortTakeSignal(
    _In_ PATAPORT_PORT_DATA PortData)
{
    BOOLEAN HasWork;
    KIRQL OldLevel;

    AtaPortChangeSignal(&PortData->Worker, FALSE);

    OldLevel = KeAcquireInterruptSpinLock(PortData->InterruptObject);
    HasWork = !(PortData->InterruptFlags & PORT_INT_FLAG_IS_IO_ACTIVE);
    KeReleaseInterruptSpinLock(PortData->InterruptObject, OldLevel);

    return HasWork;
}

VOID
NTAPI
AtaPortWorkerThread(
    _In_ PVOID Port)
{
    PATAPORT_PORT_DATA PortData = Port;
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

    AtaPortClose(PortData);
    PsTerminateSystemThread(STATUS_SUCCESS);
}
