/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A hub that is gone is removed while its status change worker is still busy
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbhub/usbhub.h"
#include "drivers/usb/usbhub/pnp.c"
#include "drivers/usb/usbhub/usbhub.c"
#include "drivers/usb/usbhub/power.c"
#include "drivers/usb/usbhub/reattach.c"
#include <hostrt.h>

static USBHUB_FDO_EXTENSION Hub;
static DEVICE_OBJECT HubFdo, HubPdo;
static PIRP Held;
static BOOLEAN Gone;
static ULONG Detached, Deleted, Removals, Waits;

PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG IoControlCode, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer,
                                         ULONG InputBufferLength, PVOID OutputBuffer, ULONG OutputBufferLength,
                                         BOOLEAN InternalDeviceIoControl, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    PIRP Irp = IoAllocateIrp(DeviceObject->StackSize, FALSE);

    IoGetNextIrpStackLocation(Irp)->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    IoGetNextIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode = IoControlCode;
    Irp->UserEvent = Event;
    Irp->UserIosb = IoStatusBlock;
    return Irp;
}

/* The worker runs while the removal waits; a wait nothing ends is a failure */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode,
                                     BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;

    if (Header->SignalState <= 0)
    {
        Waits++;
        HostRunWorkItems();
    }
    HOST_CHECK_MSG(Header->SignalState > 0, "nothing ends the wait for hub field %#zx", (size_t)((PUCHAR)Object - (PUCHAR)&Hub));
    if (Header->Type != NotificationEvent && Header->SignalState > 0)
        Header->SignalState--;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoWMIRegistrationControl(PDEVICE_OBJECT DeviceObject, ULONG Action)
{
    HOST_CHECK(DeviceObject == &HubFdo && Action == WMIREG_ACTION_DEREGISTER);
    return STATUS_SUCCESS;
}

VOID NTAPI IoDetachDevice(PDEVICE_OBJECT TargetDevice)
{
    HOST_CHECK(TargetDevice == &HubPdo);
    HOST_CHECK(Removals == Detached + 1);
    Detached++;
}

VOID NTAPI IoDeleteDevice(PDEVICE_OBJECT DeviceObject)
{
    HOST_CHECK(DeviceObject == &HubFdo);
    HOST_CHECK(HostQueuedWorkItems() == 0);
    Deleted++;
}

static VOID NTAPI CancelHeld(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    IoReleaseCancelSpinLock(Irp->CancelIrql);
    HOST_CHECK(Irp == Held);
    Held = NULL;
    Irp->IoStatus.Status = STATUS_CANCELLED;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

/* The controller keeps the first request it gets and refuses all of them once it is gone */
NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    NTSTATUS Status = Gone ? STATUS_DEVICE_NOT_CONNECTED : STATUS_SUCCESS;
    PIO_STACK_LOCATION Stack;

    HOST_CHECK(DeviceObject == &HubPdo);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->DeviceObject = DeviceObject;
    if (Stack->MajorFunction == IRP_MJ_PNP)
    {
        HOST_CHECK(Stack->MinorFunction == IRP_MN_REMOVE_DEVICE);
        Removals++;
        Status = STATUS_SUCCESS;
    }
    else if (!Gone && Irp == Hub.ResetPortIrp)
    {
        Held = Irp;
        IoMarkIrpPending(Irp);
        IoSetCancelRoutine(Irp, CancelHeld);
        return STATUS_PENDING;
    }
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static VOID Remove(const char *Name, UCHAR Changes, NTSTATUS Answer, ULONG Queued)
{
    PIO_STACK_LOCATION Stack;
    PIRP Irp;

    memset(&Hub, 0, sizeof(Hub));
    Gone = FALSE;
    Detached = Deleted = Removals = Waits = 0;
    Hub.Common.SelfDevice = &HubFdo;
    Hub.LowerDevice = Hub.LowerPDO = Hub.RootHubPdo = &HubPdo;
    Hub.HubFlags = USBHUB_FDO_FLAG_WITEM_INIT | USBHUB_FDO_FLAG_DEVICE_STARTED;
    Hub.CurrentPowerState.DeviceState = PowerDeviceD0;
    Hub.PendingRequestCount = 1;
    Hub.SCEBitmapLength = 1;
    Hub.SCEBitmap = ExAllocatePoolWithTag(NonPagedPool, 1, USB_HUB_TAG);
    Hub.PortData = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Hub.PortData), USB_HUB_TAG);
    Hub.HubDescriptor = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Hub.HubDescriptor), USB_HUB_TAG);
    memset(Hub.PortData, 0, sizeof(*Hub.PortData));
    memset(Hub.HubDescriptor, 0, sizeof(*Hub.HubDescriptor));
    Hub.HubDescriptor->bNumberOfPorts = 1;
    Hub.SCEIrp = IoAllocateIrp(1, FALSE);
    Hub.ResetPortIrp = IoAllocateIrp(1, FALSE);
    KeInitializeEvent(&Hub.IdleEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&Hub.ResetEvent, NotificationEvent, TRUE);
    KeInitializeEvent(&Hub.StatusChangeEvent, NotificationEvent, TRUE);
    KeInitializeEvent(&Hub.PendingRequestEvent, NotificationEvent, FALSE);
    KeInitializeSemaphore(&Hub.HubSemaphore, 1, 1);
    KeInitializeSemaphore(&Hub.IdleSemaphore, 1, 1);
    KeInitializeSemaphore(&Hub.HubPortSemaphore, 1, 1);
    KeInitializeSpinLock(&Hub.WorkItemSpinLock);
    InitializeListHead(&Hub.WorkItemList);
    InitializeListHead(&Hub.PdoList);
    IoInitializeRemoveLock(&Hub.RestoreLock, USB_HUB_TAG, 0, 0);
    Hub.RestoreWorkItem = IoAllocateWorkItem(&HubFdo);
    Hub.RestoreRetryWorkItem = IoAllocateWorkItem(&HubFdo);
    USBH_InitializePortRestore(&Hub);

    *(PUCHAR)Hub.SCEBitmap = Changes;
    Hub.SCEIrp->IoStatus.Status = Answer;
    USBH_ChangeIndication(&HubFdo, Hub.SCEIrp, &Hub);
    HOST_CHECK_MSG(Hub.ResetRequestCount == 1, "%s: %d change requests", Name, (int)Hub.ResetRequestCount);
    HOST_CHECK_MSG(HostQueuedWorkItems() == Queued, "%s: %u work items", Name, HostQueuedWorkItems());
    HOST_CHECK_MSG((Held != NULL) == !Queued, "%s: port request %p", Name, Held);

    Gone = TRUE;
    Irp = IoAllocateIrp(2, FALSE);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = IRP_MN_REMOVE_DEVICE;
    HOST_CHECK(USBH_FdoPnP(&Hub, Irp, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    IoFreeIrp(Irp);

    HOST_CHECK_MSG(Waits == 1, "%s: the removal waited %u times", Name, Waits);
    HOST_CHECK_MSG(!Held && !HostQueuedWorkItems(), "%s: the worker is still busy", Name);
    HOST_CHECK_MSG(Hub.ResetRequestCount == 0 && Hub.PendingRequestCount == 0, "%s: %d and %d requests left", Name,
                   (int)Hub.ResetRequestCount, (int)Hub.PendingRequestCount);
    HOST_CHECK_MSG(!Hub.ResetPortIrp && !Hub.SCEIrp, "%s: requests are still allocated", Name);
    HOST_CHECK_MSG(Removals == 1 && Detached == 1 && Deleted == 1, "%s: %u removals, %u detached, %u deleted", Name,
                   Removals, Detached, Deleted);
}

int main(void)
{
    HubFdo.DeviceExtension = &Hub;
    HubFdo.StackSize = 2;
    HubPdo.StackSize = 1;

    Remove("worker queued", 0, STATUS_DEVICE_NOT_CONNECTED, 1);
    Remove("port request at the controller", 2, STATUS_SUCCESS, 0);
    return HOST_CHECK_DONE();
}
