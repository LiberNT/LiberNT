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
    _In_ PUSBPORT_COMMON_DEVICE_EXTENSION FdoCommonExtension,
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
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_COMMON_DEVICE_EXTENSION FdoCommonExtension = &FdoExtension->CommonExtension;

    ASSERT(FdoCommonExtension->PnpStateFlags & USBPORT_PNP_STATE_STARTED);
    ASSERT(FdoExtension->RootHubPdo == NULL);

    USBPORT_StopWorkerThread(FdoDevice);
    USBPORT_StopDevice(FdoDevice);
    if (FdoExtension->Flags & USBPORT_FLAG_REGISTERED_FDO)
        USBPORT_RemoveUSBxFdo(FdoDevice);

    FdoCommonExtension->PnpStateFlags &= ~USBPORT_PNP_STATE_STARTED;
    FdoCommonExtension->PnpStateFlags |= USBPORT_PNP_STATE_NOT_INIT | USBPORT_PNP_STATE_STOPPED;

    ASSERT(FdoExtension->TimerFlags == 0);
    ASSERT(!(FdoExtension->MiniPortFlags & USBPORT_MPFLAG_INTERRUPTS_ENABLED));
    ASSERT(!(FdoExtension->Flags & USBPORT_FLAG_REGISTERED_FDO));
}

/* A start can reach a started controller with another resource set (IRP_MN_START_DEVICE documentation) */
NTSTATUS
NTAPI
USBPORT_FdoStartDevice(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PIRP Irp)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_COMMON_DEVICE_EXTENSION FdoCommonExtension = &FdoExtension->CommonExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(IoGetCurrentIrpStackLocation(Irp)->MajorFunction == IRP_MJ_PNP);
    ASSERT(IoGetCurrentIrpStackLocation(Irp)->MinorFunction == IRP_MN_START_DEVICE);

    if (FdoCommonExtension->PnpStateFlags & USBPORT_PNP_STATE_STARTED)
    {
        if (FdoExtension->RootHubPdo != NULL)
        {
            /* FIXME: a controller whose root hub is enumerated does not restart on a new resource set; the start fails and the device is removed */
            DPRINT1("USBPORT_FdoStartDevice: root hub %p is enumerated, refusing the restart\n", FdoExtension->RootHubPdo);
            Irp->IoStatus.Status = STATUS_INVALID_DEVICE_STATE;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return STATUS_INVALID_DEVICE_STATE;
        }

        USBPORT_FdoStopForRestart(FdoDevice);
    }

    ASSERT(!(FdoCommonExtension->PnpStateFlags & USBPORT_PNP_STATE_STARTED));
    ASSERT(!(FdoExtension->TimerFlags & USBPORT_TMFLAG_TIMER_QUEUED));

    Status = USBPORT_FdoStartLower(FdoCommonExtension, Irp);

    if (NT_SUCCESS(Status))
    {
        Status = USBPORT_ParseResources(FdoDevice, Irp, &FdoExtension->UsbPortResources);
        if (NT_SUCCESS(Status))
            Status = USBPORT_StartDevice(FdoDevice, &FdoExtension->UsbPortResources);

        if (!NT_SUCCESS(Status))
            FdoCommonExtension->PnpStateFlags |= USBPORT_PNP_STATE_STOPPED;
    }

    if (NT_SUCCESS(Status))
    {
        FdoCommonExtension->PnpStateFlags &= ~(USBPORT_PNP_STATE_NOT_INIT | USBPORT_PNP_STATE_STOPPED);
        FdoCommonExtension->PnpStateFlags |= USBPORT_PNP_STATE_STARTED;
        FdoCommonExtension->DevicePowerState = PowerDeviceD0;

        if (Packet->MiniPortFlags & USB_MINIPORT_FLAGS_USB2)
            USBPORT_AddUSB2Fdo(FdoDevice);
        else
            USBPORT_AddUSB1Fdo(FdoDevice);
    }

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}
