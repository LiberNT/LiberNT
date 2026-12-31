/*
 * PROJECT:     ReactOS USB Port Driver
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Power states of host controllers and root hubs
 * COPYRIGHT:   Copyright 2017 Vadim Galyant <vgal@rambler.ru>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

/* USB 2.0, 7.1.7.6: every device is suspended when the bus has been quiet for 10 ms */
#define USBPORT_SUSPEND_TIME 10

/* In ms, for the devices behind the root hub */
#define USBPORT_RECOVERY_TIME 100

static
VOID
USBPORT_ChangeTimerFlags(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ ULONG Cleared,
    _In_ ULONG Set)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->TimerFlagsSpinLock, &OldIrql);
    FdoExtension->TimerFlags = (FdoExtension->TimerFlags & ~Cleared) | Set;
    KeReleaseSpinLock(&FdoExtension->TimerFlagsSpinLock, OldIrql);
}

static
VOID
USBPORT_HoldPendingTransfers(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ BOOLEAN IsHeld)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->FlushPendingTransferSpinLock, &OldIrql);
    FdoExtension->PendingTransfersStopped = IsHeld;
    KeReleaseSpinLock(&FdoExtension->FlushPendingTransferSpinLock, OldIrql);
}

/* No transfer is on the bus when the miniport is told */
static
VOID
USBPORT_SuspendController(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    /* From here on USBPORT_HandleSubmitURB refuses new requests */
    USBPORT_ChangeTimerFlags(FdoExtension, 0, USBPORT_TMFLAG_RH_SUSPENDED);
    USBPORT_FlushController(FdoDevice);

    if (FdoExtension->Flags & USBPORT_FLAG_HC_SUSPEND)
        return;

    /* Another processor can have started a transfer after the flush */
    USBPORT_HoldPendingTransfers(FdoExtension, TRUE);
    USBPORT_FlushController(FdoDevice);

    USBPORT_SuspendTimer(FdoExtension, USBPORT_TMFLAG_HC_SUSPENDED);

    if (FdoExtension->MiniPortFlags & USBPORT_MPFLAG_INTERRUPTS_ENABLED)
    {
        FdoExtension->MiniPortFlags |= USBPORT_MPFLAG_SUSPENDED;
        USBPORT_Wait(FdoDevice, USBPORT_SUSPEND_TIME);
        FdoExtension->MiniPortInterface->Packet.SuspendController(FdoExtension->MiniPortExt);
    }

    /* The flag holds the transfers back from now on */
    InterlockedOr((PLONG)&FdoExtension->Flags, USBPORT_FLAG_HC_SUSPEND);
    USBPORT_HoldPendingTransfers(FdoExtension, FALSE);
}

/* The controller has lost its state with its power, so it is started as if it were new. Every endpoint is lost */
static
VOID
USBPORT_RestartController(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    PUSBPORT_RESOURCES Resources = &FdoExtension->UsbPortResources;
    MPSTATUS MpStatus;

    /* Nobody calls the miniport while its memory is cleared */
    USBPORT_SuspendTimer(FdoExtension, USBPORT_TMFLAG_HC_SUSPENDED | USBPORT_TMFLAG_HC_RESUME);
    USBPORT_MiniportInterrupts(FdoDevice, FALSE);
    USBPORT_StopIsrDpcRundown(FdoExtension);
    USBPORT_StopAsyncCallbacks(FdoExtension);

    Packet->StopController(FdoExtension->MiniPortExt, TRUE);
    USBPORT_NukeAllEndpoints(FdoDevice);

    RtlZeroMemory(FdoExtension->MiniPortExt, Packet->MiniPortExtensionSize);
    RtlZeroMemory((PVOID)Resources->StartVA, Packet->MiniPortResourcesSize);

    Resources->IsChirpHandled = TRUE;
    MpStatus = Packet->StartController(FdoExtension->MiniPortExt, Resources);
    Resources->IsChirpHandled = FALSE;

    USBPORT_AllowAsyncCallbacks(FdoExtension);

    if (MpStatus == MP_STATUS_SUCCESS)
    {
        USBPORT_StartIsrDpcRundown(FdoExtension);
        USBPORT_MiniportInterrupts(FdoDevice, TRUE);
    }
    else
    {
        /* The PnP manager asks for the state then, and removes the controller */
        FdoExtension->HasFailed = TRUE;
        IoInvalidateDeviceState(FdoExtension->CommonExtension.LowerPdoDevice);
    }

    USBPORT_ChangeTimerFlags(FdoExtension, USBPORT_TMFLAG_HC_SUSPENDED | USBPORT_TMFLAG_HC_RESUME, 0);
}

VOID
USBPORT_ResumeController(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;

    if (!(FdoExtension->Flags & USBPORT_FLAG_HC_SUSPEND))
        return;

    USBPORT_ChangeTimerFlags(FdoExtension, USBPORT_TMFLAG_HC_SUSPENDED | USBPORT_TMFLAG_RH_SUSPENDED, 0);

    /* The miniport was not told of the suspend when its interrupts were off */
    if (FdoExtension->MiniPortFlags & USBPORT_MPFLAG_SUSPENDED)
    {
        FdoExtension->MiniPortFlags &= ~USBPORT_MPFLAG_SUSPENDED;

        if (Packet->ResumeController(FdoExtension->MiniPortExt) != MP_STATUS_SUCCESS)
            USBPORT_RestartController(FdoDevice);

        USBPORT_Wait(FdoDevice, USBPORT_RECOVERY_TIME);
    }

    InterlockedAnd((PLONG)&FdoExtension->Flags, ~USBPORT_FLAG_HC_SUSPEND);
}

/* The status is that of the request */
static
NTSTATUS
USBPORT_SetRootHubState(
    _In_ PDEVICE_OBJECT PdoDevice,
    _In_ PIRP Irp)
{
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension = PdoDevice->DeviceExtension;
    PDEVICE_OBJECT FdoDevice = PdoExtension->FdoDevice;
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    DEVICE_POWER_STATE State = Stack->Parameters.Power.State.DeviceState;

    switch (State)
    {
        case PowerDeviceUnspecified:
            return Irp->IoStatus.Status;

        case PowerDeviceD0:
            /* The root hub is part of the controller and has no power before it */
            if (FdoExtension->CommonExtension.DevicePowerState != PowerDeviceD0)
                return FdoExtension->PowerUpStatus;

            USBPORT_ResumeController(FdoDevice);
            PdoExtension->CommonExtension.DevicePowerState = PowerDeviceD0;
            USBPORT_CompletePdoWaitWake(FdoDevice);
            USBPORT_EndIdleNotification(FdoDevice);
            return STATUS_SUCCESS;

        case PowerDeviceD1:
        case PowerDeviceD2:
        case PowerDeviceD3:
            /* The hibernation file is written through this root hub after the request */
            if (Stack->Parameters.Power.ShutdownType == PowerActionHibernate && FdoExtension->HibernationPathCount != 0)
                return STATUS_SUCCESS;

            USBPORT_ChangeTimerFlags(FdoExtension, 0, USBPORT_TMFLAG_WAKE);
            USBPORT_SuspendController(FdoDevice);
            PdoExtension->CommonExtension.DevicePowerState = State;
            return STATUS_SUCCESS;

        default:
            return STATUS_INVALID_PARAMETER;
    }
}

NTSTATUS
NTAPI
USBPORT_PdoPower(
    _In_ PDEVICE_OBJECT PdoDevice,
    _In_ PIRP Irp)
{
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension = PdoDevice->DeviceExtension;
    PUSBPORT_DEVICE_EXTENSION FdoExtension = PdoExtension->FdoDevice->DeviceExtension;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = Irp->IoStatus.Status;

    switch (Stack->MinorFunction)
    {
        case IRP_MN_WAIT_WAKE:
            Status = USBPORT_PdoWaitWake(PdoDevice, Irp);
            if (Status == STATUS_PENDING)
                return STATUS_PENDING;
            break;

        case IRP_MN_SET_POWER:
            if (Stack->Parameters.Power.Type == DevicePowerState)
            {
                Status = USBPORT_SetRootHubState(PdoDevice, Irp);
            }
            else if (Stack->Parameters.Power.Type == SystemPowerState)
            {
                /* While the system sleeps, the bus driver of the controller reports the wake-up */
                if (Stack->Parameters.Power.State.SystemState == PowerSystemWorking)
                    USBPORT_ChangeTimerFlags(FdoExtension, 0, USBPORT_TMFLAG_WAKE);
                else
                    USBPORT_ChangeTimerFlags(FdoExtension, USBPORT_TMFLAG_WAKE, 0);
                Status = STATUS_SUCCESS;
            }
            break;

        case IRP_MN_QUERY_POWER:
            Status = STATUS_SUCCESS;
            break;

        default:
            break;
    }

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);

    return Status;
}

static IO_WORKITEM_ROUTINE_EX USBPORT_PowerUpWorker;

static
VOID
NTAPI
USBPORT_PowerUpWorker(
    _In_ PVOID IoObject,
    _In_opt_ PVOID Context,
    _In_ PIO_WORKITEM IoWorkItem)
{
    PDEVICE_OBJECT FdoDevice = IoObject;
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PIRP Irp = Context;

    USBPORT_ResumeController(FdoDevice);

    FdoExtension->PowerUpStatus = STATUS_SUCCESS;
    FdoExtension->CommonExtension.DevicePowerState = PowerDeviceD0;

    USBPORT_CompletePdoWaitWake(FdoDevice);
    USBPORT_EndIdleNotification(FdoDevice);

    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    IoFreeWorkItem(IoWorkItem);
}

static IO_COMPLETION_ROUTINE USBPORT_PoweredUp;

/* The bus driver has switched the controller on, or could not. The resume takes a while and needs PASSIVE_LEVEL */
static
NTSTATUS
NTAPI
USBPORT_PoweredUp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    PDEVICE_OBJECT FdoDevice = Context;
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PIO_WORKITEM WorkItem;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (NT_SUCCESS(Irp->IoStatus.Status))
    {
        WorkItem = IoAllocateWorkItem(FdoDevice);
        if (WorkItem)
        {
            IoQueueWorkItemEx(WorkItem, USBPORT_PowerUpWorker, CriticalWorkQueue, Irp);
            return STATUS_MORE_PROCESSING_REQUIRED;
        }

        Irp->IoStatus.Status = STATUS_INSUFFICIENT_RESOURCES;
    }

    FdoExtension->PowerUpStatus = Irp->IoStatus.Status;
    USBPORT_EndPdoWaitWake(FdoDevice, Irp->IoStatus.Status);
    return STATUS_CONTINUE_COMPLETION;
}

NTSTATUS
NTAPI
USBPORT_FdoPower(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PDEVICE_OBJECT LowerDevice = FdoExtension->CommonExtension.LowerDevice;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    POWER_STATE State = Stack->Parameters.Power.State;

    if (Stack->MinorFunction == IRP_MN_WAIT_WAKE)
        return USBPORT_HcWake(FdoDevice, Irp);

    if (Stack->MinorFunction == IRP_MN_QUERY_POWER)
        Irp->IoStatus.Status = STATUS_SUCCESS;

    if (Stack->MinorFunction == IRP_MN_SET_POWER && Stack->Parameters.Power.Type == SystemPowerState)
    {
        /*
         * TODO: request the device state that belongs to the system state, as the power policy owner has to. The
         * controller stays in D0 for the bus driver, and the D0 request of the root hub resumes it.
         */
        if (State.SystemState > PowerSystemWorking && State.SystemState < PowerSystemMaximum &&
            (State.SystemState != PowerSystemHibernate || FdoExtension->HibernationPathCount == 0))
        {
            USBPORT_SuspendController(FdoDevice);
        }

        Irp->IoStatus.Status = STATUS_SUCCESS;
    }

    if (Stack->MinorFunction == IRP_MN_SET_POWER && Stack->Parameters.Power.Type == DevicePowerState)
    {
        if (State.DeviceState == PowerDeviceD0)
        {
            IoMarkIrpPending(Irp);
            IoCopyCurrentIrpStackLocationToNext(Irp);
            IoSetCompletionRoutine(Irp, USBPORT_PoweredUp, FdoDevice, TRUE, TRUE, TRUE);
            PoCallDriver(LowerDevice, Irp);
            return STATUS_PENDING;
        }

        /* TODO: stop the controller when its root hub does not wait for a wake-up */
        if (State.DeviceState > PowerDeviceD0 && State.DeviceState < PowerDeviceMaximum &&
            (Stack->Parameters.Power.ShutdownType != PowerActionHibernate || FdoExtension->HibernationPathCount == 0))
        {
            USBPORT_SuspendController(FdoDevice);
            FdoExtension->CommonExtension.DevicePowerState = State.DeviceState;
        }
    }

    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(LowerDevice, Irp);
}

/* The capabilities of the controller, as far as they do not differ for a device that is part of it */
VOID
NTAPI
USBPORT_AdjustDeviceCapabilities(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PDEVICE_OBJECT PdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension = PdoDevice->DeviceExtension;
    PDEVICE_CAPABILITIES Capabilities = &PdoExtension->Capabilities;
    SYSTEM_POWER_STATE State;

    *Capabilities = FdoExtension->Capabilities;
    Capabilities->Address = 0;
    Capabilities->UniqueID = FALSE;
    Capabilities->Removable = FALSE;

    /* D2 is the suspended bus, the only state besides D0 in which a device can ask for a wake-up */
    Capabilities->DeviceD1 = FALSE;
    Capabilities->DeviceD2 = TRUE;
    Capabilities->WakeFromD0 = TRUE;
    Capabilities->WakeFromD1 = FALSE;
    Capabilities->WakeFromD2 = TRUE;
    Capabilities->WakeFromD3 = FALSE;
    Capabilities->DeviceWake = PowerDeviceD2;
    if (Capabilities->SystemWake == PowerSystemUnspecified)
        Capabilities->SystemWake = PowerSystemWorking;

    /*
     * TODO: D2 for the states from which the controller can wake the system. The hub driver keeps a root hub powered
     * for the hibernation file only when it is told D3
     */
    for (State = PowerSystemSleeping1; State <= PowerSystemHibernate; State++)
        Capabilities->DeviceState[State] = PowerDeviceD3;
}
