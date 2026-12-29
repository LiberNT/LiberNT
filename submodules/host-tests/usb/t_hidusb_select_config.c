/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     hidusb fails a configuration whose interface information cannot be recorded
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifdef TEST_WINUSB_POWER
#include <ntddk.h>
#include <hostrt.h>
#include <stdlib.h>

static BOOLEAN Awake, Passed, FailWake, FailFirstWake, FailIssue;
static ULONG Requests, Accesses;

#include "drivers/usb/winusb/pipe.c"
#define WinUsbSubmitUrbSync WinUsbRealSync
#include "drivers/usb/winusb/pnp.c"
#undef WinUsbSubmitUrbSync
#include "drivers/usb/winusb/winusb.c"

static NTSTATUS NTAPI Remove(PDEVICE_OBJECT Object, PIRP Irp)
{
    HOST_CHECK(IoGetCurrentIrpStackLocation(Irp)->MinorFunction == IRP_MN_REMOVE_DEVICE);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static PIRP Packet(PDEVICE_OBJECT Object, UCHAR Major)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Stack->DeviceObject = Object;
    Stack->MajorFunction = Major;
    if (Major == IRP_MJ_POWER)
        Stack->MinorFunction = IRP_MN_SET_POWER;
    return Irp;
}

static NTSTATUS NTAPI BusPower(PDEVICE_OBJECT Object, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    KIRQL Old = HostIrql;
    NTSTATUS Status = STATUS_SUCCESS;

    HOST_CHECK(!(Object->Flags & DO_POWER_PAGABLE) || Old == PASSIVE_LEVEL);
    if (Stack->Parameters.Power.Type == SystemPowerState)
        Passed = TRUE;
    else if (FailWake && Stack->Parameters.Power.State.DeviceState == PowerDeviceD0)
        Status = STATUS_DEVICE_REMOVED;
    else
        Awake = Stack->Parameters.Power.State.DeviceState == PowerDeviceD0;
    Irp->IoStatus.Status = Status;
    HostIrql = DISPATCH_LEVEL;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    HostIrql = Old;
    return Status;
}

POWER_STATE NTAPI PoSetPowerState(PDEVICE_OBJECT Object, POWER_STATE_TYPE Type, POWER_STATE State)
{
    HOST_CHECK(Type == DevicePowerState && (State.DeviceState != PowerDeviceD0 || Awake));
    HOST_CHECK(State.DeviceState == PowerDeviceD0 || HostIrql == PASSIVE_LEVEL);
    return State;
}

NTSTATUS NTAPI PoRequestPowerIrp(PDEVICE_OBJECT Object, UCHAR Minor, POWER_STATE State,
                                 PREQUEST_POWER_COMPLETE Done, PVOID Context, PIRP *Out)
{
    PIRP Irp;
    PIO_STACK_LOCATION Stack;
    KIRQL Old = HostIrql;

    Requests++;
    HOST_CHECK(Passed && Minor == IRP_MN_SET_POWER && !Out);
    if (FailIssue || (FailFirstWake && Requests == 1))
        return STATUS_INSUFFICIENT_RESOURCES;
    Irp = Packet(Object, IRP_MJ_POWER);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->Parameters.Power.Type = DevicePowerState;
    Stack->Parameters.Power.State = State;
    HostIrql = (Object->Flags & DO_POWER_PAGABLE) ? PASSIVE_LEVEL : DISPATCH_LEVEL;
    WinUsbDispatchPower(Object, Irp);
    HostIrql = PASSIVE_LEVEL;
    HostRunWorkItems();
    HOST_CHECK(Irp->CurrentLocation == 3 && ((PIRP)Context)->CurrentLocation == 2);
    HostIrql = Old;
    Done(Object, Minor, State, Context, &Irp->IoStatus);
    free(Irp);
    return STATUS_PENDING;
}

static void SystemSet(PDEVICE_OBJECT Object, SYSTEM_POWER_STATE State)
{
    PIRP Irp = Packet(Object, IRP_MJ_POWER);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Requests = 0;
    Passed = FALSE;
    Stack->Parameters.Power.Type = SystemPowerState;
    Stack->Parameters.Power.State.SystemState = State;
    HostIrql = (Object->Flags & DO_POWER_PAGABLE) ? PASSIVE_LEVEL : DISPATCH_LEVEL;
    WinUsbDispatchPower(Object, Irp);
    HostIrql = PASSIVE_LEVEL;
    HostRunWorkItems();
    ULONG Expected = State == PowerSystemWorking && (FailFirstWake || FailIssue) ? 2 : 1;
    HOST_CHECK(Passed && Requests == Expected);
    HOST_CHECK(Irp->CurrentLocation == 3 && Irp->IoStatus.Status == STATUS_SUCCESS);
    if (State == PowerSystemSleeping3 && FailIssue)
        HOST_CHECK(Awake); /* The bus never received D3. */
    else
        HOST_CHECK(Awake == (State == PowerSystemWorking && !FailIssue && !FailWake));
    Awake = State == PowerSystemWorking && !FailIssue && !FailWake;
    free(Irp);
}

static USBD_PIPE_HANDLE Reset;

NTSTATUS WinUsbSubmitUrbSync(PWINUSB_DEVICE Device, PURB Urb)
{
    HOST_CHECK(Awake && HostIrql == PASSIVE_LEVEL);
    HOST_CHECK(Urb->UrbHeader.Function == URB_FUNCTION_SYNC_RESET_PIPE_AND_CLEAR_STALL);
    Accesses++;
    Reset = Urb->UrbPipeRequest.PipeHandle;
    return STATUS_SUCCESS;
}

static NTSTATUS ResetRequest(PDEVICE_OBJECT Object)
{
    PIRP Irp = Packet(Object, IRP_MJ_DEVICE_CONTROL);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    LNT_WINUSB_PIPE_REQUEST Request = {0};
    Request.PipeId = 0x02;
    Irp->AssociatedIrp.SystemBuffer = &Request;
    Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(Request);
    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_LNT_WINUSB_RESET_PIPE;
    NTSTATUS Status = WinUsbDispatchDeviceControl(Object, Irp);
    HOST_CHECK(Irp->CurrentLocation == 3);
    free(Irp);
    return Status;
}

static ULONG Transfers;

static NTSTATUS NTAPI BusTransfer(PDEVICE_OBJECT Object, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PURB Urb = Stack->Parameters.Others.Argument1;

    HOST_CHECK(Awake && Accesses == 1 && Reset == Urb->UrbBulkOrInterruptTransfer.PipeHandle);
    HOST_CHECK(Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_INTERNAL_USB_SUBMIT_URB);
    HOST_CHECK(Urb->UrbHeader.Function == URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER);
    HOST_CHECK(Urb->UrbBulkOrInterruptTransfer.TransferFlags & USBD_TRANSFER_DIRECTION_IN);
    HOST_CHECK(Urb->UrbBulkOrInterruptTransfer.TransferBufferLength == 64);
    Transfers++;
    *(PUCHAR)Urb->UrbBulkOrInterruptTransfer.TransferBuffer = 0x5a;
    Urb->UrbBulkOrInterruptTransfer.TransferBufferLength = 1;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static void SuspendedTransfers(PDEVICE_OBJECT Object, PWINUSB_PIPE Pipe)
{
    LNT_WINUSB_PIPE_REQUEST Request = {0};
    UCHAR Byte = 0;
    PIRP Irp;
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;

    Transfers = 0;
    /* Cancel the write in D3, then let the read complete on resume. */
    for (LONG i = 1; i >= 0; i--)
    {
        Irp = Packet(Object, IRP_MJ_DEVICE_CONTROL);
        Stack = IoGetCurrentIrpStackLocation(Irp);
        Request.PipeId = Pipe[i].EndpointAddress;
        Irp->AssociatedIrp.SystemBuffer = &Request;
        Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(Request);
        Stack->Parameters.DeviceIoControl.OutputBufferLength = sizeof(Byte);
        Stack->Parameters.DeviceIoControl.IoControlCode = i ? IOCTL_LNT_WINUSB_WRITE_PIPE : IOCTL_LNT_WINUSB_READ_PIPE;
        HOST_CHECK(IoAllocateMdl(&Byte, sizeof(Byte), FALSE, FALSE, Irp) != NULL);
        MmBuildMdlForNonPagedPool(Irp->MdlAddress);

        Status = WinUsbDispatchDeviceControl(Object, Irp);
        HOST_CHECK(Status == STATUS_PENDING && Irp->CurrentLocation == 2);
        HOST_CHECK(!IsListEmpty(&Pipe[i].Queue) && !Pipe[i].Active && Irp->CancelRoutine);
        HOST_CHECK(!Accesses && !Transfers && !Byte);
        if (i && Status == STATUS_PENDING)
        {
            HOST_CHECK(IoCancelIrp(Irp));
            HOST_CHECK(Irp->CurrentLocation == 3 && Irp->IoStatus.Status == STATUS_CANCELLED);
        }
        else if (!i)
        {
            SystemSet(Object, PowerSystemWorking);
            if (FailIssue || FailWake)
            {
                HOST_CHECK(!Transfers && !Byte);
                HOST_CHECK(Irp->CurrentLocation == 3 && Irp->IoStatus.Status == STATUS_DEVICE_NOT_READY);
                HOST_CHECK(!Irp->IoStatus.Information);
            }
            else
            {
                HOST_CHECK(Transfers == 1 && Byte == 0x5a);
                HOST_CHECK(Irp->CurrentLocation == 3 && Irp->IoStatus.Status == STATUS_SUCCESS);
                HOST_CHECK(Irp->IoStatus.Information == 1);
            }
            if (Irp->CurrentLocation == 2)
                IoCancelIrp(Irp);
        }
        HOST_CHECK(IsListEmpty(&Pipe[i].Queue) && !Pipe[i].Active && !Irp->CancelRoutine);
        IoFreeMdl(Irp->MdlAddress);
        free(Irp);
    }
}

static void Cycle(ULONG Flags)
{
    DRIVER_OBJECT Driver = {0}, Bus = {0};
    DEVICE_OBJECT Lower = {0};
    PDEVICE_OBJECT Object;
    PWINUSB_DEVICE Device;

    Awake = TRUE;
    Accesses = 0;
    Lower.DriverObject = &Bus;
    Lower.StackSize = 1;
    Lower.Flags = Flags;
    Bus.MajorFunction[IRP_MJ_POWER] = BusPower;
    Bus.MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = BusTransfer;
    HOST_CHECK(WinUsbAddDevice(&Driver, &Lower) == STATUS_SUCCESS);
    Object = Driver.DeviceObject;
    if (!Object)
        return;
    HOST_CHECK((Object->Flags & DO_POWER_PAGABLE) == Flags);
    Device = Object->DeviceExtension;
    Device->Started = TRUE;
    PWINUSB_PIPE Pipe = Device->Interfaces[0].Pipes;
    Device->InterfaceCount = 1;
    Device->Interfaces[0].PipeCount = 2;
    for (ULONG i = 0; i < 2; i++)
    {
        Pipe[i].Handle = (USBD_PIPE_HANDLE)&Pipe[i];
        Pipe[i].EndpointAddress = i ? 0x02 : 0x81;
        Pipe[i].MaximumPacketSize = 64;
        Pipe[i].Type = UsbdPipeTypeBulk;
        Pipe[i].Halted = i || Flags != 0;
        InitializeListHead(&Pipe[i].Queue);
        InitializeListHead(&Pipe[i].ActiveList);
    }
    Pipe[0].ResetPipeOnResume = TRUE;
    SystemSet(Object, PowerSystemSleeping3);
    NTSTATUS Status = ResetRequest(Object);
    HOST_CHECK(Status == STATUS_DEVICE_NOT_READY && !Accesses);
    /* Only a suspended device can keep the test transfers pending. */
    if (Status == STATUS_DEVICE_NOT_READY && !Accesses)
        SuspendedTransfers(Object, Pipe);
    else
        SystemSet(Object, PowerSystemWorking);
    HOST_CHECK(Accesses == 1 && Reset == Pipe[0].Handle);
    HOST_CHECK(!Pipe[0].Halted && Pipe[1].Halted);
    HOST_CHECK(ResetRequest(Object) == STATUS_SUCCESS && Reset == Pipe[1].Handle);
    SystemSet(Object, PowerSystemSleeping3);
    FailIssue = TRUE;
    SystemSet(Object, PowerSystemWorking);
    FailIssue = FALSE;
    FailWake = TRUE;
    SystemSet(Object, PowerSystemWorking);
    FailWake = FALSE;
    SystemSet(Object, PowerSystemWorking);
    HOST_CHECK(Accesses == 3 && Reset == Pipe[0].Handle);

    /* The device still sleeps even when no D3 IRP reaches the bus. */
    FailIssue = TRUE;
    SystemSet(Object, PowerSystemSleeping3);
    FailIssue = FALSE;
    HOST_CHECK(ResetRequest(Object) == STATUS_DEVICE_NOT_READY && Accesses == 3);
    SystemSet(Object, PowerSystemWorking);
    HOST_CHECK(Accesses == 4 && Reset == Pipe[0].Handle);
    for (ULONG Attempt = 0; Attempt < 3; Attempt++)
    {
        SystemSet(Object, PowerSystemSleeping3);
        Accesses = 0;
        NTSTATUS Probe = ResetRequest(Object);
        HOST_CHECK(Probe == STATUS_DEVICE_NOT_READY && !Accesses);
        if (Probe != STATUS_DEVICE_NOT_READY || Accesses)
        {
            SystemSet(Object, PowerSystemWorking);
            continue;
        }
        FailFirstWake = Attempt == 0;
        FailIssue = Attempt == 1;
        FailWake = Attempt == 2;
        SuspendedTransfers(Object, Pipe);
        HOST_CHECK(!HostQueuedWorkItems() && Accesses == (Attempt == 0));
        FailFirstWake = FailIssue = FailWake = FALSE;
        if (Attempt)
            SystemSet(Object, PowerSystemWorking);
        HOST_CHECK(Accesses == 1 && Reset == Pipe[0].Handle);
    }
    SystemSet(Object, PowerSystemSleeping3);
    HOST_CHECK(Device->RemoveLock.Common.IoCount == 1);
    PIRP Irp = Packet(Object, IRP_MJ_PNP);
    IoGetCurrentIrpStackLocation(Irp)->MinorFunction = IRP_MN_REMOVE_DEVICE;
    Bus.MajorFunction[IRP_MJ_PNP] = Remove;
    HOST_CHECK(WinUsbDispatchPnp(Object, Irp) == STATUS_SUCCESS);
    HOST_CHECK(!Lower.AttachedDevice && !Driver.DeviceObject && Irp->CurrentLocation == 3);
    free(Irp);
    HOST_CHECK(!HostQueuedWorkItems() && HostPoolAllocations == HostPoolFrees);
}

int main(void)
{
    Cycle(0);
    Cycle(DO_POWER_PAGABLE);
    return HOST_CHECK_DONE();
}

#else

#include "drivers/hid/hidusb/hidusb.c"
#include <hostrt.h>
#include <stdlib.h>

static USB_INTERFACE_DESCRIPTOR Hid = { sizeof(USB_INTERFACE_DESCRIPTOR), USB_INTERFACE_DESCRIPTOR_TYPE, 0, 0, 1,
                                        USB_DEVICE_CLASS_HUMAN_INTERFACE };
static BOOLEAN FailInterfaceCopy;

PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG IoControlCode, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer,
                                         ULONG InputBufferLength, PVOID OutputBuffer, ULONG OutputBufferLength,
                                         BOOLEAN InternalDeviceIoControl, PRKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);

    Stack->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    Stack->Parameters.DeviceIoControl.IoControlCode = IoControlCode;
    Irp->UserEvent = Event;
    Irp->UserIosb = IoStatusBlock;
    return Irp;
}

/* The lower driver selects the configuration and opens one pipe */
NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);
    PURB Urb = Stack->Parameters.Others.Argument1;

    Urb->UrbSelectConfiguration.ConfigurationHandle = (USBD_CONFIGURATION_HANDLE)0x1000;
    Urb->UrbSelectConfiguration.Interface.Pipes[0].PipeHandle = (USBD_PIPE_HANDLE)0xABCD;
    Urb->UrbHeader.Status = USBD_STATUS_SUCCESS;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    if (Irp->UserIosb)
        Irp->UserIosb->Status = STATUS_SUCCESS;
    return STATUS_SUCCESS;
}

PUSB_INTERFACE_DESCRIPTOR NTAPI USBD_ParseConfigurationDescriptorEx(PUSB_CONFIGURATION_DESCRIPTOR ConfigurationDescriptor,
                                                                   PVOID StartPosition, LONG InterfaceNumber,
                                                                   LONG AlternateSetting, LONG InterfaceClass,
                                                                   LONG InterfaceSubClass, LONG InterfaceProtocol)
{
    return &Hid;
}

PURB NTAPI USBD_CreateConfigurationRequestEx(PUSB_CONFIGURATION_DESCRIPTOR ConfigurationDescriptor,
                                             PUSBD_INTERFACE_LIST_ENTRY InterfaceList)
{
    PURB Urb = calloc(1, sizeof(URB));

    Urb->UrbHeader.Length = sizeof(struct _URB_SELECT_CONFIGURATION);
    Urb->UrbHeader.Function = URB_FUNCTION_SELECT_CONFIGURATION;
    Urb->UrbSelectConfiguration.Interface.Length = sizeof(USBD_INTERFACE_INFORMATION);
    InterfaceList[0].Interface = &Urb->UrbSelectConfiguration.Interface;
    return Urb;
}

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    return FailInterfaceCopy && Tag == HIDUSB_TAG ? NULL : calloc(1, NumberOfBytes);
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
}

VOID NTAPI ExFreePool(PVOID P)
{
}

int main(void)
{
    static HID_USB_DEVICE_EXTENSION Usb;
    static HID_DEVICE_EXTENSION Extension;
    static DEVICE_OBJECT Device;
    NTSTATUS Status;

    Usb.ConfigurationDescriptor = (PUSB_CONFIGURATION_DESCRIPTOR)&Hid;
    Extension.MiniDeviceExtension = &Usb;
    Device.DeviceExtension = &Extension;
    Status = Hid_SelectConfiguration(&Device);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Usb.ConfigurationActive == 1 && Usb.InterfaceInfo &&
                   Usb.InterfaceInfo->Pipes[0].PipeHandle == (USBD_PIPE_HANDLE)0xABCD,
                   "a selected configuration was not recorded");
    RtlZeroMemory(&Usb, sizeof(Usb));
    Usb.ConfigurationDescriptor = (PUSB_CONFIGURATION_DESCRIPTOR)&Hid;
    FailInterfaceCopy = TRUE;
    Status = Hid_SelectConfiguration(&Device);
    HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES && Usb.ConfigurationActive == 0,
                   "a configuration whose interface could not be recorded was reported as selected");
    return HOST_CHECK_DONE();
}

#endif
