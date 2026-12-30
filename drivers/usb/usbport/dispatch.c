/*
 * PROJECT:     LiberNT USB port driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Entry point for the requests to host controllers and root hubs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

#define NDEBUG
#include <debug.h>

static NTSTATUS
USBPORT_CompleteRequest(PIRP Irp, NTSTATUS Status)
{
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

NTSTATUS NTAPI
USBPORT_Dispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PUSBPORT_COMMON_DEVICE_EXTENSION Extension = DeviceObject->DeviceExtension;
    UCHAR Major = IoGetCurrentIrpStackLocation(Irp)->MajorFunction;
    BOOLEAN RootHub = Extension->IsPDO;

    ASSERT(Extension->SelfDevice == DeviceObject);

    /* A device that is gone still has to be removed and its handles closed */
    if (Major == IRP_MJ_PNP)
        return RootHub ? USBPORT_PdoPnP(DeviceObject, Irp) : USBPORT_FdoPnP(DeviceObject, Irp);
    if (Major == IRP_MJ_CLOSE)
        return USBPORT_CompleteRequest(Irp, STATUS_SUCCESS);
    if (Extension->PnpStateFlags & USBPORT_PNP_STATE_FAILED)
    {
        DPRINT1("USBPORT: %p is gone, request %x refused\n", DeviceObject, Major);
        return USBPORT_CompleteRequest(Irp, STATUS_DEVICE_NOT_CONNECTED);
    }

    switch (Major)
    {
        case IRP_MJ_CREATE:
            return USBPORT_CompleteRequest(Irp, STATUS_SUCCESS);

        case IRP_MJ_DEVICE_CONTROL:
            return RootHub ? USBPORT_PdoDeviceControl(DeviceObject, Irp) : USBPORT_FdoDeviceControl(DeviceObject, Irp);

        case IRP_MJ_INTERNAL_DEVICE_CONTROL:
            return RootHub ? USBPORT_PdoInternalDeviceControl(DeviceObject, Irp) : USBPORT_FdoInternalDeviceControl(DeviceObject, Irp);

        case IRP_MJ_POWER:
            return RootHub ? USBPORT_PdoPower(DeviceObject, Irp) : USBPORT_FdoPower(DeviceObject, Irp);

        case IRP_MJ_SYSTEM_CONTROL:
            if (RootHub)
                return USBPORT_CompleteRequest(Irp, Irp->IoStatus.Status);
            IoSkipCurrentIrpStackLocation(Irp);
            return IoCallDriver(Extension->LowerDevice, Irp);

        default:
            return USBPORT_CompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST);
    }
}
