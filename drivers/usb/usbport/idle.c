/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The request of the hub driver to be told when the root hub can be suspended
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

#define USBPORT_IDLE_TIME (500ULL * 10000)

static
VOID
USBPORT_CompleteIdleIrp(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ PIRP Irp,
    _In_ NTSTATUS Status)
{
    InterlockedDecrement(&FdoExtension->IdleLockCounter);

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static
BOOLEAN
USBPORT_IsRootHubIdle(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension = USBPORT_GetRootHubExtension(FdoExtension);

    return PdoExtension &&
           KeQueryInterruptTime() - FdoExtension->IdleTime >= USBPORT_IDLE_TIME &&
           PdoExtension->CommonExtension.DevicePowerState == PowerDeviceD0 &&
           FdoExtension->CommonExtension.DevicePowerState == PowerDeviceD0;
}

static
VOID
NTAPI
USBPORT_IdleWorker(
    _In_ PVOID IoObject,
    _In_opt_ PVOID Context,
    _In_ PIO_WORKITEM IoWorkItem)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = ((PDEVICE_OBJECT)IoObject)->DeviceExtension;
    PUSB_IDLE_CALLBACK_INFO CallbackInfo;
    PIRP Irp = NULL;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(Context);

    if (USBPORT_IsRootHubIdle(FdoExtension))
        Irp = IoCsqRemoveNextIrp(&FdoExtension->IdleIoCsq, NULL);

    if (Irp)
    {
        /* The client frees this when the request has ended, so the request is off the queue meanwhile */
        CallbackInfo = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.Type3InputBuffer;
        if (CallbackInfo && CallbackInfo->IdleCallback)
            CallbackInfo->IdleCallback(CallbackInfo->IdleContext);

        /*
         * This ends a request that was cancelled meanwhile.
         * FIXME: a root hub that is switched on again during the callback does not end the request
         */
        IoCsqInsertIrp(&FdoExtension->IdleIoCsq, Irp, NULL);
    }

    KeAcquireSpinLock(&FdoExtension->TimerFlagsSpinLock, &OldIrql);
    FdoExtension->TimerFlags &= ~USBPORT_TMFLAG_IDLE_QUEUEITEM_ON;
    KeReleaseSpinLock(&FdoExtension->TimerFlagsSpinLock, OldIrql);

    IoFreeWorkItem(IoWorkItem);
}

/* The work item keeps the device object while the callback is under way */
VOID
USBPORT_QueueIdleNotification(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PIO_WORKITEM WorkItem;

    if (FdoExtension->IdleLockCounter < 0 || (FdoExtension->TimerFlags & USBPORT_TMFLAG_IDLE_QUEUEITEM_ON))
        return;

    WorkItem = IoAllocateWorkItem(FdoDevice);
    if (!WorkItem)
        return;

    KeAcquireSpinLockAtDpcLevel(&FdoExtension->TimerFlagsSpinLock);
    FdoExtension->TimerFlags |= USBPORT_TMFLAG_IDLE_QUEUEITEM_ON;
    KeReleaseSpinLockFromDpcLevel(&FdoExtension->TimerFlagsSpinLock);

    IoQueueWorkItemEx(WorkItem, USBPORT_IdleWorker, CriticalWorkQueue, NULL);
}

NTSTATUS
NTAPI
USBPORT_IdleNotification(
    _In_ PDEVICE_OBJECT PdoDevice,
    _In_ PIRP Irp)
{
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension = PdoDevice->DeviceExtension;
    PUSBPORT_DEVICE_EXTENSION FdoExtension = PdoExtension->FdoDevice->DeviceExtension;

    if (InterlockedIncrement(&FdoExtension->IdleLockCounter) != 0)
    {
        USBPORT_CompleteIdleIrp(FdoExtension, Irp, STATUS_DEVICE_BUSY);
        return STATUS_DEVICE_BUSY;
    }

    FdoExtension->IdleTime = KeQueryInterruptTime();
    IoCsqInsertIrp(&FdoExtension->IdleIoCsq, Irp, NULL);

    return STATUS_PENDING;
}

/* The root hub is in use again */
VOID
USBPORT_EndIdleNotification(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PIRP Irp = IoCsqRemoveNextIrp(&FdoExtension->IdleIoCsq, NULL);

    if (Irp)
        USBPORT_CompleteIdleIrp(FdoExtension, Irp, STATUS_CANCELLED);
}
