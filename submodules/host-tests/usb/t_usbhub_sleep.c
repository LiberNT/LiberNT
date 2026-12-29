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

typedef struct { BOOLEAN Powered, Attached, Enabled, Other, NoPower, Overcurrent, Broken; ULONG Resets, Restores, Removes, PowerOns, Failures; LONG Fails; } PORT;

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
static ULONG Passed, Enumerations, Transfers;
static LONG RequestFails;
static BOOLEAN Woken, StatusFails, Deleted, HoldWorker, Removing, Retrying;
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
    HOST_CHECK_MSG(!Woken || Removing || Retrying, "%s: port %u is used after the wake was passed on", Case, Urb->Index);
    if (StatusFails)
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
        This->Enabled = This->Powered && This->Attached;
    }
    if (Urb->Request == USB_REQUEST_GET_STATUS)
    {
        Status->AsUlong32 = 0;
        Status->PortStatus.Usb20PortStatus.PortPower = This->Powered;
        Status->PortStatus.Usb20PortStatus.OverCurrent = This->Overcurrent;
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
    if (Stack->Parameters.Others.Argument1 == &Hub.SCEWorkerUrb)
    {
        Transfers++;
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

static VOID Start(const char *Name)
{
    ULONG Index;

    Case = Name;
    memset(PortData, 0, sizeof(PortData));
    memset(Child, 0, sizeof(Child));
    memset(Port, 0, sizeof(Port));
    StatusFails = FALSE;
    Enumerations = Transfers = 0;
    NoMemory = RequestFails = 0;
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
    KeInitializeEvent(&Hub.StatusChangeEvent, NotificationEvent, FALSE);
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
        Port[Index].Enabled = TRUE;
        Child[Index].DeviceHandle = (PUSB_DEVICE_HANDLE)&Device[Index][0];
        PortData[Index].DeviceObject = &ChildPdo[Index];
        while (!IsListEmpty(&Hub.PdoList))
            RemoveHeadList(&Hub.PdoList);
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

    Start("the hub stops");
    Sleep(TRUE);
    NoMemory = MAXLONG;
    SystemPower(PowerSystemWorking, STATUS_SUCCESS);
    USBH_StopPortRestore(&Hub);
    HOST_CHECK(!HostTimerSet(&Hub.RestoreRetryTimer) && !Hub.RestoreRetryActive);
    USBH_ResumePortRestore(&Hub);
    HOST_CHECK(!HostTimerSet(&Hub.RestoreRetryTimer));
    USBH_StopPortRestore(&Hub);

    Start("a retry is queued when the hub stops");
    Sleep(TRUE);
    NoMemory = 100;
    SystemPower(PowerSystemWorking, STATUS_SUCCESS);
    HostExpireTimer(&Hub.RestoreRetryTimer);
    HostRunDpc(&Hub.RestoreRetryDpc);
    USBH_StopPortRestore(&Hub);
    Index = (ULONG)NoMemory;
    HostRunWorkItems();
    HOST_CHECK_MSG((ULONG)NoMemory == Index && !Hub.RestoreRetryActive && !HostTimerSet(&Hub.RestoreRetryTimer),
                   "%s: the retry still uses the ports", Case);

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

    TestShortages();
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
        Hub.PortData = ExAllocatePoolWithTag(NonPagedPool, sizeof(PortData), USB_HUB_TAG);
        memset(Hub.PortData, 0, sizeof(PortData));
        Hub.HubDescriptor = ExAllocatePoolWithTag(NonPagedPool, sizeof(Descriptor), USB_HUB_TAG);
        *Hub.HubDescriptor = Descriptor;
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
        RemoveIrp = IoAllocateIrp(2, FALSE);
        IoSetNextIrpStackLocation(RemoveIrp);
        IoGetCurrentIrpStackLocation(RemoveIrp)->MajorFunction = IRP_MJ_PNP;
        IoGetCurrentIrpStackLocation(RemoveIrp)->MinorFunction = IRP_MN_REMOVE_DEVICE;
        USBH_FdoRemoveDevice(&Hub, RemoveIrp);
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
