/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A hub notices a device that is unplugged after a sleep
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "drivers/usb/usbhub/usbhub.h"
#include "drivers/usb/usbhub/pnp.c"
#include "drivers/usb/usbhub/usbhub.c"
#include "drivers/usb/usbhub/power.c"
#include "drivers/usb/usbhub/reattach.c"
#include <hostrt.h>

#define PORTS     3
#define CONNECTED 1
#define ENABLED   2

static USBHUB_FDO_EXTENSION Hub;
static USBHUB_PORT_DATA PortData[PORTS];
static USBHUB_PORT_PDO_EXTENSION Child[PORTS];
static USB_HUB_DESCRIPTOR Descriptor = { .bNumberOfPorts = PORTS, .bDescriptorType = USB_20_HUB_DESCRIPTOR_TYPE };
static DEVICE_OBJECT HubFdo, HubPdo, ChildPdo[PORTS];
static USHORT State[PORTS], Change[PORTS];
static int Device[PORTS];
static ULONG Removed, Listening;
static PIRP Held;
static BOOLEAN WakeFails;
static UCHAR Bitmap;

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

VOID NTAPI IoInvalidateDeviceRelations(PDEVICE_OBJECT DeviceObject, DEVICE_RELATION_TYPE Type)
{
    HOST_CHECK(DeviceObject == &HubPdo && Type == BusRelations);
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode,
                                     BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;

    if (Header->SignalState <= 0)
        HostRunWorkItems();
    HOST_CHECK_MSG(Header->SignalState > 0, "nothing ends the wait for hub field %#zx", (size_t)((PUCHAR)Object - (PUCHAR)&Hub));
    if (Header->Type != NotificationEvent && Header->SignalState > 0)
        Header->SignalState--;
    return STATUS_SUCCESS;
}

static VOID NTAPI CancelHeld(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    IoReleaseCancelSpinLock(Irp->CancelIrql);
    HOST_CHECK(Irp == Held);
    Held = NULL;
    Irp->IoStatus.Status = STATUS_CANCELLED;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

/* USB 2.0, 11.24.2: the state and the changes of a port, and the request that clears one change */
NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    struct _URB_CONTROL_VENDOR_OR_CLASS_REQUEST *Urb;
    PUSB_PORT_STATUS_AND_CHANGE Status;
    PIO_STACK_LOCATION Stack;
    ULONG Port;

    IoSetNextIrpStackLocation(Irp);
    if (Irp == Hub.SCEIrp)
    {
        HOST_CHECK_MSG(!Held, "the hub asks for the next change twice");
        Listening++;
        Held = Irp;
        IoMarkIrpPending(Irp);
        IoSetCancelRoutine(Irp, CancelHeld);
        return STATUS_PENDING;
    }
    Stack = IoGetCurrentIrpStackLocation(Irp);
    if (Stack->MajorFunction == IRP_MJ_POWER)
    {
        Irp->IoStatus.Status = WakeFails ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_PENDING;
    }
    if (Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_INTERNAL_USB_SUBMIT_URB)
    {
        Urb = Stack->Parameters.Others.Argument1;
        Port = (Urb->Index & 0xFF) - 1;
        HOST_CHECK(Port < PORTS);
        if (Urb->Request == USB_REQUEST_GET_STATUS)
        {
            Status = Urb->TransferBuffer;
            Status->PortStatus.AsUshort16 = State[Port];
            Status->PortChange.AsUshort16 = Change[Port];
        }
        else if (Urb->Request == USB_REQUEST_CLEAR_FEATURE && Urb->Value == USBHUB_FEATURE_C_PORT_CONNECTION)
        {
            Change[Port] &= ~CONNECTED;
        }
    }
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI RemoveDevice(PVOID Context, PUSB_DEVICE_HANDLE Handle, ULONG Flags)
{
    ULONG Port = (ULONG)((int *)Handle - Device);

    HOST_CHECK_MSG(Port < PORTS && !(Removed & (1u << Port)), "device %u is removed again", Port + 1);
    Removed |= 1u << Port;
    return STATUS_SUCCESS;
}

/* Every port has a device */
static VOID PlugIn(VOID)
{
    ULONG i;

    memset(PortData, 0, sizeof(PortData));
    memset(Child, 0, sizeof(Child));
    InitializeListHead(&Hub.PdoList);
    Removed = Listening = 0;
    for (i = 0; i < PORTS; i++)
    {
        ChildPdo[i].DeviceExtension = &Child[i];
        Child[i].Common.SelfDevice = &ChildPdo[i];
        Child[i].HubExtension = &Hub;
        Child[i].PortNumber = (USHORT)(i + 1);
        Child[i].DeviceHandle = (PUSB_DEVICE_HANDLE)&Device[i];
        PortData[i].DeviceObject = &ChildPdo[i];
        PortData[i].ConnectionStatus = DeviceConnected;
        State[i] = CONNECTED | ENABLED;
        Change[i] = 0;
    }
}

/* The devices in Gone leave, and the controller ends the request for the next change */
static VOID Report(const char *Name, UCHAR Gone)
{
    PIRP Irp = Held;
    ULONG i;

    for (i = 0; i < PORTS; i++)
    {
        if (!(Gone & (1u << i)))
            continue;
        State[i] = 0;
        Change[i] = CONNECTED;
    }
    HOST_CHECK_MSG(Irp != NULL, "%s: the hub does not wait for a change", Name);
    if (!Irp)
        return;
    Held = NULL;
    IoSetCancelRoutine(Irp, NULL);
    Bitmap = (UCHAR)(Gone << 1);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    HOST_CHECK_MSG(HostQueuedWorkItems() == 1, "%s: %u work items", Name, HostQueuedWorkItems());
}

static VOID Unplug(const char *Name, UCHAR Gone)
{
    ULONG i;

    Listening = 0;
    Report(Name, Gone);
    HostRunWorkItems();

    for (i = 0; i < PORTS; i++)
    {
        BOOLEAN Left = (Gone >> i) & 1;

        HOST_CHECK_MSG(!PortData[i].DeviceObject == Left, "%s: port %u %s its device", Name, i + 1, Left ? "keeps" : "loses");
        HOST_CHECK_MSG(PortData[i].ConnectionStatus == (Left ? NoDeviceConnected : DeviceConnected),
                       "%s: port %u has connection status %d", Name, i + 1, PortData[i].ConnectionStatus);
        HOST_CHECK_MSG(((Removed >> i) & 1) == Left, "%s: device %u is removed: %u", Name, i + 1, (Removed >> i) & 1);
        HOST_CHECK_MSG(!(Change[i] & CONNECTED), "%s: the change of port %u is still set", Name, i + 1);
    }
    HOST_CHECK_MSG(Listening == 1, "%s: the hub asks for the next change %u times", Name, Listening);
    HOST_CHECK_MSG(Hub.ResetRequestCount == 0 && Hub.PendingRequestCount == 1, "%s: %d and %d requests left", Name,
                   (int)Hub.ResetRequestCount, (int)Hub.PendingRequestCount);
}

static VOID Power(DEVICE_POWER_STATE State)
{
    PIRP Irp = IoAllocateIrp(2, FALSE);
    PIO_STACK_LOCATION Stack;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = IRP_MN_SET_POWER;
    Stack->Parameters.Power.Type = DevicePowerState;
    Stack->Parameters.Power.State.DeviceState = State;
    HOST_CHECK(USBH_FdoPower(&Hub, Irp, IRP_MN_SET_POWER) == STATUS_PENDING);
    HostRunWorkItems();
    IoFreeIrp(Irp);
}

static VOID Sleep(const char *Name)
{
    Power(PowerDeviceD3);
    HOST_CHECK_MSG(!Held && Hub.CurrentPowerState.DeviceState == PowerDeviceD3, "%s: the hub does not sleep", Name);
}

/* The bus relations were asked for since the last change, so no flag says that they are due */
static VOID TestSleep(VOID)
{
    PlugIn();
    Hub.HubFlags &= ~USBHUB_FDO_FLAG_DO_ENUMERATION;
    Sleep("asleep");
    Power(PowerDeviceD0);
    Unplug("unplugged after a sleep", 1);

    PlugIn();
    Hub.HubFlags &= ~USBHUB_FDO_FLAG_DO_ENUMERATION;
    Sleep("a wake that fails");
    WakeFails = TRUE;
    Power(PowerDeviceD0);
    HOST_CHECK(!Held);
    WakeFails = FALSE;
    Power(PowerDeviceD0);
    Unplug("unplugged after a second wake", 4);

    PlugIn();
    Report("a change just before the sleep", 1);
    Sleep("a change just before the sleep");
    Hub.HubFlags &= ~USBHUB_FDO_FLAG_DO_ENUMERATION;
    Power(PowerDeviceD0);
    HOST_CHECK_MSG(Held != NULL, "the hub is deaf after a change just before the sleep");
}

int main(void)
{
    HubFdo.DeviceExtension = &Hub;
    HubFdo.StackSize = 2;
    HubPdo.StackSize = 1;
    Hub.Common.SelfDevice = &HubFdo;
    Hub.LowerDevice = Hub.LowerPDO = Hub.RootHubPdo = &HubPdo;
    Hub.HubFlags = USBHUB_FDO_FLAG_WITEM_INIT | USBHUB_FDO_FLAG_DEVICE_STARTED;
    Hub.CurrentPowerState.DeviceState = PowerDeviceD0;
    Hub.PendingRequestCount = 1;
    Hub.SCEBitmap = &Bitmap;
    Hub.SCEBitmapLength = 1;
    Hub.PortData = PortData;
    Hub.HubDescriptor = &Descriptor;
    Hub.BusInterface.RemoveUsbDevice = RemoveDevice;
    Hub.SCEIrp = IoAllocateIrp(1, FALSE);
    Hub.ResetPortIrp = IoAllocateIrp(1, FALSE);
    KeInitializeEvent(&Hub.ResetEvent, NotificationEvent, TRUE);
    KeInitializeEvent(&Hub.StatusChangeEvent, NotificationEvent, TRUE);
    KeInitializeEvent(&Hub.PendingRequestEvent, NotificationEvent, FALSE);
    KeInitializeSemaphore(&Hub.HubSemaphore, 1, 1);
    KeInitializeSemaphore(&Hub.HubPortSemaphore, 1, 1);
    ExInitializeFastMutex(&USBH_SerialNumberMutex);
    KeInitializeSpinLock(&Hub.WorkItemSpinLock);
    KeInitializeSpinLock(&Hub.RelationsWorkerSpinLock);
    InitializeListHead(&Hub.WorkItemList);
    IoInitializeRemoveLock(&Hub.RestoreLock, USB_HUB_TAG, 0, 0);
    Hub.RestoreWorkItem = IoAllocateWorkItem(&HubFdo);
    Hub.RestoreRetryWorkItem = IoAllocateWorkItem(&HubFdo);
    USBH_InitializePortRestore(&Hub);

    /* The root hub may not look for devices yet */
    Sleep("a hub that has not begun");
    Power(PowerDeviceD0);
    HOST_CHECK_MSG(!Held, "a hub that has not begun asks for changes");

    HOST_CHECK(USBH_SubmitStatusChangeTransfer(&Hub) == STATUS_PENDING);
    PlugIn();
    Unplug("unplugged without a sleep", 2);
    TestSleep();
    return HOST_CHECK_DONE();
}
