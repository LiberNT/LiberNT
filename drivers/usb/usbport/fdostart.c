/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Host controller start and in-place restart
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"
#include "fdostart.h"

#define NDEBUG
#include <debug.h>

static
NTSTATUS
NTAPI
USBPORT_FdoStartLowerCompletion(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);

    KeSetEvent((PKEVENT)Context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
NTSTATUS
USBPORT_FdoStartLower(
    _In_ PUSBPORT_PNP_OBJECT FdoCommonExtension,
    _Inout_ PIRP Irp)
{
    KEVENT Event;
    NTSTATUS Status;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, USBPORT_FdoStartLowerCompletion, &Event, TRUE, TRUE, TRUE);

    Status = IoCallDriver(FdoCommonExtension->LowerDevice, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = Irp->IoStatus.Status;
    }

    return Status;
}

/* The controller lets go of the resources it runs on, as for IRP_MN_STOP_DEVICE */
static
VOID
USBPORT_FdoStopForRestart(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_CONTROLLER FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_PNP_OBJECT FdoCommonExtension = &FdoExtension->CommonExtension;

    ASSERT(FdoCommonExtension->PnpStateFlags & USBPORT_PNP_STARTED);
    ASSERT(FdoExtension->RootHubPdo == NULL);

    USBPORT_StopWorkerThread(FdoDevice);
    USBPORT_StopDevice(FdoDevice);
    if (FdoExtension->Flags & USBPORT_HC_LISTED)
        USBPORT_RemoveUSBxFdo(FdoDevice);

    FdoCommonExtension->PnpStateFlags &= ~USBPORT_PNP_STARTED;
    FdoCommonExtension->PnpStateFlags |= USBPORT_PNP_NEW | USBPORT_PNP_STOPPED;

    ASSERT(FdoExtension->TimerFlags == 0);
    ASSERT(!(FdoExtension->MiniPortFlags & USBPORT_MPFLAG_INTERRUPTS_ENABLED));
    ASSERT(!(FdoExtension->Flags & USBPORT_HC_LISTED));
}

static
NTSTATUS
USBPORT_FdoEndStart(
    _Inout_ PIRP Irp,
    _In_ NTSTATUS Outcome)
{
    Irp->IoStatus.Status = Outcome;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Outcome;
}

/* A start can reach a started controller with another resource set (IRP_MN_START_DEVICE documentation) */
NTSTATUS
NTAPI
USBPORT_FdoStartDevice(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PIRP Irp)
{
    PUSBPORT_CONTROLLER FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_PNP_OBJECT FdoCommonExtension = &FdoExtension->CommonExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(IoGetCurrentIrpStackLocation(Irp)->MajorFunction == IRP_MJ_PNP);
    ASSERT(IoGetCurrentIrpStackLocation(Irp)->MinorFunction == IRP_MN_START_DEVICE);

    if (FdoCommonExtension->PnpStateFlags & USBPORT_PNP_STARTED)
    {
        if (FdoExtension->RootHubPdo != NULL)
        {
            /* FIXME: a controller whose root hub is enumerated does not restart on a new resource set; the start fails and the device is removed */
            DPRINT1("USBPORT_FdoStartDevice: root hub %p is enumerated, refusing the restart\n", FdoExtension->RootHubPdo);
            return USBPORT_FdoEndStart(Irp, STATUS_INVALID_DEVICE_STATE);
        }

        USBPORT_FdoStopForRestart(FdoDevice);
    }

    ASSERT(!(FdoCommonExtension->PnpStateFlags & USBPORT_PNP_STARTED));
    ASSERT(!(FdoExtension->TimerFlags & USBPORT_TIMER_RUNS));

    Status = USBPORT_FdoStartLower(FdoCommonExtension, Irp);

    if (NT_SUCCESS(Status))
    {
        Status = USBPORT_ParseResources(FdoDevice, Irp, &FdoExtension->HcResources);
        if (NT_SUCCESS(Status))
            Status = USBPORT_StartDevice(FdoDevice, &FdoExtension->HcResources);

        if (!NT_SUCCESS(Status))
            FdoCommonExtension->PnpStateFlags |= USBPORT_PNP_STOPPED;
    }

    if (NT_SUCCESS(Status))
    {
        ULONG StateFlags = FdoCommonExtension->PnpStateFlags | USBPORT_PNP_STARTED;

        FdoCommonExtension->DevicePowerState = PowerDeviceD0;
        FdoCommonExtension->PnpStateFlags = StateFlags & ~(USBPORT_PNP_STOPPED | USBPORT_PNP_NEW);

        /* A USB 2 controller is paired with the USB 1 controllers that serve its ports */
        ((Packet->MiniPortFlags & USB_MINIPORT_FLAGS_USB2) ? USBPORT_AddUSB2Fdo : USBPORT_AddUSB1Fdo)(FdoDevice);
    }

    return USBPORT_FdoEndStart(Irp, Status);
}
