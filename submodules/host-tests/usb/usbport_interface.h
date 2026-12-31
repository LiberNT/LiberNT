/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Asks the root hub for the interfaces that a hub driver uses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "drivers/usb/usbport/iface.c"
#include "drivers/usb/usbport/portattr.c"

/* Interface is as large as the caller says, what is behind the version that is asked for has to stay */
static NTSTATUS QueryInterface(PDEVICE_OBJECT Pdo, const GUID *Type, USHORT Version, PVOID Interface, USHORT Size)
{
    struct
    {
        IRP Irp;
        IO_STACK_LOCATION Stack;
    } Request;

    memset(&Request, 0, sizeof(Request));
    Request.Irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    Request.Irp.Tail.Overlay.CurrentStackLocation = &Request.Stack;
    Request.Stack.Parameters.QueryInterface.InterfaceType = Type;
    Request.Stack.Parameters.QueryInterface.Version = Version;
    Request.Stack.Parameters.QueryInterface.Size = Size;
    Request.Stack.Parameters.QueryInterface.Interface = Interface;
    return USBPORT_PdoQueryInterface(((PUSBPORT_RHDEVICE_EXTENSION)Pdo->DeviceExtension)->FdoDevice, Pdo, &Request.Irp);
}

static USB_BUS_INTERFACE_HUB_V5 QueryHubInterface(PDEVICE_OBJECT Pdo)
{
    USB_BUS_INTERFACE_HUB_V5 Hub;

    memset(&Hub, 0, sizeof(Hub));
    if (QueryInterface(Pdo, &USB_BUS_INTERFACE_HUB_GUID, USB_BUSIF_HUB_VERSION_5, &Hub, sizeof(Hub)) != STATUS_SUCCESS)
        HostFail("the root hub has no interface for hub drivers");
    return Hub;
}
