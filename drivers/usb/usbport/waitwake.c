/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The requests of the root hub and of the controller that end when a device wakes up the bus
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

/* Whoever takes the cancel routine off the request completes it */
VOID
USBPORT_EndPdoWaitWake(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ NTSTATUS Status)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension = USBPORT_GetRootHubExtension(FdoExtension);
    BOOLEAN IsSystemWake = FALSE;
    PIRP Irp = NULL;
    KIRQL OldIrql;

    if (!PdoExtension)
        return;

    KeAcquireSpinLock(&FdoExtension->PowerWakeSpinLock, &OldIrql);

    if (PdoExtension->WakeIrp && IoSetCancelRoutine(PdoExtension->WakeIrp, NULL))
    {
        Irp = PdoExtension->WakeIrp;
        PdoExtension->WakeIrp = NULL;
        IsSystemWake = FdoExtension->IsSystemWake;
        FdoExtension->IsSystemWake = FALSE;
    }

    KeReleaseSpinLock(&FdoExtension->PowerWakeSpinLock, OldIrql);

    if (!Irp)
        return;

    if (IsSystemWake && NT_SUCCESS(Status))
        PoSetSystemWake(Irp);

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

VOID
NTAPI
USBPORT_CompletePdoWaitWake(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    USBPORT_EndPdoWaitWake(FdoDevice, STATUS_SUCCESS);
}

VOID
NTAPI
USBPORT_HcWakeDpc(
    _In_ PRKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    USBPORT_CompletePdoWaitWake(DeferredContext);
}

/* The miniport reports the wake-up with its lock held, so the request is completed later */
VOID
NTAPI
USBPORT_HcQueueWakeDpc(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    KeInsertQueueDpc(&FdoExtension->HcWakeDpc, NULL, NULL);
}

static DRIVER_CANCEL USBPORT_CancelPdoWaitWake;

static
VOID
NTAPI
USBPORT_CancelPdoWaitWake(
    _In_ PDEVICE_OBJECT PdoDevice,
    _In_ PIRP Irp)
{
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension = PdoDevice->DeviceExtension;
    PUSBPORT_DEVICE_EXTENSION FdoExtension = PdoExtension->FdoDevice->DeviceExtension;
    KIRQL OldIrql;

    IoReleaseCancelSpinLock(Irp->CancelIrql);

    KeAcquireSpinLock(&FdoExtension->PowerWakeSpinLock, &OldIrql);
    ASSERT(PdoExtension->WakeIrp == Irp);
    PdoExtension->WakeIrp = NULL;
    KeReleaseSpinLock(&FdoExtension->PowerWakeSpinLock, OldIrql);

    Irp->IoStatus.Status = STATUS_CANCELLED;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static REQUEST_POWER_COMPLETE USBPORT_HcWakeComplete;

static
VOID
NTAPI
USBPORT_HcWakeComplete(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ UCHAR MinorFunction,
    _In_ POWER_STATE PowerState,
    _In_opt_ PVOID Context,
    _In_ PIO_STATUS_BLOCK IoStatus)
{
    PDEVICE_OBJECT FdoDevice = Context;
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(MinorFunction);
    UNREFERENCED_PARAMETER(PowerState);

    if (InterlockedExchange(&FdoExtension->HcWakeState, USBPORT_HC_WAKE_IDLE) == USBPORT_HC_WAKE_CANCELLING)
    {
        KeSetEvent(&FdoExtension->HcWakeDone, IO_NO_INCREMENT, FALSE);
        return;
    }

    USBPORT_EndPdoWaitWake(FdoDevice, IoStatus->Status);
}

static
VOID
USBPORT_ArmHcWake(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    POWER_STATE PowerState;
    IO_STATUS_BLOCK IoStatus;

    if (FdoExtension->Capabilities.SystemWake <= PowerSystemWorking ||
        FdoExtension->Capabilities.DeviceWake == PowerDeviceUnspecified ||
        InterlockedCompareExchange(&FdoExtension->HcWakeState, USBPORT_HC_WAKE_ARMED, USBPORT_HC_WAKE_IDLE) !=
        USBPORT_HC_WAKE_IDLE)
    {
        return;
    }

    FdoExtension->IsSystemWake = FALSE;
    PowerState.SystemState = FdoExtension->Capabilities.SystemWake;
    IoStatus.Information = 0;
    IoStatus.Status = PoRequestPowerIrp(FdoExtension->CommonExtension.LowerPdoDevice,
                                        IRP_MN_WAIT_WAKE,
                                        PowerState,
                                        USBPORT_HcWakeComplete,
                                        FdoDevice,
                                        &FdoExtension->HcWakeIrp);

    /* Nobody else calls it for a request that was not sent */
    if (!NT_SUCCESS(IoStatus.Status))
    {
        USBPORT_HcWakeComplete(FdoExtension->CommonExtension.LowerPdoDevice,
                               IRP_MN_WAIT_WAKE,
                               PowerState,
                               FdoDevice,
                               &IoStatus);
    }
}

VOID
NTAPI
USBPORT_DisarmHcWake(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    volatile LONG *State = &FdoExtension->HcWakeState;
    LONG WakeState;

    KeClearEvent(&FdoExtension->HcWakeDone);
    do
    {
        /* The request is not here yet, and is turned back when it comes, or it has ended already */
        WakeState = InterlockedCompareExchange(State, USBPORT_HC_WAKE_CANCELLING, USBPORT_HC_WAKE_ARMED);
        if (WakeState != USBPORT_HC_WAKE_SENT)
            break;
    } while (InterlockedCompareExchange(State, USBPORT_HC_WAKE_STOPPING, WakeState) != WakeState);

    if (WakeState == USBPORT_HC_WAKE_SENT)
    {
        IoCancelIrp(FdoExtension->HcWakeIrp);
        if (InterlockedExchange(State, USBPORT_HC_WAKE_CANCELLING) == USBPORT_HC_WAKE_HELD)
            IoCompleteRequest(FdoExtension->HcWakeIrp, IO_NO_INCREMENT);
    }

    if (WakeState == USBPORT_HC_WAKE_SENT || WakeState == USBPORT_HC_WAKE_ARMED)
        KeWaitForSingleObject(&FdoExtension->HcWakeDone, Executive, KernelMode, FALSE, NULL);
}

static IO_COMPLETION_ROUTINE USBPORT_HcWakeEnded;

static
NTSTATUS
NTAPI
USBPORT_HcWakeEnded(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = Context;
    volatile LONG *State = &FdoExtension->HcWakeState;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (NT_SUCCESS(Irp->IoStatus.Status))
        FdoExtension->IsSystemWake = PoGetSystemWake(Irp);

    /* A cancelled request that ends now is kept until IoCancelIrp has returned */
    if (InterlockedCompareExchange(State, USBPORT_HC_WAKE_ARMED, USBPORT_HC_WAKE_SENT) == USBPORT_HC_WAKE_STOPPING &&
        InterlockedCompareExchange(State, USBPORT_HC_WAKE_HELD, USBPORT_HC_WAKE_STOPPING) == USBPORT_HC_WAKE_STOPPING)
    {
        return STATUS_MORE_PROCESSING_REQUIRED;
    }

    return STATUS_CONTINUE_COMPLETION;
}

/* The request of USBPORT_ArmHcWake on its way to the bus driver, or the one of somebody else */
NTSTATUS
USBPORT_HcWake(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    LONG WakeState = USBPORT_HC_WAKE_IDLE;

    if (Irp == FdoExtension->HcWakeIrp)
    {
        WakeState = InterlockedCompareExchange(&FdoExtension->HcWakeState,
                                               USBPORT_HC_WAKE_SENT,
                                               USBPORT_HC_WAKE_ARMED);
    }

    if (WakeState == USBPORT_HC_WAKE_CANCELLING)
    {
        Irp->IoStatus.Status = STATUS_CANCELLED;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_CANCELLED;
    }

    IoCopyCurrentIrpStackLocationToNext(Irp);
    if (WakeState != USBPORT_HC_WAKE_ARMED)
        return PoCallDriver(FdoExtension->CommonExtension.LowerDevice, Irp);

    IoMarkIrpPending(Irp);
    IoSetCompletionRoutine(Irp, USBPORT_HcWakeEnded, FdoExtension, TRUE, TRUE, TRUE);
    PoCallDriver(FdoExtension->CommonExtension.LowerDevice, Irp);
    return STATUS_PENDING;
}

/* Only a request that is answered with STATUS_PENDING is kept, the caller completes any other */
NTSTATUS
USBPORT_PdoWaitWake(
    _In_ PDEVICE_OBJECT PdoDevice,
    _In_ PIRP Irp)
{
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension = PdoDevice->DeviceExtension;
    PUSBPORT_DEVICE_EXTENSION FdoExtension = PdoExtension->FdoDevice->DeviceExtension;
    NTSTATUS Status = STATUS_PENDING;
    KIRQL OldIrql;

    if (!(FdoExtension->Flags & USBPORT_FLAG_HC_STARTED))
        return STATUS_NOT_SUPPORTED;

    KeAcquireSpinLock(&FdoExtension->PowerWakeSpinLock, &OldIrql);

    if (PdoExtension->WakeIrp)
    {
        Status = STATUS_DEVICE_BUSY;
    }
    else
    {
        IoSetCancelRoutine(Irp, USBPORT_CancelPdoWaitWake);

        /* When IoCancelIrp has taken the routine already, it waits for the lock and completes the request */
        if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL))
            Status = STATUS_CANCELLED;
    }

    if (Status == STATUS_PENDING)
    {
        IoMarkIrpPending(Irp);
        PdoExtension->WakeIrp = Irp;
    }

    KeReleaseSpinLock(&FdoExtension->PowerWakeSpinLock, OldIrql);

    if (Status == STATUS_PENDING)
        USBPORT_ArmHcWake(PdoExtension->FdoDevice);

    return Status;
}
