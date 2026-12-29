/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The devices behind a hub that lost its ports in a sleep work again before they are told to wake
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/usb/usbhub/usbhub.h"
#include "drivers/usb/usbhub/pnp.c"
#include "drivers/usb/usbhub/usbhub.c"
#include "drivers/usb/usbhub/reattach.c"
#include "drivers/usb/usbhub/power.c"
#include <hostrt.h>

#define PORTS 4

typedef struct { BOOLEAN Powered, Attached, Enabled, Other; ULONG Resets, Restores, Removes; } PORT;

static USBHUB_FDO_EXTENSION Hub;
static USBHUB_PORT_DATA PortData[PORTS];
static USBHUB_PORT_PDO_EXTENSION Child[PORTS];
static USB_HUB_DESCRIPTOR Descriptor = { .bNumberOfPorts = PORTS, .bDescriptorType = USB_20_HUB_DESCRIPTOR_TYPE };
static DRIVER_OBJECT Driver;
static DEVICE_OBJECT HubFdo, HubPdo, ChildPdo[PORTS];
static PORT Port[PORTS];
static int Device[PORTS][2];
static PREQUEST_POWER_COMPLETE Complete;
static PVOID CompleteContext;
static ULONG Passed, Enumerations;
static BOOLEAN Woken, StatusFails, Deleted, HoldWorker, Removing;
static LONG FailAfter = -1, NoMemory;
static const char *Case;

PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG IoControlCode, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer,
                                         ULONG InputBufferLength, PVOID OutputBuffer, ULONG OutputBufferLength,
                                         BOOLEAN InternalDeviceIoControl, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    PIRP Irp = IoAllocateIrp(DeviceObject->StackSize, FALSE);

    if (!Irp)
        return NULL;
    IoGetNextIrpStackLocation(Irp)->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    IoGetNextIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode = IoControlCode;
    Irp->UserEvent = Event;
    Irp->UserIosb = IoStatusBlock;
    return Irp;
}

VOID NTAPI IoInvalidateDeviceRelations(PDEVICE_OBJECT DeviceObject, DEVICE_RELATION_TYPE Type)
{
    Enumerations++;
}

NTSTATUS NTAPI IoCreateDevice(PDRIVER_OBJECT DriverObject, ULONG ExtensionSize, PUNICODE_STRING DeviceName, DEVICE_TYPE DeviceType,
                              ULONG Characteristics, BOOLEAN Exclusive, PDEVICE_OBJECT *DeviceObject)
{
    HOST_CHECK(ExtensionSize == sizeof(Hub));
    HubFdo.DeviceExtension = &Hub;
    HubFdo.StackSize = 1;
    Deleted = FALSE;
    *DeviceObject = &HubFdo;
    return STATUS_SUCCESS;
}

VOID NTAPI IoDeleteDevice(PDEVICE_OBJECT DeviceObject)
{
    if (DeviceObject != &HubFdo)
        return;
    HOST_CHECK_MSG(!HostQueuedWorkItems(), "%s: the hub goes away before its work is done", Case);
    Deleted = TRUE;
}

NTSTATUS NTAPI IoWMIRegistrationControl(PDEVICE_OBJECT DeviceObject, ULONG Action)
{
    return STATUS_SUCCESS;
}

/* A wait with a limit runs out on the simulated clock, one without lets the workers run */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode,
                                     BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;

    if (Header->SignalState <= 0 && !Timeout)
        HostRunWorkItems();
    if (Header->SignalState > 0)
    {
        if (Header->Type != NotificationEvent)
            Header->SignalState--;
        return STATUS_SUCCESS;
    }
    if (!Timeout)
        HostFail("wait on unsignalled object %p would block", Object);
    if (Timeout->QuadPart < 0)
        HostSetInterruptTime(KeQueryInterruptTime() + (ULONGLONG)-Timeout->QuadPart);
    return STATUS_TIMEOUT;
}

NTSTATUS NTAPI PoRequestPowerIrp(PDEVICE_OBJECT DeviceObject, UCHAR MinorFunction, POWER_STATE PowerState,
                                 PREQUEST_POWER_COMPLETE CompletionFunction, PVOID Context, PIRP *Irp)
{
    HOST_CHECK(DeviceObject == &HubPdo && MinorFunction == IRP_MN_SET_POWER);
    Complete = CompletionFunction;
    CompleteContext = Context;
    return STATUS_PENDING;
}

static NTSTATUS PortRequest(struct _URB_CONTROL_VENDOR_OR_CLASS_REQUEST *Urb)
{
    PUSB_PORT_STATUS_AND_CHANGE Status = Urb->TransferBuffer;
    PORT *This = &Port[Urb->Index - 1];

    HOST_CHECK(Urb->Index >= 1 && Urb->Index <= PORTS);
    HOST_CHECK_MSG(!Woken || Removing, "%s: port %u is used after the wake was passed on", Case, Urb->Index);
    if (StatusFails)
        return STATUS_DEVICE_NOT_CONNECTED;
    if (NoMemory > 0)
    {
        NoMemory--;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    if (Urb->Request == USB_REQUEST_SET_FEATURE && Urb->Value == USBHUB_FEATURE_PORT_POWER)
        This->Powered = TRUE;
    if (Urb->Request == USB_REQUEST_CLEAR_FEATURE && Urb->Value == USBHUB_FEATURE_PORT_ENABLE)
        This->Enabled = FALSE;
    if (Urb->Request == USB_REQUEST_SET_FEATURE && Urb->Value == USBHUB_FEATURE_PORT_RESET)
    {
        This->Resets++;
        This->Enabled = This->Powered && This->Attached;
    }
    if (Urb->Request == USB_REQUEST_GET_STATUS)
    {
        Status->AsUlong32 = 0;
        Status->PortStatus.Usb20PortStatus.PortPower = This->Powered;
        Status->PortStatus.Usb20PortStatus.CurrentConnectStatus = This->Powered && This->Attached;
        Status->PortStatus.Usb20PortStatus.PortEnabledDisabled = This->Enabled;
    }
    return STATUS_SUCCESS;
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status = STATUS_SUCCESS;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    if (Stack->MajorFunction == IRP_MJ_POWER)
    {
        HOST_CHECK(DeviceObject == &HubPdo && Stack->Parameters.Power.Type == SystemPowerState);
        Passed++;
        Woken = TRUE;
        return STATUS_PENDING;
    }
    if (Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_INTERNAL_USB_SUBMIT_URB)
        Status = PortRequest(Stack->Parameters.Others.Argument1);
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    if (Stack->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL)
        IoFreeIrp(Irp);
    return Status;
}

static NTSTATUS NTAPI CreateDevice(PVOID Context, PUSB_DEVICE_HANDLE *Handle, PUSB_DEVICE_HANDLE HubHandle,
                                   USHORT Status, USHORT PortNumber)
{
    ULONG Old = Port[PortNumber - 1].Restores & 1;

    *Handle = (PUSB_DEVICE_HANDLE)&Device[PortNumber - 1][!Old];
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI InitializeDevice(PVOID Context, PUSB_DEVICE_HANDLE Handle)
{
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI GetDescriptors(PVOID Context, PUSB_DEVICE_HANDLE Handle, PUCHAR DeviceDescriptor,
                                     PULONG DeviceLength, PUCHAR ConfigDescriptor, PULONG ConfigLength)
{
    return STATUS_SUCCESS;
}

static ULONG PortOf(PUSB_DEVICE_HANDLE Handle)
{
    return (ULONG)(((int *)Handle - &Device[0][0]) / 2);
}

static NTSTATUS NTAPI RemoveDevice(PVOID Context, PUSB_DEVICE_HANDLE Handle, ULONG Flags)
{
    if (!(Flags & (USBD_KEEP_DEVICE_DATA | USBD_MARK_DEVICE_BUSY)))
        Port[PortOf(Handle)].Removes++;
    return STATUS_SUCCESS;
}

/* The bus keeps the pipes of the old device only when the same device is back */
static NTSTATUS NTAPI RestoreDevice(PVOID Context, PUSB_DEVICE_HANDLE Old, PUSB_DEVICE_HANDLE New)
{
    PORT *This = &Port[PortOf(New)];

    HOST_CHECK(Old != New && PortOf(Old) == PortOf(New) && This->Enabled);
    if (This->Other)
        return STATUS_UNSUCCESSFUL;
    This->Restores++;
    return STATUS_SUCCESS;
}

static VOID SystemPower(SYSTEM_POWER_STATE State, NTSTATUS DeviceStatus)
{
    PIRP Irp = IoAllocateIrp(2, FALSE);
    POWER_STATE Power = { .DeviceState = State == PowerSystemWorking ? PowerDeviceD0 : PowerDeviceD3 };
    IO_STATUS_BLOCK IoStatus = { .Status = DeviceStatus };
    PIO_STACK_LOCATION Stack;
    KIRQL OldIrql;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = IRP_MN_SET_POWER;
    Stack->Parameters.Power.Type = SystemPowerState;
    Stack->Parameters.Power.State.SystemState = State;
    Passed = 0;
    Woken = FALSE;
    Complete = NULL;
    HOST_CHECK(USBH_FdoPower(&Hub, Irp, IRP_MN_SET_POWER) == STATUS_PENDING && Complete && !Passed);

    Hub.CurrentPowerState = Power;
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    HostPoolFailAfter = FailAfter;
    Complete(&HubPdo, IRP_MN_SET_POWER, Power, CompleteContext, &IoStatus);
    KeLowerIrql(OldIrql);
    if (HoldWorker)
        return;
    HostRunWorkItems();
    FailAfter = HostPoolFailAfter;
    HostPoolFailAfter = -1;
    HOST_CHECK_MSG(Passed == 1, "%s: the request for state %d was passed on %u times", Case, State, Passed);
    HOST_CHECK_MSG(Hub.PendingRequestCount == 1 && KeReadStateSemaphore(&Hub.HubSemaphore) == 1 &&
                   KeReadStateSemaphore(&Hub.ResetDeviceSemaphore) == 1, "%s: the hub is still held", Case);
    IoFreeIrp(Irp);
}

static VOID Start(const char *Name)
{
    ULONG Index;

    Case = Name;
    memset(PortData, 0, sizeof(PortData));
    memset(Child, 0, sizeof(Child));
    memset(Port, 0, sizeof(Port));
    StatusFails = FALSE;
    Enumerations = 0;
    NoMemory = 0;
    HubPdo.StackSize = 1;
    HubPdo.AttachedDevice = NULL;
    HOST_CHECK(USBH_AddDevice(&Driver, &HubPdo) == STATUS_SUCCESS);
    Hub.RootHubPdo = &HubPdo;
    Hub.PendingRequestCount = 1;
    Hub.HubFlags = USBHUB_FDO_FLAG_DEVICE_STARTED | USBHUB_FDO_FLAG_WITEM_INIT | USBHUB_FDO_FLAG_DEVICE_STOPPING;
    Hub.CurrentPowerState.DeviceState = PowerDeviceD0;
    Hub.PortData = PortData;
    Hub.HubDescriptor = &Descriptor;
    Hub.BusInterface.CreateUsbDevice = CreateDevice;
    Hub.BusInterface.InitializeUsbDevice = InitializeDevice;
    Hub.BusInterface.GetUsbDescriptors = GetDescriptors;
    Hub.BusInterface.RemoveUsbDevice = RemoveDevice;
    Hub.BusInterface.RestoreUsbDevice = RestoreDevice;
    KeInitializeSemaphore(&Hub.HubSemaphore, 1, 1);
    KeInitializeSemaphore(&Hub.ResetDeviceSemaphore, 1, 1);
    KeInitializeSemaphore(&Hub.HubPortSemaphore, 1, 1);
    KeInitializeEvent(&Hub.PendingRequestEvent, NotificationEvent, FALSE);
    KeInitializeSpinLock(&Hub.RelationsWorkerSpinLock);
    KeInitializeSpinLock(&Hub.WorkItemSpinLock);
    KeInitializeSpinLock(&Hub.CheckIdleSpinLock);
    InitializeListHead(&Hub.WorkItemList);
    InitializeListHead(&Hub.PdoList);
    for (Index = 0; Index < PORTS; Index++)
    {
        ChildPdo[Index].DeviceExtension = &Child[Index];
        Child[Index].Common.SelfDevice = &ChildPdo[Index];
        Child[Index].HubExtension = &Hub;
        Child[Index].PortNumber = (USHORT)(Index + 1);
        Child[Index].CurrentPowerState.DeviceState = PowerDeviceD3;
        Port[Index].Powered = TRUE;
        if (Index == PORTS - 1)
            continue;
        Child[Index].DeviceHandle = (PUSB_DEVICE_HANDLE)&Device[Index][0];
        PortData[Index].DeviceObject = &ChildPdo[Index];
        PortData[Index].ConnectionStatus = DeviceConnected;
        PortData[Index].PortStatus.PortStatus.Usb20PortStatus.CurrentConnectStatus = 1;
        Port[Index].Attached = Port[Index].Enabled = TRUE;
    }
}

static VOID LosePorts(BOOLEAN Power)
{
    ULONG Index;

    for (Index = 0; Index < PORTS; Index++)
    {
        Port[Index].Enabled = FALSE;
        if (Power)
            Port[Index].Powered = FALSE;
    }
}

static VOID CheckRestored(ULONG Index, ULONG Times)
{
    PUSB_DEVICE_HANDLE Handle = (PUSB_DEVICE_HANDLE)&Device[Index][Times & 1];

    HOST_CHECK_MSG(Port[Index].Enabled && Port[Index].Powered, "%s: port %u is not enabled", Case, Index + 1);
    HOST_CHECK_MSG(Port[Index].Resets == Times && Port[Index].Restores == Times,
                   "%s: port %u was reset %u times and restored %u times", Case, Index + 1,
                   Port[Index].Resets, Port[Index].Restores);
    HOST_CHECK_MSG(PortData[Index].DeviceObject == &ChildPdo[Index] && Child[Index].DeviceHandle == Handle &&
                   !Port[Index].Removes, "%s: port %u lost its device", Case, Index + 1);
}

static VOID CheckAlive(VOID)
{
    ULONG Index;

    for (Index = 0; Index < PORTS; Index++)
    {
        HOST_CHECK_MSG(Port[Index].Powered, "%s: port %u has no power", Case, Index + 1);
        if (Index == PORTS - 1)
            continue;
        HOST_CHECK_MSG(PortData[Index].DeviceObject ? Port[Index].Restores == 1 && Port[Index].Enabled
                                                    : Enumerations && PortData[Index].ConnectionStatus == DeviceConnected,
                       "%s: the device of port %u stays dead", Case, Index + 1);
    }
}

int main(void)
{
    ULONG Index, Round, Lost, Memory = 0;
    PIRP RemoveIrp;

    ExInitializeFastMutex(&USBH_SerialNumberMutex);
    InitializeListHead(&USBH_SerialNumberList);

    for (Lost = 0; Lost < 2; Lost++)
    {
        Start(Lost ? "ports without power" : "ports disabled");
        for (Round = 1; Round <= 2; Round++)
        {
            for (Index = 0; Index < PORTS - 1; Index++)
                Child[Index].PortPdoFlags |= USBHUB_PDO_FLAG_PORT_SUSPENDED;
            SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
            LosePorts(Lost != 0);
            SystemPower(PowerSystemWorking, STATUS_SUCCESS);
            for (Index = 0; Index < PORTS - 1; Index++)
            {
                CheckRestored(Index, Round);
                HOST_CHECK_MSG(!(Child[Index].PortPdoFlags & USBHUB_PDO_FLAG_PORT_SUSPENDED),
                               "%s: port %u is resumed after its reset", Case, Index + 1);
            }
            HOST_CHECK_MSG(Port[PORTS - 1].Powered && !Port[PORTS - 1].Resets, "%s: the empty port has no power", Case);
        }
        HOST_CHECK(!Enumerations);
    }

    Start("ports kept");
    SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
    SystemPower(PowerSystemWorking, STATUS_SUCCESS);
    for (Index = 0; Index < PORTS - 1; Index++)
        CheckRestored(Index, 0);

    Start("device unplugged");
    SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
    LosePorts(FALSE);
    Port[1].Attached = FALSE;
    SystemPower(PowerSystemWorking, STATUS_SUCCESS);
    CheckRestored(0, 1);
    CheckRestored(2, 1);
    HOST_CHECK_MSG(!PortData[1].DeviceObject && PortData[1].ConnectionStatus == NoDeviceConnected &&
                   Port[1].Removes == 1 && Enumerations, "the unplugged device is still there");

    Start("device exchanged");
    SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
    LosePorts(FALSE);
    Port[1].Other = TRUE;
    SystemPower(PowerSystemWorking, STATUS_SUCCESS);
    CheckRestored(0, 1);
    CheckRestored(2, 1);
    HOST_CHECK_MSG(!PortData[1].DeviceObject && PortData[1].ConnectionStatus == DeviceConnected && Enumerations,
                   "the new device is not enumerated");

    Start("hub does not answer");
    SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
    LosePorts(FALSE);
    StatusFails = TRUE;
    SystemPower(PowerSystemWorking, STATUS_SUCCESS);

    Start("hub does not wake");
    SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
    LosePorts(FALSE);
    SystemPower(PowerSystemWorking, STATUS_DEVICE_NOT_CONNECTED);
    HOST_CHECK(!Port[0].Resets);

    /* Whichever request for memory fails, no device stays dead and no port without power */
    for (Lost = 0; Lost < 200; Lost++)
    {
        Start("one request without memory");
        SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
        LosePorts(TRUE);
        FailAfter = (LONG)Lost;
        SystemPower(PowerSystemWorking, STATUS_SUCCESS);
        CheckAlive();
        if (FailAfter >= 0)
            break;
    }
    HOST_CHECK(Lost > 10 && Lost < 200);
    FailAfter = -1;

    for (Lost = 1; Lost <= 8; Lost++)
    {
        Start("the bus is short of memory");
        SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
        LosePorts(TRUE);
        NoMemory = (LONG)Lost;
        SystemPower(PowerSystemWorking, STATUS_SUCCESS);
        CheckAlive();
        for (Index = 0; Index < PORTS - 1; Index++)
            CheckRestored(Index, 1);
    }

    Start("the bus has no memory");
    SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
    LosePorts(FALSE);
    NoMemory = MAXLONG;
    SystemPower(PowerSystemWorking, STATUS_SUCCESS);
    CheckAlive();

    Start("many sleeps");
    for (Round = 1; Round <= 20; Round++)
    {
        SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
        LosePorts(TRUE);
        SystemPower(PowerSystemWorking, STATUS_SUCCESS);
        for (Index = 0; Index < PORTS - 1; Index++)
            CheckRestored(Index, Round);
        if (Round == 1)
            Memory = HostPoolAllocations - HostPoolFrees;
    }
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Memory, "%s: the hub keeps memory", Case);

    /* The hub is removed in its sleep, or while its wake waits for a worker */
    for (Lost = 0; Lost < 2; Lost++)
    {
        Start(Lost ? "hub removed while it wakes" : "hub removed in its sleep");
        Hub.PortData = ExAllocatePoolWithTag(NonPagedPool, sizeof(PortData), USB_HUB_TAG);
        memset(Hub.PortData, 0, sizeof(PortData));
        Hub.HubDescriptor = ExAllocatePoolWithTag(NonPagedPool, sizeof(Descriptor), USB_HUB_TAG);
        *Hub.HubDescriptor = Descriptor;
        Hub.ResetPortIrp = IoAllocateIrp(1, FALSE);
        SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
        LosePorts(TRUE);
        HoldWorker = Lost != 0;
        if (Lost)
            SystemPower(PowerSystemWorking, STATUS_SUCCESS);
        HoldWorker = FALSE;
        Removing = TRUE;
        RemoveIrp = IoAllocateIrp(2, FALSE);
        IoSetNextIrpStackLocation(RemoveIrp);
        IoGetCurrentIrpStackLocation(RemoveIrp)->MajorFunction = IRP_MJ_PNP;
        IoGetCurrentIrpStackLocation(RemoveIrp)->MinorFunction = IRP_MN_REMOVE_DEVICE;
        USBH_FdoRemoveDevice(&Hub, RemoveIrp);
        HOST_CHECK_MSG(Deleted && (!Lost || Passed == 1), "%s: the wake was passed on %u times", Case, Passed);
        HostRunWorkItems();
        Removing = FALSE;
    }

    /* A hub without memory for its wake is not added */
    HubPdo.AttachedDevice = NULL;
    HostPoolFailAfter = 0;
    HOST_CHECK(USBH_AddDevice(&Driver, &HubPdo) == STATUS_INSUFFICIENT_RESOURCES && Deleted && !HubPdo.AttachedDevice);
    HostPoolFailAfter = -1;
    return HOST_CHECK_DONE();
}
