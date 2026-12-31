/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A start sent to a running USB host controller stops it before the bus driver takes the new resources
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
#include "usbport_endpoint.h"
#include "drivers/usb/usbport/pnp.c"
#include "drivers/usb/usbport/fdostart.c"
#include "drivers/usb/usbport/debug.c"
#include <hostrt.h>

static struct
{
    USBPORT_DEVICE_EXTENSION Extension;
    UCHAR MiniPort[64];
} Controller;
static DEVICE_OBJECT Fdo, Pdo, Lower;
static BOOLEAN TimerQueued, InterruptsOn;
static BOOLEAN TimerQueuedAtLower, InterruptsOnAtLower;
static int LowerStarts;

BOOLEAN NTAPI KeCancelTimer(PKTIMER Timer)
{
    BOOLEAN Was = FALSE;

    if (Timer == &Controller.Extension.TimerObject)
    {
        Was = TimerQueued;
        TimerQueued = FALSE;
    }
    return Was;
}

BOOLEAN NTAPI KeSetTimer(PKTIMER Timer, LARGE_INTEGER DueTime, PKDPC Dpc)
{
    BOOLEAN Was = FALSE;

    if (Timer == &Controller.Extension.TimerObject)
    {
        Was = TimerQueued;
        TimerQueued = TRUE;
    }
    return Was;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    return STATUS_SUCCESS;
}

static VOID NTAPI DisableInterrupts(PVOID MiniPortExtension)
{
    InterruptsOn = FALSE;
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);

    HOST_CHECK(DeviceObject == &Lower);
    HOST_CHECK(Stack->MinorFunction == IRP_MN_START_DEVICE);
    LowerStarts++;
    TimerQueuedAtLower = TimerQueued;
    InterruptsOnAtLower = InterruptsOn;
    Irp->IoStatus.Status = STATUS_UNSUCCESSFUL;
    return STATUS_UNSUCCESSFUL;
}

int main(void)
{
    static USBPORT_MINIPORT_INTERFACE Interface;
    static LIST_ENTRY Controllers;
    PUSBPORT_DEVICE_EXTENSION Extension = &Controller.Extension;
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;
    PIRP Irp;

    Interface.Packet.DisableInterrupts = DisableInterrupts;
    Fdo.DeviceExtension = Extension;
    Extension->CommonExtension.SelfDevice = &Fdo;
    Extension->CommonExtension.LowerPdoDevice = &Pdo;
    Extension->CommonExtension.LowerDevice = &Lower;
    Extension->MiniPortExt = Controller.MiniPort;
    Extension->MiniPortInterface = &Interface;
    InitializeListHead(&Extension->EndpointList);
    InitializeListHead(&Extension->MapTransferList);
    InitializeListHead(&Extension->Aux.TransportRegistrationList);
    InitializeListHead(&Extension->Aux.TimeSyncTrackingList);
    InitializeListHead(&Controllers);
    InsertTailList(&Controllers, &Extension->ControllerLink);

    /* The controller runs: started, interrupts on, its timer queued */
    Extension->CommonExtension.PnpStateFlags = USBPORT_PNP_STATE_STARTED;
    Extension->Flags = USBPORT_FLAG_REGISTERED_FDO;
    Extension->MiniPortFlags = USBPORT_MPFLAG_INTERRUPTS_ENABLED;
    Extension->TimerFlags = USBPORT_TMFLAG_TIMER_QUEUED;
    TimerQueued = TRUE;
    InterruptsOn = TRUE;

    /* New requirements: the PnP manager starts it again with another resource set */
    Irp = HostAllocateIrp(2);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = IRP_MN_START_DEVICE;
    Stack->DeviceObject = &Fdo;

    Status = USBPORT_FdoPnP(&Fdo, Irp);

    HOST_CHECK(LowerStarts == 1);
    HOST_CHECK_MSG(!TimerQueuedAtLower, "the controller timer is still queued when the bus driver takes the new resources");
    HOST_CHECK_MSG(!InterruptsOnAtLower, "the controller interrupts are still on when the bus driver takes the new resources");
    HOST_CHECK(Status == STATUS_UNSUCCESSFUL);
    HOST_CHECK_MSG(!(Extension->CommonExtension.PnpStateFlags & USBPORT_PNP_STATE_STARTED),
                   "a controller whose restart failed still counts as started");
    HOST_CHECK(Extension->TimerFlags == 0);
    HOST_CHECK(IsListEmpty(&Controllers));
    return HOST_CHECK_DONE();
}
