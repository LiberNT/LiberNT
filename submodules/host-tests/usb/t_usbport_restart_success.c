/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A USB host controller restarted on a new resource set comes back started on it, and one with an enumerated root hub is not torn down
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbport/usbport.h"
#include "drivers/usb/usbport/fdostart.c"
#include <hostrt.h>

static USBPORT_DEVICE_EXTENSION Extension;
static USBPORT_MINIPORT_INTERFACE Interface;
static DEVICE_OBJECT Fdo, Pdo, Lower, RootHub;
static CM_RESOURCE_LIST NewResources;
static int Stops, WorkerStops, Removes, Adds2, Adds1, LowerStarts, Parses, Starts;
static int StopsAtLower, ParsesAtLower;
static PCM_RESOURCE_LIST ParsedList;

VOID NTAPI USBPORT_StopWorkerThread(IN PDEVICE_OBJECT FdoDevice)
{
    HOST_CHECK(FdoDevice == &Fdo);
    WorkerStops++;
}

NTSTATUS NTAPI USBPORT_StopDevice(IN PDEVICE_OBJECT FdoDevice)
{
    HOST_CHECK(FdoDevice == &Fdo);
    Stops++;
    Extension.TimerFlags = 0;
    Extension.MiniPortFlags &= ~USBPORT_MPFLAG_INTERRUPTS_ENABLED;
    return STATUS_SUCCESS;
}

VOID NTAPI USBPORT_RemoveUSBxFdo(IN PDEVICE_OBJECT FdoDevice)
{
    HOST_CHECK(FdoDevice == &Fdo);
    Removes++;
    Extension.Flags &= ~USBPORT_FLAG_REGISTERED_FDO;
}

VOID NTAPI USBPORT_AddUSB2Fdo(IN PDEVICE_OBJECT FdoDevice)
{
    HOST_CHECK(FdoDevice == &Fdo);
    Adds2++;
    Extension.Flags |= USBPORT_FLAG_REGISTERED_FDO;
}

VOID NTAPI USBPORT_AddUSB1Fdo(IN PDEVICE_OBJECT FdoDevice)
{
    HOST_CHECK(FdoDevice == &Fdo);
    Adds1++;
    Extension.Flags |= USBPORT_FLAG_REGISTERED_FDO;
}

NTSTATUS NTAPI USBPORT_ParseResources(IN PDEVICE_OBJECT FdoDevice, IN PIRP Irp, IN PUSBPORT_RESOURCES UsbPortResources)
{
    HOST_CHECK(FdoDevice == &Fdo);
    HOST_CHECK(UsbPortResources == &Extension.UsbPortResources);
    Parses++;
    ParsedList = IoGetCurrentIrpStackLocation(Irp)->Parameters.StartDevice.AllocatedResourcesTranslated;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI USBPORT_StartDevice(IN PDEVICE_OBJECT FdoDevice, IN PUSBPORT_RESOURCES UsbPortResources)
{
    HOST_CHECK(FdoDevice == &Fdo);
    HOST_CHECK(UsbPortResources == &Extension.UsbPortResources);
    Starts++;
    Extension.TimerFlags = USBPORT_TMFLAG_TIMER_QUEUED;
    Extension.MiniPortFlags |= USBPORT_MPFLAG_INTERRUPTS_ENABLED;
    return STATUS_SUCCESS;
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);

    HOST_CHECK(DeviceObject == &Lower);
    HOST_CHECK(Stack->MinorFunction == IRP_MN_START_DEVICE);
    LowerStarts++;
    StopsAtLower = Stops;
    ParsesAtLower = Parses;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    return STATUS_SUCCESS;
}

static VOID RunningController(VOID)
{
    RtlZeroMemory(&Extension, sizeof(Extension));
    Fdo.DeviceExtension = &Extension;
    Extension.CommonExtension.SelfDevice = &Fdo;
    Extension.CommonExtension.LowerPdoDevice = &Pdo;
    Extension.CommonExtension.LowerDevice = &Lower;
    Extension.MiniPortInterface = &Interface;
    Interface.Packet.MiniPortFlags = USB_MINIPORT_FLAGS_USB2;
    Extension.CommonExtension.PnpStateFlags = USBPORT_PNP_STATE_STARTED;
    Extension.CommonExtension.DevicePowerState = PowerDeviceD0;
    Extension.Flags = USBPORT_FLAG_REGISTERED_FDO;
    Extension.MiniPortFlags = USBPORT_MPFLAG_INTERRUPTS_ENABLED;
    Extension.TimerFlags = USBPORT_TMFLAG_TIMER_QUEUED;
    Stops = WorkerStops = Removes = Adds2 = Adds1 = LowerStarts = Parses = Starts = 0;
    StopsAtLower = ParsesAtLower = -1;
    ParsedList = NULL;
}

static NTSTATUS SendStart(VOID)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = IRP_MN_START_DEVICE;
    Stack->DeviceObject = &Fdo;
    Stack->Parameters.StartDevice.AllocatedResources = &NewResources;
    Stack->Parameters.StartDevice.AllocatedResourcesTranslated = &NewResources;
    return USBPORT_FdoStartDevice(&Fdo, Irp);
}

int main(void)
{
    ULONG State;
    NTSTATUS Status;

    /* The PnP manager restarts a running controller on a new resource set */
    RunningController();
    Status = SendStart();
    State = Extension.CommonExtension.PnpStateFlags;
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK_MSG(StopsAtLower == 1 && ParsesAtLower == 0, "the controller was stopped %d times before the bus driver took the new resources",
                   StopsAtLower);
    HOST_CHECK(WorkerStops == 1 && Removes == 1);
    HOST_CHECK_MSG(Parses == 1 && ParsedList == &NewResources, "the controller did not parse the new resource set");
    HOST_CHECK(Starts == 1);
    HOST_CHECK_MSG(State & USBPORT_PNP_STATE_STARTED, "the restarted controller does not count as started");
    HOST_CHECK_MSG(!(State & USBPORT_PNP_STATE_STOPPED), "the restarted controller still counts as stopped (0x%lx)", State);
    HOST_CHECK_MSG(!(State & USBPORT_PNP_STATE_NOT_INIT), "the restarted controller still counts as not initialized (0x%lx)", State);
    HOST_CHECK(Extension.CommonExtension.DevicePowerState == PowerDeviceD0);
    HOST_CHECK_MSG(Adds2 == 1 && Adds1 == 0 && (Extension.Flags & USBPORT_FLAG_REGISTERED_FDO),
                   "the restarted controller is not registered again");
    HOST_CHECK(Extension.TimerFlags == USBPORT_TMFLAG_TIMER_QUEUED);

    /* Its root hub is enumerated: the live controller is left as it is and the start fails */
    RunningController();
    Extension.RootHubPdo = &RootHub;
    Status = SendStart();
    HOST_CHECK(Status == STATUS_INVALID_DEVICE_STATE);
    HOST_CHECK_MSG(Stops == 0 && WorkerStops == 0 && Removes == 0 && LowerStarts == 0,
                   "a controller with an enumerated root hub was torn down for a restart");
    HOST_CHECK(Extension.CommonExtension.PnpStateFlags == USBPORT_PNP_STATE_STARTED);
    HOST_CHECK(Extension.Flags == USBPORT_FLAG_REGISTERED_FDO);
    HOST_CHECK(Extension.TimerFlags == USBPORT_TMFLAG_TIMER_QUEUED);
    return HOST_CHECK_DONE();
}
