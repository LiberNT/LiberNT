/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Follow a USB controller and its root hub through surprise removal and final removal
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbport/usbport.h"
#include "drivers/usb/usbport/async.c"
#include "drivers/usb/usbport/miniport.c"
#include "drivers/usb/usbport/services.c"
#include "drivers/usb/usbport/buffer.c"
#include "drivers/usb/usbport/bounce.c"
#include "drivers/usb/usbport/transfer.c"
#include "drivers/usb/usbport/map.c"
#include "drivers/usb/usbport/timer.c"
#include "drivers/usb/usbport/ttclear.c"
#include "drivers/usb/usbport/idle.c"
#include "drivers/usb/usbport/companion.c"
#include "drivers/usb/usbport/interrupt.c"
#include "drivers/usb/usbport/worker.c"
#include "drivers/usb/usbport/dispatch.c"
#include "usbport_endpoint.h"
#include "usbport_pnp.h"
#include <hostrt.h>

static USBPORT_DEVICE_EXTENSION Controller;
static USBPORT_RHDEVICE_EXTENSION Hub;
static DEVICE_OBJECT Fdo, Root, Lower;
static ULONG Surprises, Removes, DeletedControllers, DeletedHubs;

BOOLEAN NTAPI USBPORT_ValidateDeviceHandle(PDEVICE_OBJECT Device, PUSBPORT_DEVICE_HANDLE Handle)
{
    HOST_CHECK(Device == &Fdo);
    HOST_CHECK(Handle == &Hub.DeviceHandle);
    return FALSE;
}

VOID NTAPI USBPORT_SignalTransportChange(PUSBPORT_DEVICE_EXTENSION Extension, ULONG Flags)
{
    HOST_CHECK(Extension == &Controller);
}

VOID NTAPI USBPORT_InvalidateTimeSyncGeneration(PUSBPORT_DEVICE_EXTENSION Extension)
{
    HOST_CHECK(Extension == &Controller);
}

VOID NTAPI USBPORT_DisarmHcWake(PDEVICE_OBJECT Device)
{
    HOST_CHECK(Device == &Fdo);
}

VOID USBPORT_EndPdoWaitWake(PDEVICE_OBJECT Device, NTSTATUS Status)
{
    HOST_CHECK(Device == &Fdo);
}

VOID USBPORT_ResumeController(PDEVICE_OBJECT Device)
{
    HOST_CHECK(Device == &Fdo);
}

VOID USBPORT_FreeRootHubDescriptors(PUSBPORT_RHDEVICE_EXTENSION Extension)
{
    HOST_CHECK(Extension == &Hub);
}

VOID USBPORT_FreeDumpContext(PUSBPORT_DUMP_CONTEXT Context)
{
    HOST_CHECK(!Context);
}

VOID NTAPI IoDeleteDevice(PDEVICE_OBJECT Device)
{
    HOST_CHECK(!Lower.AttachedDevice);
    HOST_CHECK(Removes == 1);
    if (Device == &Fdo)
        DeletedControllers++;
    else if (Device == &Root)
        DeletedHubs++;
    else
        HOST_CHECK(FALSE);
}

static NTSTATUS NTAPI BusPnp(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    HOST_CHECK(Device == &Lower);
    HOST_CHECK(Lower.AttachedDevice == &Fdo);
    if (Stack->MinorFunction == IRP_MN_SURPRISE_REMOVAL)
        Surprises++;
    else if (Stack->MinorFunction == IRP_MN_REMOVE_DEVICE)
        Removes++;
    else
        HOST_CHECK(FALSE);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static VOID Send(PDEVICE_OBJECT Device, UCHAR Major, UCHAR Minor, NTSTATUS Expected)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Before = HostCompletedIrps;
    NTSTATUS Status;

    Stack->MajorFunction = Major;
    Stack->MinorFunction = Minor;
    Stack->DeviceObject = Device;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Status = USBPORT_Dispatch(Device, Irp);
    HOST_CHECK_MSG(Status == Expected, "%s %02x/%02x returned %08x", Device == &Root ? "root" : "controller", Major, Minor, (unsigned)Status);
    HOST_CHECK(Irp->IoStatus.Status == Expected);
    HOST_CHECK(HostCompletedIrps == Before + 1);
    free(Irp);
}

int main(void)
{
    static DRIVER_OBJECT Bus;
    static USBPORT_MINIPORT_INTERFACE Interface;

    Bus.MajorFunction[IRP_MJ_PNP] = BusPnp;
    Lower.DriverObject = &Bus;
    Lower.AttachedDevice = &Fdo;
    Fdo.DeviceExtension = &Controller;
    Controller.CommonExtension.SelfDevice = &Fdo;
    Controller.CommonExtension.LowerDevice = &Lower;
    Controller.CommonExtension.LowerPdoDevice = &Lower;
    Controller.CommonExtension.PnpStateFlags = USBPORT_PNP_STATE_STARTED;
    Controller.MiniPortInterface = &Interface;
    Controller.RootHubPdo = &Root;
    Controller.RootHubPdoExtension = &Hub;
    USBPORT_InitializeAsyncCallbacks(&Controller);
    InitializeListHead(&Controller.Aux.TransportRegistrationList);
    InitializeListHead(&Controller.Aux.TimeSyncTrackingList);
    KeInitializeEvent(&Controller.IsrDpcRundownEvent, NotificationEvent, FALSE);
    Root.DeviceExtension = &Hub;
    Hub.CommonExtension.IsPDO = TRUE;
    Hub.CommonExtension.SelfDevice = &Root;
    Hub.CommonExtension.PnpStateFlags = USBPORT_PNP_STATE_STARTED;
    Hub.FdoDevice = &Fdo;

    Send(&Root, IRP_MJ_PNP, IRP_MN_SURPRISE_REMOVAL, STATUS_SUCCESS);
    Send(&Fdo, IRP_MJ_PNP, IRP_MN_SURPRISE_REMOVAL, STATUS_SUCCESS);
    HOST_CHECK(Surprises == 1);
    HOST_CHECK(DeletedControllers == 0 && DeletedHubs == 0);
    HOST_CHECK(Lower.AttachedDevice == &Fdo);
    Send(&Root, IRP_MJ_INTERNAL_DEVICE_CONTROL, 0, STATUS_DEVICE_NOT_CONNECTED);
    Send(&Fdo, IRP_MJ_DEVICE_CONTROL, 0, STATUS_DEVICE_NOT_CONNECTED);
    Send(&Fdo, IRP_MJ_CREATE, 0, STATUS_DEVICE_NOT_CONNECTED);
    Send(&Fdo, IRP_MJ_CLOSE, 0, STATUS_SUCCESS);
    Send(&Root, IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE, STATUS_SUCCESS);
    Send(&Fdo, IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE, STATUS_SUCCESS);
    HOST_CHECK(Removes == 1);
    HOST_CHECK(!Lower.AttachedDevice);
    HOST_CHECK(DeletedControllers == 1);
    HOST_CHECK(DeletedHubs == 1);
    return HOST_CHECK_DONE();
}
