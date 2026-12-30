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
#include <ucontext.h>

#define PORTS 4

typedef struct { BOOLEAN Powered, Attached, Enabled, Other, NoPower, Overcurrent, Broken, Reconnected, IsLate; WCHAR Serial; ULONG Resets, Restores, Removes, PowerOns, Failures; LONG Fails; } PORT;

static USBHUB_FDO_EXTENSION Hub;
static PUSBHUB_PORT_DATA PortData;
static USBHUB_PORT_PDO_EXTENSION Child[PORTS];
static DRIVER_OBJECT Driver;
static DEVICE_OBJECT HubFdo, HubPdo, ChildPdo[PORTS];
static PORT Port[PORTS];
static int Device[PORTS][2];
static PREQUEST_POWER_COMPLETE Complete;
static PVOID CompleteContext;
static ULONG Passed, Enumerations, Transfers;
static LONG RequestFails;
static BOOLEAN Woken, StatusFails, Deleted, HoldWorker, Removing, Retrying, Starting, StartFails;
static LONG FailAfter = -1, NoMemory;
static const char *Case;

/* The event runs as a second thread that takes turns with the worker at a port request and at each wait */
static ucontext_t Turn[2];
static char EventStack[256 * 1024];
static ULONG Self, Blocked, Requests, SwitchAt, EventAt, Closed, Late;
static BOOLEAN InTurns, EventDone, HoldRequest, NoLimit;
static VOID (*Event)(VOID);
static PIRP Held;

static ULONG DevicesBefore, LateDrops;

/* How many devices fewer than before */
static ULONG CountDevices(ULONG Before)
{
    ULONG Index, Count = 0;

    for (Index = 0; Index < PORTS; Index++)
        Count += PortData[Index].DeviceObject != NULL;
    return Before ? Before - Count : Count;
}

static VOID SwitchTurn(VOID)
{
    ULONG Old = Self;

    Self = !Old;
    swapcontext(&Turn[Old], &Turn[Self]);
}

static VOID EventThread(VOID)
{
    Event();
    EventDone = TRUE;
    Blocked = 0;
    Self = 0;
    setcontext(&Turn[0]);
}

static VOID StartEvent(VOID)
{
    EventAt = Requests;
    DevicesBefore = CountDevices(0);
    SwitchAt = 0;
    EventDone = FALSE;
    InTurns = TRUE;
    getcontext(&Turn[1]);
    Turn[1].uc_stack.ss_sp = EventStack;
    Turn[1].uc_stack.ss_size = sizeof(EventStack);
    Turn[1].uc_link = NULL;
    makecontext(&Turn[1], EventThread, 0);
    SwitchTurn();
}

/* The time limit of the request at the controller runs out when both threads wait */
static BOOLEAN ExpireRequest(VOID)
{
    PUSBHUB_URB_TIMEOUT_CONTEXT Limit;

    if (!Held || !IoGetCurrentIrpStackLocation(Held)->CompletionRoutine)
        return FALSE;
    Limit = IoGetCurrentIrpStackLocation(Held)->Context;
    HostExpireTimer(&Limit->UrbTimeoutTimer);
    HostRunDpc(&Limit->UrbTimeoutDPC);
    return !Held;
}

/* The request whose time limit finds no memory must not reach the controller without one */
PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Size, ULONG Tag)
{
    if (NoLimit && InTurns && !Self && Size == sizeof(USBHUB_URB_TIMEOUT_CONTEXT) && Requests + 1 == SwitchAt)
    {
        NoLimit = FALSE;
        return NULL;
    }
    if (HostPoolFailAfter >= 0 && HostPoolFailAfter-- == 0)
        return NULL;
    HostPoolAllocations++;
    return memset(malloc(Size), 0xA5, Size);
}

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

    while (Header->SignalState <= 0 && !Timeout && InTurns && !EventDone)
    {
        if (++Blocked > 2 && !ExpireRequest())
            HostFail("%s: the worker and the event wait for each other", Case);
        SwitchTurn();
    }
    if (Header->SignalState <= 0 && !Timeout && Held)
        ExpireRequest();
    if (Header->SignalState <= 0 && !Timeout && !(InTurns && !Self))
        HostRunWorkItems();
    if (Header->SignalState > 0)
    {
        Blocked = 0;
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
    if (RequestFails > 0)
    {
        RequestFails--;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    if (Retrying)
    {
        IO_STATUS_BLOCK IoStatus = { .Status = STATUS_SUCCESS };

        Hub.CurrentPowerState = PowerState;
        CompletionFunction(DeviceObject, MinorFunction, PowerState, Context, &IoStatus);
        return STATUS_PENDING;
    }
    Complete = CompletionFunction;
    CompleteContext = Context;
    return STATUS_PENDING;
}

static NTSTATUS PortRequest(struct _URB_CONTROL_VENDOR_OR_CLASS_REQUEST *Urb)
{
    PUSB_PORT_STATUS_AND_CHANGE Status = Urb->TransferBuffer;
    PORT *This = &Port[Urb->Index - 1];

    HOST_CHECK(Urb->Index >= 1 && Urb->Index <= PORTS);
    Requests++;
    Blocked = 0;
    if (InTurns && !Self && Requests == SwitchAt && !HoldRequest)
        StartEvent();
    if (!Starting && Closed)
        Late++;
    HOST_CHECK_MSG(!Woken || Removing || Retrying || InTurns || Starting, "%s: port %u is used after the wake was passed on", Case, Urb->Index);
    if (StatusFails || Closed > 1)
        return STATUS_DEVICE_NOT_CONNECTED;
    if (NoMemory > 0)
    {
        NoMemory--;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    if (This->Fails > 0)
    {
        This->Fails--;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    if (Urb->Request == USB_REQUEST_SET_FEATURE && Urb->Value == USBHUB_FEATURE_PORT_POWER)
    {
        This->PowerOns++;
        This->Powered = !This->NoPower;
    }
    if (Urb->Request == USB_REQUEST_CLEAR_FEATURE && Urb->Value == USBHUB_FEATURE_PORT_ENABLE)
        This->Enabled = FALSE;
    if (Urb->Request == USB_REQUEST_SET_FEATURE && Urb->Value == USBHUB_FEATURE_PORT_RESET)
    {
        This->Resets++;
        This->Reconnected = FALSE;
        This->Enabled = This->Powered && This->Attached;
    }
    if (Urb->Request == USB_REQUEST_CLEAR_FEATURE && Urb->Value == USBHUB_FEATURE_C_PORT_CONNECTION)
        This->Reconnected = FALSE;
    if (Urb->Request == USB_REQUEST_GET_STATUS)
    {
        Status->AsUlong32 = 0;
        Status->PortStatus.Usb20PortStatus.PortPower = This->Powered;
        Status->PortStatus.Usb20PortStatus.OverCurrent = This->Overcurrent;
        Status->PortStatus.Usb20PortStatus.CurrentConnectStatus = This->Powered && This->Attached;
        Status->PortStatus.Usb20PortStatus.PortEnabledDisabled = This->Enabled;
        Status->PortChange.Usb20PortChange.ConnectStatusChange = This->Reconnected;
        This->Reconnected |= This->IsLate;
        This->IsLate = FALSE;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI CreateDevice(PVOID Context, PUSB_DEVICE_HANDLE *Handle, PUSB_DEVICE_HANDLE HubHandle,
                                   USHORT Status, USHORT PortNumber);
static NTSTATUS NTAPI InitializeDevice(PVOID Context, PUSB_DEVICE_HANDLE Handle);
static NTSTATUS NTAPI GetDescriptors(PVOID Context, PUSB_DEVICE_HANDLE Handle, PUCHAR DeviceDescriptor,
                                     PULONG DeviceLength, PUCHAR ConfigDescriptor, PULONG ConfigLength);
static NTSTATUS NTAPI RemoveDevice(PVOID Context, PUSB_DEVICE_HANDLE Handle, ULONG Flags);
static NTSTATUS NTAPI RestoreDevice(PVOID Context, PUSB_DEVICE_HANDLE Old, PUSB_DEVICE_HANDLE New);

static NTSTATUS NTAPI RootHubNotification(PVOID Context, PVOID CallbackContext, PRH_INIT_CALLBACK Callback)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoOpenDeviceRegistryKey(PDEVICE_OBJECT DeviceObject, ULONG KeyType, ACCESS_MASK Access, PHANDLE Key)
{
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI USBD_GetPdoRegistryParameter(PDEVICE_OBJECT Pdo, PVOID Parameter, ULONG ParameterLength, PWCHAR KeyName,
                                            ULONG KeyNameLength)
{
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

static USB_INTERFACE_DESCRIPTOR HubInterface = { .bInterfaceClass = USB_DEVICE_CLASS_HUB, .bNumEndpoints = 1 };
static USBD_INTERFACE_INFORMATION HubPipes = { .NumberOfPipes = 1 };

static NTSTATUS NTAPI ExtendedHubInformation(PVOID Context, PDEVICE_OBJECT Pdo, PVOID Buffer, ULONG Length, PULONG Returned)
{
    return STATUS_NOT_SUPPORTED;
}

PUSB_INTERFACE_DESCRIPTOR NTAPI USBD_ParseConfigurationDescriptorEx(PUSB_CONFIGURATION_DESCRIPTOR Configuration, PVOID Start,
                                                                   LONG Number, LONG Alternate, LONG Class, LONG SubClass,
                                                                   LONG Protocol)
{
    return &HubInterface;
}

PURB NTAPI USBD_CreateConfigurationRequestEx(PUSB_CONFIGURATION_DESCRIPTOR Configuration, PUSBD_INTERFACE_LIST_ENTRY List)
{
    PURB Urb = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Urb), USB_HUB_TAG);

    memset(Urb, 0, sizeof(*Urb));
    Urb->UrbHeader.Function = URB_FUNCTION_SELECT_CONFIGURATION;
    List[0].Interface = &HubPipes;
    return Urb;
}

/* The serial number of a device behind the hub, one character long. Its PDO is in D3, so only the handle reaches it */
static NTSTATUS SerialNumberRequest(struct _URB_CONTROL_DESCRIPTOR_REQUEST *Get)
{
    ULONG Index = (ULONG)(((PUCHAR)Get->Hdr.UsbdDeviceHandle - (PUCHAR)Device) / sizeof(Device[0]));
    PUSHORT String = Get->TransferBuffer;

    HOST_CHECK(Index < PORTS && Get->Index == 3 && Get->LanguageId == 0x409);
    if (!Port[Index].Serial)
        return STATUS_DEVICE_DATA_ERROR;
    if (Get->TransferBufferLength > 4)
        Get->TransferBufferLength = 4;
    String[0] = (USB_STRING_DESCRIPTOR_TYPE << 8) | (Port[Index].Serial == 'L' ? 6 : 4);
    if (Get->TransferBufferLength > 2)
        String[1] = Port[Index].Serial == 'L' ? 'A' : Port[Index].Serial;
    return STATUS_SUCCESS;
}

/* What a hub answers when it is started */
static NTSTATUS HubRequest(PURB Urb)
{
    struct _URB_CONTROL_VENDOR_OR_CLASS_REQUEST *Class = (PVOID)Urb;
    struct _URB_CONTROL_DESCRIPTOR_REQUEST *Get = (PVOID)Urb;

    switch (Urb->UrbHeader.Function)
    {
        case URB_FUNCTION_CLASS_OTHER:
            return PortRequest(Class);

        case URB_FUNCTION_CLASS_DEVICE:
            if (Class->Request == USB_REQUEST_GET_DESCRIPTOR)
            {
                PUSB_HUB_DESCRIPTOR Hub = Class->TransferBuffer;

                Hub->bDescriptorLength = 9;
                Hub->bDescriptorType = USB_20_HUB_DESCRIPTOR_TYPE;
                Hub->bNumberOfPorts = PORTS;
            }
            return StartFails ? STATUS_DEVICE_DATA_ERROR : STATUS_SUCCESS;

        case URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE:
            if (Get->DescriptorType == USB_STRING_DESCRIPTOR_TYPE)
                return SerialNumberRequest(Get);
            if (Get->DescriptorType == USB_DEVICE_DESCRIPTOR_TYPE)
            {
                ((PUSB_DEVICE_DESCRIPTOR)Get->TransferBuffer)->bcdUSB = 0x200;
            }
            else
            {
                PUSB_CONFIGURATION_DESCRIPTOR Configuration = Get->TransferBuffer;

                Configuration->bLength = Configuration->wTotalLength = Get->TransferBufferLength = 9;
                Configuration->bDescriptorType = USB_CONFIGURATION_DESCRIPTOR_TYPE;
            }
            return STATUS_SUCCESS;

        case URB_FUNCTION_GET_STATUS_FROM_DEVICE:
            *(PUSHORT)Urb->UrbControlGetStatusRequest.TransferBuffer = USB_GETSTATUS_SELF_POWERED;
            return STATUS_SUCCESS;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS PnpRequest(PIO_STACK_LOCATION Stack)
{
    if (Stack->MinorFunction == IRP_MN_QUERY_INTERFACE &&
        Stack->Parameters.QueryInterface.Size == sizeof(USB_BUS_INTERFACE_HUB_V5))
    {
        PUSB_BUS_INTERFACE_HUB_V5 Bus = (PVOID)Stack->Parameters.QueryInterface.Interface;

        memset(Bus, 0, sizeof(*Bus));
        Bus->CreateUsbDevice = CreateDevice;
        Bus->InitializeUsbDevice = InitializeDevice;
        Bus->GetUsbDescriptors = GetDescriptors;
        Bus->RemoveUsbDevice = RemoveDevice;
        Bus->RestoreUsbDevice = RestoreDevice;
        Bus->RootHubInitNotification = RootHubNotification;
        Bus->GetExtendedHubInformation = ExtendedHubInformation;
    }
    return STATUS_SUCCESS;
}

static VOID NTAPI CancelHeld(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    IoReleaseCancelSpinLock(Irp->CancelIrql);
    HOST_CHECK(Irp == Held);
    Held = NULL;
    Irp->IoStatus.Status = STATUS_CANCELLED;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    IoFreeIrp(Irp);
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Code;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    if (Stack->MajorFunction == IRP_MJ_POWER)
    {
        HOST_CHECK(DeviceObject == &HubPdo && Stack->Parameters.Power.Type == SystemPowerState);
        Passed++;
        Woken = TRUE;
        return STATUS_PENDING;
    }
    if (Stack->Parameters.Others.Argument1 == &Hub.SCEWorkerUrb)
    {
        Transfers++;
        return STATUS_PENDING;
    }
    if (Stack->MajorFunction == IRP_MJ_PNP)
    {
        Irp->IoStatus.Status = Status = PnpRequest(Stack);
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }
    Code = Stack->Parameters.DeviceIoControl.IoControlCode;
    if (Code == IOCTL_INTERNAL_USB_GET_ROOTHUB_PDO)
        *(PDEVICE_OBJECT *)Stack->Parameters.Others.Argument1 = *(PDEVICE_OBJECT *)Stack->Parameters.Others.Argument2 = &HubPdo;
    if (Code == IOCTL_INTERNAL_USB_SUBMIT_URB && DeviceObject != &HubPdo && DeviceObject != &HubFdo)
        Status = STATUS_DEVICE_POWERED_OFF;
    else if (Code == IOCTL_INTERNAL_USB_SUBMIT_URB)
    {
        Status = HubRequest(Stack->Parameters.Others.Argument1);
        if (InTurns && !Self && HoldRequest && Requests == SwitchAt)
        {
            Held = Irp;
            IoMarkIrpPending(Irp);
            IoSetCancelRoutine(Irp, CancelHeld);
            StartEvent();
            return STATUS_PENDING;
        }
    }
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
    if (!Complete)
    {
        HostRunWorkItems();
        IoFreeIrp(Irp);
        return;
    }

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

/* A system request that the hub answers without a request of its own */
static VOID SendSystemPower(SYSTEM_POWER_STATE State)
{
    PIRP Irp = IoAllocateIrp(2, FALSE);
    PIO_STACK_LOCATION Stack;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = IRP_MN_SET_POWER;
    Stack->Parameters.Power.Type = SystemPowerState;
    Stack->Parameters.Power.State.SystemState = State;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Passed = 0;
    Woken = FALSE;
    Complete = NULL;
    HOST_CHECK_MSG(USBH_FdoPower(&Hub, Irp, IRP_MN_SET_POWER) == STATUS_PENDING && !Complete, "%s: not pending", Case);
    HostRunWorkItems();
    HOST_CHECK_MSG(Passed == 1 && Irp->IoStatus.Status == STATUS_SUCCESS, "%s: passed on %u times with status %x", Case, Passed,
                   (ULONG)Irp->IoStatus.Status);
    IoFreeIrp(Irp);
}

static NTSTATUS Pnp(UCHAR Minor)
{
    PIRP Irp = IoAllocateIrp(2, FALSE);
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = Minor;
    Status = USBH_FdoPnP(&Hub, Irp, Minor);
    IoFreeIrp(Irp);
    return Status;
}

static NTSTATUS StartHub(VOID)
{
    NTSTATUS Status;

    Starting = TRUE;
    Status = Pnp(IRP_MN_START_DEVICE);
    Starting = FALSE;
    Closed = 0;
    if (!NT_SUCCESS(Status))
        return Status;
    IoFreeIrp(Hub.SCEIrp);
    IoFreeIrp(Hub.ResetPortIrp);
    Hub.SCEIrp = Hub.ResetPortIrp = NULL;
    Hub.HubFlags = USBHUB_FDO_FLAG_DEVICE_STARTED | USBHUB_FDO_FLAG_WITEM_INIT | USBHUB_FDO_FLAG_DEVICE_STOPPING;
    return Status;
}

static VOID NewChild(ULONG Index)
{
    memset(&Child[Index], 0, sizeof(Child[Index]));
    ChildPdo[Index].DeviceExtension = &Child[Index];
    ChildPdo[Index].StackSize = 1;
    Child[Index].Common.SelfDevice = &ChildPdo[Index];
    Child[Index].HubExtension = &Hub;
    Child[Index].PortNumber = (USHORT)(Index + 1);
    Child[Index].CurrentPowerState.DeviceState = PowerDeviceD3;
    InitializeListHead(&Child[Index].PortPowerList);
    KeInitializeSpinLock(&Child[Index].PortPowerListSpinLock);
}

static VOID Start(const char *Name)
{
    PUSBHUB_PORT_DATA Data;
    ULONG Index;

    Case = Name;
    memset(Port, 0, sizeof(Port));
    StatusFails = InTurns = FALSE;
    Closed = Late = Requests = SwitchAt = Blocked = 0;
    NoMemory = RequestFails = 0;
    HubPdo.StackSize = 1;
    HubPdo.AttachedDevice = NULL;
    HOST_CHECK(USBH_AddDevice(&Driver, &HubPdo) == STATUS_SUCCESS);
    KeInitializeSpinLock(&Hub.CheckIdleSpinLock);
    for (Index = 0; Index < PORTS; Index++)
        Port[Index].Powered = TRUE;
    HOST_CHECK_MSG(StartHub() == STATUS_SUCCESS, "%s: the hub does not start", Case);
    Data = PortData = Hub.PortData;
    HOST_CHECK(Data != NULL && Hub.HubDescriptor->bNumberOfPorts == PORTS);
    for (Index = 0; Index < PORTS; Index++)
    {
        NewChild(Index);
        memset(&Port[Index], 0, sizeof(Port[Index]));
        Port[Index].Powered = TRUE;
        if (Index == PORTS - 1)
            continue;
        Child[Index].DeviceHandle = (PUSB_DEVICE_HANDLE)&Device[Index][0];
        Data[Index].DeviceObject = &ChildPdo[Index];
        Data[Index].ConnectionStatus = DeviceConnected;
        Data[Index].PortStatus.PortStatus.Usb20PortStatus.CurrentConnectStatus = 1;
        Port[Index].Attached = Port[Index].Enabled = TRUE;
    }
    Enumerations = Transfers = 0;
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

/* The enumeration as the hub runs it for the ports it lists as connected without a device */
static VOID Enumerate(VOID)
{
    ULONG Index;

    if (!(Hub.HubFlags & USBHUB_FDO_FLAG_DO_ENUMERATION) || (Hub.HubFlags & USBHUB_FDO_FLAG_DEVICE_FAILED))
        return;
    Hub.HubFlags &= ~USBHUB_FDO_FLAG_DO_ENUMERATION;
    for (Index = 0; Index < PORTS; Index++)
    {
        if (PortData[Index].DeviceObject || PortData[Index].ConnectionStatus != DeviceConnected)
            continue;
        if (NoMemory > 0 || StatusFails)
        {
            PortData[Index].ConnectionStatus = DeviceGeneralFailure;
            Hub.HubFlags |= USBHUB_FDO_FLAG_DEVICE_FAILED;
            return;
        }
        if (!Port[Index].Powered || !Port[Index].Attached || Port[Index].Broken)
        {
            Port[Index].Failures++;
            PortData[Index].ConnectionStatus = Port[Index].Broken ? DeviceFailedEnumeration : NoDeviceConnected;
            continue;
        }
        while (!IsListEmpty(&Hub.PdoList))
            RemoveHeadList(&Hub.PdoList);
        NewChild(Index);
        Port[Index].Enabled = TRUE;
        Child[Index].DeviceHandle = (PUSB_DEVICE_HANDLE)&Device[Index][0];
        PortData[Index].DeviceObject = &ChildPdo[Index];
    }
}

static VOID RetryOnce(VOID)
{
    HostExpireTimer(&Hub.RestoreRetryTimer);
    HostRunDpc(&Hub.RestoreRetryDpc);
    Retrying = TRUE;
    HostRunWorkItems();
    Retrying = FALSE;
    HOST_CHECK_MSG(KeReadStateSemaphore(&Hub.HubSemaphore) == 1 && KeReadStateSemaphore(&Hub.RestoreSemaphore) == 1 &&
                   KeReadStateSemaphore(&Hub.ResetDeviceSemaphore) == 1 && Hub.PendingRequestCount == 1,
                   "%s: the hub is held after a retry", Case);
}

static ULONG Retry(ULONG Limit)
{
    ULONGLONG Total = 0;
    ULONG Tries = 0;

    while (Tries < Limit && HostTimerSet(&Hub.RestoreRetryTimer))
    {
        HOST_CHECK_MSG((LONGLONG)Hub.RestoreRetryTimer.DueTime.QuadPart < 0, "%s: the pause is not relative", Case);
        Total += (ULONGLONG)-(LONGLONG)Hub.RestoreRetryTimer.DueTime.QuadPart / 10000;
        Tries++;
        RetryOnce();
        Enumerate();
    }
    HOST_CHECK_MSG(Tries <= 10 && Total <= 102300, "%s: %u retries over %llu ms", Case, Tries, (unsigned long long)Total);
    return Tries;
}

static BOOLEAN IsPending(ULONG Index)
{
    return PortData[Index].NeedsRestore;
}

/* Every device works, as it was or as a new one, and nothing is left to do */
static VOID CheckRecovered(VOID)
{
    ULONG Index;

    HOST_CHECK_MSG(!HostTimerSet(&Hub.RestoreRetryTimer) && !(Hub.HubFlags & USBHUB_FDO_FLAG_DEVICE_FAILED),
                   "%s: the hub is not done or marked as failed", Case);
    for (Index = 0; Index < PORTS; Index++)
    {
        HOST_CHECK_MSG(Port[Index].Powered && !IsPending(Index), "%s: port %u has no power or is not done", Case, Index + 1);
        if (Index < PORTS - 1)
            HOST_CHECK_MSG(PortData[Index].DeviceObject && Child[Index].DeviceHandle && Port[Index].Enabled,
                           "%s: the device of port %u stays dead", Case, Index + 1);
    }
}

static BOOLEAN IsAnyPending(VOID)
{
    ULONG Index;

    if (Hub.RestoreAll)
        return TRUE;
    for (Index = 0; Index < PORTS; Index++)
        if (IsPending(Index))
            return TRUE;
    return FALSE;
}

/* The retries ended without a result: the port stays marked, and a change on the hub starts them again */
static VOID CheckGivenUp(ULONG Tries)
{
    ULONG Index;

    HOST_CHECK_MSG(Tries == 10 && !HostTimerSet(&Hub.RestoreRetryTimer), "%s: given up after %u retries",
                   Case, Tries);
    for (Index = 0; Index < PORTS; Index++)
        Port[Index].Fails = 0;
    NoMemory = RequestFails = 0;
    USBH_ResumePortRestore(&Hub);
    HOST_CHECK_MSG(HostTimerSet(&Hub.RestoreRetryTimer), "%s: a change on the hub starts nothing", Case);
    Retry(100);
    CheckRecovered();
}

static VOID Sleep(BOOLEAN LosePower)
{
    SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
    HOST_CHECK_MSG(!HostTimerSet(&Hub.RestoreRetryTimer), "%s: a retry is due in the sleep", Case);
    LosePorts(LosePower);
}

/* A request that finds no memory, for the whole hub or for one port, at and beyond every limit */
static VOID TestShortages(VOID)
{
    static const LONG Counts[] = { 1, 4, 5, 9, 10, 11, 12, 40, 43, 44, 45, 87, 88, 89, 120, 400 };
    ULONG Lost, Count, Index, Tries;

    for (Lost = 0; Lost < 2; Lost++)
    {
        for (Count = 0; Count < RTL_NUMBER_OF(Counts); Count++)
        {
            Start("requests of the hub without memory");
            Sleep(Lost != 0);
            NoMemory = Counts[Count];
            SystemPower(PowerSystemWorking, STATUS_SUCCESS);
            if (Counts[Count] <= 44)
                CheckAlive();
            for (Index = 0; Index < PORTS - 1; Index++)
                HOST_CHECK_MSG(PortData[Index].DeviceObject, "%s: %d failures read as port %u being empty", Case,
                               Counts[Count], Index + 1);
            Tries = Retry(100);
            HOST_CHECK_MSG(Counts[Count] > 80 || !IsAnyPending(), "%s: %d failures end the retries", Case, Counts[Count]);
            if (!IsAnyPending())
                CheckRecovered();
            else
                CheckGivenUp(Tries);
        }
    }

    for (Count = 0; Count <= 60; Count++)
    {
        for (Index = 0; Index < PORTS; Index++)
        {
            ULONG Other;

            Start("requests of one port without memory");
            Sleep(TRUE);
            Port[Index].Fails = (LONG)Count;
            SystemPower(PowerSystemWorking, STATUS_SUCCESS);
            for (Other = 0; Other < PORTS - 1; Other++)
                if (Other != Index)
                    CheckRestored(Other, 1);
            HOST_CHECK_MSG(Port[PORTS - 1].Powered || Index == PORTS - 1, "%s: the empty port has no power", Case);
            Tries = Retry(100);
            HOST_CHECK_MSG(Count > (11 + 8) * 2 || !IsAnyPending(), "%s: %u failures end the retries", Case, Count);
            if (!IsAnyPending())
                CheckRecovered();
            else
                CheckGivenUp(Tries);
            for (Other = 0; Other < PORTS - 1; Other++)
                if (Other != Index)
                    CheckRestored(Other, 1);
        }
    }
}

static VOID PublishSerial(ULONG Index)
{
    PWCHAR Serial = ExAllocatePoolWithTag(PagedPool, 2 * sizeof(WCHAR), USB_HUB_TAG);

    Serial[0] = 'A';
    Serial[1] = 0;
    Child[Index].DeviceDescriptor.iSerialNumber = 3;
    Child[Index].SN_DescriptorLength = 2 * sizeof(WCHAR);
    Child[Index].SelectedLanguageId = 0x409;
    Child[Index].LanguageIdCached = TRUE;
    USBH_PublishSerialNumber(&Child[Index], Serial);
    Port[Index].Serial = 'A';
}

/* The device is the one of before the sleep, however often it was reset */
static VOID CheckSame(ULONG Index)
{
    HOST_CHECK_MSG(PortData[Index].DeviceObject == &ChildPdo[Index] && Child[Index].DeviceHandle && !Port[Index].Removes,
                   "%s: port %u lost its device", Case, Index + 1);
    HOST_CHECK_MSG(Port[Index].Enabled && Port[Index].Restores && !IsPending(Index), "%s: port %u is not set up", Case, Index + 1);
}

/* A moment without memory is no reason to take the devices for new ones */
static VOID TestShortageKeepsDevices(VOID)
{
    ULONG Fail, Index;
    LONG Left = -1;

    for (Fail = 0; Fail < 400 && Left < 0; Fail++)
    {
        Start("a moment without memory");
        PublishSerial(1);
        SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
        LosePorts(TRUE);
        FailAfter = (LONG)Fail;
        SystemPower(PowerSystemWorking, STATUS_SUCCESS);
        Left = FailAfter;
        FailAfter = -1;
        for (Index = 0; Index < PORTS - 1; Index++)
            CheckSame(Index);
        USBH_ReleaseSerialNumber(&Child[1]);
    }
    HOST_CHECK(Fail > 10 && Left >= 0);
}

/* A port whose device was given up is only done when the new device is there */
static VOID TestCycledPort(VOID)
{
    Start("a new device while another port has no memory");
    Sleep(TRUE);
    Port[1].Other = TRUE;
    Port[2].Fails = 4;
    SystemPower(PowerSystemWorking, STATUS_SUCCESS);
    CheckRestored(0, 1);
    CheckRestored(2, 1);
    HOST_CHECK_MSG(!PortData[1].DeviceObject && IsPending(1) && HostTimerSet(&Hub.RestoreRetryTimer),
                   "%s: the port counts as set up", Case);
    Enumerate();
    Retry(100);
    CheckRecovered();
}

static VOID QueryDevices(VOID)
{
    Removing = TRUE;
    USBH_EnumerateHubPorts(&Hub);
    Removing = FALSE;
}

/* A device that is slow to come back is not gone. The hub lists its devices, or sees the empty port, before the port is set up */
static VOID TestSlowDevice(VOID)
{
    USB_PORT_STATUS_AND_CHANGE Status;
    ULONG Index, Lost;

    for (Lost = 0; Lost < 8; Lost++)
    {
        BOOLEAN IsGone = Lost & 1, IsD3 = (Lost & 2) != 0, IsChange = (Lost & 4) != 0;

        Start(IsChange ? (IsGone ? "the hub sees an empty port, the device is gone" : "the hub sees an empty port, the device is slow") :
                         (IsGone ? "devices listed, one is gone" : "devices listed, one is slow"));
        for (Index = 0; IsD3 && Index < PORTS - 1; Index++)
            Child[Index].PortPdoFlags |= USBHUB_PDO_FLAG_POWER_D3;
        Sleep(TRUE);
        Port[1].Attached = FALSE;
        Port[1].Reconnected = TRUE;
        HoldWorker = TRUE;
        SystemPower(PowerSystemWorking, STATUS_SUCCESS);
        HoldWorker = FALSE;
        Removing = TRUE;
        if (IsChange)
        {
            HOST_CHECK(USBH_SyncGetPortStatus(&Hub, 2, &Status, sizeof(Status)) == STATUS_SUCCESS);
            HOST_CHECK(USBH_PortChangeHasConnect(&Status) && !USBH_PortStatusIsConnected(&Status));
            USBH_ProcessPortStateChange(&Hub, 2, &Status);
        }
        else
        {
            QueryDevices();
        }
        Removing = FALSE;
        for (Index = 0; Index < PORTS - 1; Index++)
            HOST_CHECK_MSG(PortData[Index].DeviceObject == &ChildPdo[Index] && !Port[Index].Removes,
                           "%s: port %u lost its device before the wake was done", Case, Index + 1);
        Port[1].Attached = !IsGone;
        HostRunWorkItems();
        CheckRestored(0, 1);
        CheckRestored(2, 1);
        if (!IsGone)
        {
            CheckRestored(1, 1);
            continue;
        }
        HOST_CHECK_MSG(Enumerations && !IsPending(1), "%s: nobody is told", Case);
        QueryDevices();
        HOST_CHECK_MSG(!PortData[1].DeviceObject && PortData[1].ConnectionStatus == NoDeviceConnected && Port[1].Removes == 1,
                       "%s: it is still listed", Case);
    }
}

/* The hub makes up a change when it has none to tell; the devices are still set up */
static VOID TestMadeUpChange(VOID)
{
    USB_PORT_STATUS_AND_CHANGE Status;
    ULONG Index;

    Start("a change that the hub made up");
    SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
    HoldWorker = TRUE;
    SystemPower(PowerSystemWorking, STATUS_SUCCESS);
    HoldWorker = FALSE;
    Removing = TRUE;
    for (Index = 0; Index < PORTS - 1; Index++)
    {
        HOST_CHECK(USBH_SyncGetPortStatus(&Hub, (USHORT)(Index + 1), &Status, sizeof(Status)) == STATUS_SUCCESS);
        HOST_CHECK(!Status.PortChange.AsUshort16);
        USBH_PortChangeMarkConnect(&Status);
        USBH_ProcessPortStateChange(&Hub, (USHORT)(Index + 1), &Status);
    }
    Removing = FALSE;
    HostRunWorkItems();
    for (Index = 0; Index < PORTS - 1; Index++)
        CheckRestored(Index, 0);
}

/* A device that attached again and could not be set up yet still needs it after the next sleep */
static VOID TestChangeOverTwoSleeps(VOID)
{
    USB_PORT_STATUS_AND_CHANGE Status;
    ULONG Index;

    Start("a second sleep before the ports are set up");
    SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
    for (Index = 0; Index < PORTS - 1; Index++)
        Port[Index].Reconnected = TRUE;
    HoldWorker = TRUE;
    SystemPower(PowerSystemWorking, STATUS_SUCCESS);
    HoldWorker = FALSE;
    Removing = TRUE;
    for (Index = 0; Index < PORTS - 1; Index++)
    {
        HOST_CHECK(USBH_SyncGetPortStatus(&Hub, (USHORT)(Index + 1), &Status, sizeof(Status)) == STATUS_SUCCESS);
        USBH_ProcessPortStateChange(&Hub, (USHORT)(Index + 1), &Status);
        HOST_CHECK(!Port[Index].Reconnected);
    }
    Removing = FALSE;
    NoMemory = MAXLONG;
    HostRunWorkItems();
    HOST_CHECK_MSG(IsAnyPending(), "%s: the ports are set up without memory", Case);
    NoMemory = 0;
    SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
    SystemPower(PowerSystemWorking, STATUS_SUCCESS);
    for (Index = 0; Index < PORTS - 1; Index++)
        CheckRestored(Index, 1);
}

/* Each way in which the retries end */
static VOID TestEnds(VOID)
{
    ULONG Index, Tries;
    LONG Fails;

    /* No memory for the hub's own power request on the way to sleep, or on the way back once or more often */
    for (Fails = 0; Fails <= 13; Fails++)
    {
        Start("the hub cannot follow into the sleep and back");
        if (!Fails)
        {
            RequestFails = 1;
            SendSystemPower(PowerSystemSleeping3);
            HOST_CHECK_MSG(Hub.CurrentPowerState.DeviceState == PowerDeviceD0, "%s: the hub sleeps", Case);
        }
        else
            SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
        LosePorts(TRUE);
        RequestFails = Fails;
        SendSystemPower(PowerSystemWorking);
        HOST_CHECK_MSG(Hub.SystemPowerState.SystemState == PowerSystemWorking, "%s: the hub still sleeps", Case);
        Tries = Retry(100);
        HOST_CHECK_MSG(Fails > 9 || !IsAnyPending(), "%s: %d failures end the retries", Case, Fails);
        if (IsAnyPending())
            CheckGivenUp(Tries);
        CheckRecovered();
        HOST_CHECK_MSG(Hub.CurrentPowerState.DeviceState == PowerDeviceD0, "%s: the hub has no power", Case);
        if (!Fails)
        {
            HOST_CHECK(!Tries);
            CheckRestored(0, 1);
        }
        Sleep(TRUE);
        SystemPower(PowerSystemWorking, STATUS_SUCCESS);
        CheckRecovered();
    }

    /* The change request failed too often while the controller was off */
    Start("the hub was given up in the sleep");
    RequestFails = 1;
    SendSystemPower(PowerSystemSleeping3);
    LosePorts(TRUE);
    Hub.HubFlags |= USBHUB_FDO_FLAG_DEVICE_FAILED;
    Hub.RequestErrors = 100;
    KeSetEvent(&Hub.StatusChangeEvent, 0, FALSE);
    Hub.SCEIrp = IoAllocateIrp(1, FALSE);
    SendSystemPower(PowerSystemWorking);
    CheckRecovered();
    HOST_CHECK_MSG(Transfers == 1 && !Hub.RequestErrors, "%s: %u requests for the changes of the hub", Case, Transfers);
    IoFreeIrp(Hub.SCEIrp);
    Hub.SCEIrp = NULL;

    Start("no memory at all");
    Sleep(TRUE);
    NoMemory = MAXLONG;
    SystemPower(PowerSystemWorking, STATUS_SUCCESS);
    HOST_CHECK_MSG(!Enumerations, "%s: a device is given up although the hub never answered", Case);
    Tries = Retry(100);
    HOST_CHECK_MSG(Tries == 10, "%s: %u retries", Case, Tries);
    for (Index = 0; Index < PORTS; Index++)
        HOST_CHECK_MSG(IsPending(Index) && (Index == PORTS - 1 || PortData[Index].DeviceObject),
                       "%s: port %u is forgotten", Case, Index + 1);
    NoMemory = 0;
    USBH_ResumePortRestore(&Hub);
    HOST_CHECK_MSG(HostTimerSet(&Hub.RestoreRetryTimer), "%s: a change on the hub starts nothing", Case);
    Tries = Retry(100);
    HOST_CHECK(Tries >= 1);
    CheckRecovered();
    USBH_ResumePortRestore(&Hub);
    HOST_CHECK_MSG(!HostTimerSet(&Hub.RestoreRetryTimer), "%s: a change starts a retry without need", Case);

    Start("the next sleep");
    Sleep(TRUE);
    NoMemory = MAXLONG;
    SystemPower(PowerSystemWorking, STATUS_SUCCESS);
    Retry(3);
    HOST_CHECK(HostTimerSet(&Hub.RestoreRetryTimer));
    Sleep(TRUE);
    USBH_ResumePortRestore(&Hub);
    HOST_CHECK_MSG(!HostTimerSet(&Hub.RestoreRetryTimer), "%s: a change starts a retry in the sleep", Case);
    NoMemory = 0;
    SystemPower(PowerSystemWorking, STATUS_SUCCESS);
    CheckRecovered();
    for (Index = 0; Index < PORTS - 1; Index++)
        CheckRestored(Index, 1);

    Start("a sleep while a retry is queued");
    Sleep(TRUE);
    NoMemory = 100;
    SystemPower(PowerSystemWorking, STATUS_SUCCESS);
    HostExpireTimer(&Hub.RestoreRetryTimer);
    HostRunDpc(&Hub.RestoreRetryDpc);
    NoMemory = 0;
    Sleep(TRUE);
    SystemPower(PowerSystemWorking, STATUS_SUCCESS);
    CheckRecovered();

    Start("the port is empty");
    Sleep(TRUE);
    Port[1].Attached = FALSE;
    NoMemory = 100;
    SystemPower(PowerSystemWorking, STATUS_SUCCESS);
    HOST_CHECK(PortData[1].DeviceObject != NULL);
    NoMemory = 0;
    Retry(100);
    HOST_CHECK_MSG(!PortData[1].DeviceObject && PortData[1].ConnectionStatus == NoDeviceConnected && !IsPending(1) &&
                   Port[1].Powered && Port[1].Removes == 1 && !HostTimerSet(&Hub.RestoreRetryTimer),
                   "%s: it is not done", Case);
    HOST_CHECK(PortData[0].DeviceObject && Port[0].Enabled && PortData[2].DeviceObject && Port[2].Enabled);

    Start("the port never gets power");
    Sleep(TRUE);
    Port[1].NoPower = TRUE;
    SystemPower(PowerSystemWorking, STATUS_SUCCESS);
    CheckRestored(0, 1);
    CheckRestored(2, 1);
    HOST_CHECK(PortData[1].DeviceObject && IsPending(1));
    Tries = Retry(100);
    HOST_CHECK_MSG(Port[1].PowerOns == 5 && Tries < 10 && !PortData[1].DeviceObject && !IsPending(1),
                   "%s: %u requests for power, %u retries", Case, Port[1].PowerOns, Tries);

    Start("overcurrent");
    Sleep(TRUE);
    Port[1].Overcurrent = Port[1].NoPower = TRUE;
    SystemPower(PowerSystemWorking, STATUS_SUCCESS);
    HOST_CHECK_MSG(!Port[1].PowerOns && !IsPending(1) && !HostTimerSet(&Hub.RestoreRetryTimer),
                   "%s: the port is switched on %u times", Case, Port[1].PowerOns);

    Start("a device that cannot be enumerated");
    Sleep(TRUE);
    Port[1].Other = Port[1].Broken = TRUE;
    SystemPower(PowerSystemWorking, STATUS_SUCCESS);
    Enumerate();
    Tries = Retry(100);
    HOST_CHECK_MSG(Port[1].Failures <= 5 && Tries < 10 && !IsPending(1), "%s: enumerated %u times, %u retries", Case,
                   Port[1].Failures, Tries);

    Start("the enumeration finds no memory");
    Sleep(TRUE);
    Port[1].Other = TRUE;
    SystemPower(PowerSystemWorking, STATUS_SUCCESS);
    NoMemory = MAXLONG;
    KeSetEvent(&Hub.StatusChangeEvent, 0, FALSE);
    Hub.SCEIrp = IoAllocateIrp(1, FALSE);
    Enumerate();
    HOST_CHECK(Hub.HubFlags & USBHUB_FDO_FLAG_DEVICE_FAILED);
    Retry(2);
    HOST_CHECK(!Transfers);
    NoMemory = 0;
    Retry(100);
    CheckRecovered();
    HOST_CHECK_MSG(Transfers == 1, "%s: %u requests for the changes of the hub", Case, Transfers);
    IoFreeIrp(Hub.SCEIrp);
    Hub.SCEIrp = NULL;

    Start("the system device");
    IoAcquireRemoveLock(&Hub.RestoreLock, NULL);
    IoReleaseRemoveLock(&Hub.RestoreLock, NULL);
    Child[1].SystemPathCount = 1;
    Sleep(TRUE);
    NoMemory = 100;
    SystemPower(PowerSystemWorking, STATUS_SUCCESS);
    NoMemory = 0;
    Retry(100);
    CheckRestored(1, 1);
    CheckRecovered();
    Child[1].SystemPathCount = 0;

    Start("the hub does not answer for a while");
    Sleep(TRUE);
    StatusFails = TRUE;
    SystemPower(PowerSystemWorking, STATUS_SUCCESS);
    HOST_CHECK_MSG(!Enumerations && PortData[0].DeviceObject && IsPending(0), "%s: its device is given up", Case);
    Retry(4);
    StatusFails = FALSE;
    Retry(100);
    CheckRecovered();
}

typedef enum { EventStop, EventStopStart, EventStopFailedStart, EventStopSleepStart, EventCancelStop, EventSurprise,
               EventRemove, EventSurpriseRemove, EventSleep, EventSleepNoPower, EventCount } EVENT_KIND;
typedef enum { MomentQueued, MomentRunning, MomentHeld, MomentHeldNoLimit, MomentDone } MOMENT;

static const char *const EventNames[] = { "stop", "stop and start", "stop and failed start", "stop, sleep and start", "query and cancel stop",
                                          "surprise removal", "removal", "surprise removal and removal", "sleep and wake",
                                          "sleep and wake without power" };
static EVENT_KIND EventKind;

/* From here on nobody may use the ports; a hub that is gone answers nothing any more */
static VOID Close(ULONG State)
{
    Closed = State;
    Late = 0;
}

static VOID RunEvent(VOID)
{
    BOOLEAN IsGone = EventKind == EventSurprise || EventKind == EventSurpriseRemove;

    if (IsGone)
    {
        StatusFails = TRUE;
        Pnp(IRP_MN_SURPRISE_REMOVAL);
        Close(2);
    }
    if (EventKind == EventRemove || EventKind == EventSurpriseRemove)
    {
        Pnp(IRP_MN_REMOVE_DEVICE);
        HOST_CHECK_MSG(Deleted, "%s: the hub is not deleted", Case);
        Close(2);
    }
    if (EventKind >= EventStop && EventKind <= EventStopSleepStart)
    {
        Pnp(IRP_MN_QUERY_STOP_DEVICE);
        Pnp(IRP_MN_STOP_DEVICE);
        Close(1);
        HOST_CHECK_MSG(!HostTimerSet(&Hub.RestoreRetryTimer), "%s: a retry is due after the stop", Case);
        USBH_ResumePortRestore(&Hub);
        HOST_CHECK_MSG(!HostTimerSet(&Hub.RestoreRetryTimer), "%s: a change starts a retry after the stop", Case);
    }
    if (EventKind == EventStopFailedStart)
    {
        StartFails = TRUE;
        HOST_CHECK(!NT_SUCCESS(StartHub()));
        StartFails = FALSE;
        Close(1);
    }
    if (EventKind == EventStopStart)
        StartHub();
    if (EventKind == EventCancelStop)
    {
        Pnp(IRP_MN_QUERY_STOP_DEVICE);
        Pnp(IRP_MN_CANCEL_STOP_DEVICE);
    }
}

static BOOLEAN RunCase(BOOLEAN IsAttached, BOOLEAN IsRetry, MOMENT Moment, EVENT_KIND Kind, ULONG At)
{
    BOOLEAN IsSleep = Kind == EventSleep || Kind == EventSleepNoPower, IsRemoved = Kind >= EventRemove && Kind <= EventSurpriseRemove;
    BOOLEAN IsClosed = Kind == EventStop || Kind == EventStopFailedStart || Kind == EventStopSleepStart || Kind == EventSurprise || IsRemoved;
    static char Name[200];
    ULONG Index;

    snprintf(Name, sizeof(Name), "%s worker %s at %u, %s", IsRetry ? "retry" : "first",
             Moment == MomentQueued ? "queued" : Moment == MomentRunning ? "running" : Moment == MomentHeld ? "held" :
             Moment == MomentHeldNoLimit ? "held without memory" : "done", At, EventNames[Kind]);
    Start(Name);
    Event = RunEvent;
    EventKind = Kind;
    EventDone = FALSE;
    Hub.ResetPortIrp = IoAllocateIrp(1, FALSE);
    SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
    LosePorts(TRUE);
    for (Index = 0; Index < PORTS; Index++)
        Port[Index].Attached &= IsAttached;
    if (IsRetry)
    {
        NoMemory = 100;
        SystemPower(PowerSystemWorking, STATUS_SUCCESS);
        NoMemory = 0;
        HOST_CHECK(HostTimerSet(&Hub.RestoreRetryTimer));
        HostExpireTimer(&Hub.RestoreRetryTimer);
        HostRunDpc(&Hub.RestoreRetryDpc);
        Passed = 0;
    }
    else
    {
        HoldWorker = TRUE;
        SystemPower(PowerSystemWorking, STATUS_SUCCESS);
        HoldWorker = FALSE;
    }
    HOST_CHECK(HostQueuedWorkItems() == 1);
    Removing = TRUE;
    Requests = EventAt = DevicesBefore = 0;
    if (Moment == MomentQueued)
    {
        RunEvent();
        HostRunWorkItems();
    }
    else
    {
        SwitchAt = Moment == MomentDone ? 0 : At;
        HoldRequest = Moment == MomentHeld || Moment == MomentHeldNoLimit;
        NoLimit = Moment == MomentHeldNoLimit;
        InTurns = Moment != MomentDone;
        Retrying = IsRetry;
        HostRunWorkItems();
        while (InTurns && !SwitchAt && !EventDone)
        {
            if (++Blocked > 2 && !ExpireRequest())
                HostFail("%s: the event never ends", Case);
            SwitchTurn();
            HostRunWorkItems();
        }
        Retrying = InTurns = HoldRequest = NoLimit = FALSE;
        if (Moment == MomentDone)
            RunEvent();
        else if (!EventDone)
        {
            HOST_CHECK_MSG(At > Requests, "%s: the event did not run", Case);
            Removing = FALSE;
            return FALSE;
        }
        HostRunWorkItems();
    }
    if (EventAt && Kind == EventStop)
        HOST_CHECK_MSG(Requests - EventAt <= (At <= PORTS ? 1 : 6), "%s: the stop waited for %u more requests", Case, Requests - EventAt);
    if (!IsAttached)
        LateDrops += CountDevices(DevicesBefore);
    if (!IsAttached)
    {
        Removing = FALSE;
        return TRUE;
    }
    if (IsClosed)
        HOST_CHECK_MSG(!Late, "%s: %u port requests after it returned", Case, Late);
    if (!IsRetry)
        HOST_CHECK_MSG(Passed == 1, "%s: the wake was passed on %u times", Case, Passed);
    HOST_CHECK_MSG(!HostQueuedWorkItems() && Hub.RestoreLock.Common.IoCount == !IsRemoved + HostTimerSet(&Hub.RestoreRetryTimer),
                   "%s: %u work items and %d references are left", Case, HostQueuedWorkItems(), (int)Hub.RestoreLock.Common.IoCount);
    HOST_CHECK_MSG(!IsClosed || !HostTimerSet(&Hub.RestoreRetryTimer), "%s: a retry is due", Case);
    if (IsRemoved || Kind == EventSurprise)
    {
        Removing = FALSE;
        return TRUE;
    }
    HOST_CHECK_MSG(KeReadStateSemaphore(&Hub.HubSemaphore) == 1 && KeReadStateSemaphore(&Hub.RestoreSemaphore) == 1 &&
                   KeReadStateSemaphore(&Hub.ResetDeviceSemaphore) == 1, "%s: the hub is held", Case);
    if (!IsClosed)
        Enumerate();
    if (Kind == EventStopSleepStart || IsSleep)
    {
        BOOLEAN IsStopped = Kind == EventStopSleepStart;

        Removing = FALSE;
        for (Index = 0; Index < PORTS; Index++)
            Port[Index].Removes = 0;
        if (IsStopped)
            SendSystemPower(PowerSystemSleeping3);
        else
            SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
        LosePorts(TRUE);
        if (IsStopped)
            SendSystemPower(PowerSystemWorking);
        else
            SystemPower(PowerSystemWorking, Kind == EventSleepNoPower ? STATUS_DEVICE_NOT_CONNECTED : STATUS_SUCCESS);
        Removing = TRUE;
        HOST_CHECK_MSG(!Late && !(IsStopped && HostTimerSet(&Hub.RestoreRetryTimer)), "%s: a stopped hub is used", Case);
    }
    if (IsClosed)
        HOST_CHECK(NT_SUCCESS(StartHub()));
    Retry(100);
    CheckRecovered();
    for (Index = 0; Index < PORTS; Index++)
        HOST_CHECK_MSG(Port[Index].Removes <= 1, "%s: port %u lost its device %u times", Case, Index + 1, Port[Index].Removes);
    Removing = FALSE;
    return TRUE;
}

/* Every way to end the use of the hub, at every moment of both workers */
static VOID TestTable(VOID)
{
    ULONG IsRetry, Moment, Kind, At, Cases = 0;

    for (IsRetry = 0; IsRetry < 2; IsRetry++)
    {
        for (Kind = 0; Kind < EventCount; Kind++)
        {
            for (Moment = MomentQueued; Moment <= MomentDone; Moment++)
            {
                if (Moment != MomentDone && Kind >= EventSleep)
                    continue;
                if (Moment == MomentQueued || Moment == MomentDone)
                {
                    RunCase(TRUE, IsRetry != 0, Moment, Kind, 0);
                    Cases++;
                    continue;
                }
                for (At = 1; RunCase(TRUE, IsRetry != 0, Moment, Kind, At); At++)
                    Cases++;
                HOST_CHECK_MSG(At > PORTS, "%s: only %u requests", Case, At - 1);
            }
        }
    }
    /* The first worker waits for each device that is unplugged; a stop ends the wait without a word on the device */
    LateDrops = 0;
    for (At = 1; RunCase(FALSE, FALSE, MomentRunning, EventStop, At); At++)
        Cases++;
    HOST_CHECK_MSG(At > 60 && LateDrops <= 2 * (PORTS - 1), "%u of %u stops lost a device that was waited for", LateDrops, At - 1);
    printf("usbhub_sleep: %u cases of an event during a restore\n", Cases);
}

int main(void)
{
    ULONG Index, Round, Lost, Memory = 0;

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

    /* A port of a SuperSpeed hub enables itself for a device that lost its state; only the change bit tells */
    for (Lost = 0; Lost < 4; Lost++)
    {
        Start(Lost == 0 ? "ports that enable themselves" : Lost == 3 ? "ports that enable themselves later" : Lost == 1 ? "the hub takes the change first" :
                          "the hub takes the change last");
        SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
        for (Index = 0; Index < PORTS - 1; Index++)
            Port[Index].Reconnected = !(Port[Index].IsLate = Lost == 3);
        HoldWorker = Lost == 1;
        SystemPower(PowerSystemWorking, STATUS_SUCCESS);
        HoldWorker = FALSE;
        for (Index = 0; (Lost == 1 || Lost == 2) && Index < PORTS - 1; Index++)
        {
            USB_PORT_STATUS_AND_CHANGE Status;

            Removing = TRUE;
            if (Lost == 2)
                Port[Index].Reconnected = TRUE;
            HOST_CHECK(USBH_SyncGetPortStatus(&Hub, (USHORT)(Index + 1), &Status, sizeof(Status)) == STATUS_SUCCESS);
            HOST_CHECK(USBH_PortChangeHasConnect(&Status));
            USBH_ProcessPortStateChange(&Hub, (USHORT)(Index + 1), &Status);
            Removing = FALSE;
        }
        if (Lost == 1)
            HostRunWorkItems();
        for (Index = 0; Index < PORTS - 1; Index++)
        {
            CheckRestored(Index, 1);
            HOST_CHECK_MSG(PortData[Index].ConnectionStatus == DeviceConnected && IsListEmpty(&Hub.PdoList),
                           "%s: port %u has its device twice", Case, Index + 1);
        }
        SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
        SystemPower(PowerSystemWorking, STATUS_SUCCESS);
        for (Index = 0; Index < PORTS - 1; Index++)
            CheckRestored(Index, 1);
    }

    /* Two devices of one model differ only in the serial number */
    for (Lost = 0; Lost < 5; Lost++)
    {
        PWCHAR Serial = ExAllocatePoolWithTag(PagedPool, 2 * sizeof(WCHAR), USB_HUB_TAG);

        Start(Lost == 0 ? "the same serial number" : Lost == 1 ? "another serial number" :
              Lost == 2 ? "no serial number any more" : Lost == 4 ? "a longer serial number" : "a serial number that the hub never had");
        Serial[0] = 'A';
        Serial[1] = 0;
        Child[1].DeviceDescriptor.iSerialNumber = 3;
        Child[1].SN_DescriptorLength = 2 * sizeof(WCHAR);
        Child[1].SelectedLanguageId = 0x409;
        Child[1].LanguageIdCached = TRUE;
        if (Lost != 3)
            USBH_PublishSerialNumber(&Child[1], Serial);
        Port[1].Serial = Lost == 0 ? 'A' : Lost == 2 ? 0 : Lost == 4 ? 'L' : 'B';
        SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
        LosePorts(TRUE);
        SystemPower(PowerSystemWorking, STATUS_SUCCESS);
        CheckRestored(0, 1);
        CheckRestored(2, 1);
        if (Lost == 0 || Lost == 3)
            CheckRestored(1, 1);
        else
            HOST_CHECK_MSG(!PortData[1].DeviceObject && !Child[1].SerialNumber && Port[1].Removes == 1 && Enumerations &&
                           PortData[1].ConnectionStatus == DeviceConnected, "%s: it is taken for the old device", Case);
        if (Child[1].SerialNumber)
            USBH_ReleaseSerialNumber(&Child[1]);
    }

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

    for (Lost = 10; Lost <= 11; Lost++)
    {
        Start(Lost == 10 ? "ten failed requests" : "eleven failed requests");
        SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
        LosePorts(TRUE);
        NoMemory = (LONG)Lost;
        SystemPower(PowerSystemWorking, STATUS_SUCCESS);
        HOST_CHECK(NoMemory == 0);
        CheckAlive();
        for (Index = 0; Index < PORTS - 1; Index++)
            CheckRestored(Index, 1);
    }

    TestTable();
    TestShortages();
    TestShortageKeepsDevices();
    TestCycledPort();
    TestSlowDevice();
    TestMadeUpChange();
    TestChangeOverTwoSleeps();
    TestEnds();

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

    /* The hub is removed in its sleep, while its wake waits for a worker, or while a retry is due or queued */
    for (Lost = 0; Lost < 4; Lost++)
    {
        Start(Lost == 0 ? "hub removed in its sleep" : Lost == 1 ? "hub removed while it wakes" :
              Lost == 2 ? "hub removed before a retry" : "hub removed while a retry is queued");
        for (Index = 0; Index < PORTS; Index++)
            PortData[Index].DeviceObject = NULL;
        Hub.ResetPortIrp = IoAllocateIrp(1, FALSE);
        SystemPower(PowerSystemSleeping3, STATUS_SUCCESS);
        LosePorts(TRUE);
        HoldWorker = Lost == 1;
        if (Lost > 1)
            NoMemory = MAXLONG;
        if (Lost)
            SystemPower(PowerSystemWorking, STATUS_SUCCESS);
        HoldWorker = FALSE;
        if (Lost > 1)
            HOST_CHECK(HostTimerSet(&Hub.RestoreRetryTimer));
        if (Lost == 3)
        {
            HostExpireTimer(&Hub.RestoreRetryTimer);
            HostRunDpc(&Hub.RestoreRetryDpc);
        }
        Removing = TRUE;
        Pnp(IRP_MN_REMOVE_DEVICE);
        HOST_CHECK_MSG(Deleted && (!Lost || Passed == 1), "%s: the wake was passed on %u times", Case, Passed);
        HostRunWorkItems();
        HOST_CHECK_MSG(!HostTimerSet(&Hub.RestoreRetryTimer), "%s: a retry is still due", Case);
        Removing = FALSE;
    }

    /* A hub without memory for its wake is not added */
    for (Lost = 0; Lost < 2; Lost++)
    {
        HubPdo.AttachedDevice = NULL;
        HostPoolFailAfter = (LONG)Lost;
        HOST_CHECK(USBH_AddDevice(&Driver, &HubPdo) == STATUS_INSUFFICIENT_RESOURCES && Deleted && !HubPdo.AttachedDevice);
    }
    HostPoolFailAfter = -1;
    return HOST_CHECK_DONE();
}
