/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A device in the boot or paging path that leaves its port in a reset is held for 60 seconds
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbhub/usbhub.h"
#include "drivers/usb/usbhub/pnp.c"
#include "drivers/usb/usbhub/usbhub.c"
#include "drivers/usb/usbhub/reattach.c"
#include <hostrt.h>

#define SECONDS(Count) ((ULONGLONG)(Count) * 10000000)
#define NEVER          MAXULONGLONG

static USBHUB_FDO_EXTENSION Hub;
static USBHUB_PORT_DATA Port;
static USBHUB_PORT_PDO_EXTENSION Child;
static USB_HUB_DESCRIPTOR Descriptor = { .bNumberOfPorts = 1, .bDescriptorType = USB_20_HUB_DESCRIPTOR_TYPE };
static DEVICE_OBJECT HubFdo, HubPdo, ChildPdo;
static ULONGLONG AwayFor, BackAt;
static ULONG Resets, Restores, ParentNotices;
static int OldDevice, NewDevice;

static BOOLEAN Attached(VOID)
{
    return KeQueryInterruptTime() >= BackAt;
}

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

PIRP NTAPI IoBuildSynchronousFsdRequest(ULONG MajorFunction, PDEVICE_OBJECT DeviceObject, PVOID Buffer, ULONG Length,
                                        PLARGE_INTEGER StartingOffset, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    PIRP Irp = IoAllocateIrp(DeviceObject->StackSize, FALSE);

    IoGetNextIrpStackLocation(Irp)->MajorFunction = (UCHAR)MajorFunction;
    Irp->UserEvent = Event;
    Irp->UserIosb = IoStatusBlock;
    return Irp;
}

VOID NTAPI IoInvalidateDeviceRelations(PDEVICE_OBJECT DeviceObject, DEVICE_RELATION_TYPE Type)
{
}

/* A wait with a limit runs out on the simulated clock */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode,
                                     BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;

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

/* The first reset of the port makes the device leave it for AwayFor */
NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack;
    struct _URB_CONTROL_VENDOR_OR_CLASS_REQUEST *Urb;
    PUSB_PORT_STATUS_AND_CHANGE Status;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    if (Stack->MajorFunction == IRP_MJ_PNP)
    {
        if (Stack->MinorFunction == IRP_MN_DEVICE_USAGE_NOTIFICATION)
            ParentNotices++;
    }
    else if (Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_INTERNAL_USB_SUBMIT_URB)
    {
        Urb = Stack->Parameters.Others.Argument1;
        if (Urb->Request == USB_REQUEST_SET_FEATURE && Urb->Value == USBHUB_FEATURE_PORT_RESET && Resets++ == 0)
            BackAt = AwayFor == NEVER ? NEVER : KeQueryInterruptTime() + AwayFor;
        if (Urb->Request == USB_REQUEST_GET_STATUS)
        {
            Status = Urb->TransferBuffer;
            Status->PortStatus.AsUshort16 = 0;
            if (Attached())
            {
                Status->PortStatus.Usb20PortStatus.CurrentConnectStatus = 1;
                Status->PortStatus.Usb20PortStatus.PortEnabledDisabled = 1;
            }
        }
    }
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI CreateDevice(PVOID Context, PUSB_DEVICE_HANDLE *Handle, PUSB_DEVICE_HANDLE HubHandle,
                                   USHORT Status, USHORT PortNumber)
{
    *Handle = (PUSB_DEVICE_HANDLE)&NewDevice;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI InitializeDevice(PVOID Context, PUSB_DEVICE_HANDLE Handle)
{
    return Attached() ? STATUS_SUCCESS : STATUS_DEVICE_NOT_CONNECTED;
}

static NTSTATUS NTAPI GetDescriptors(PVOID Context, PUSB_DEVICE_HANDLE Handle, PUCHAR DeviceDescriptor,
                                     PULONG DeviceLength, PUCHAR ConfigDescriptor, PULONG ConfigLength)
{
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI RemoveDevice(PVOID Context, PUSB_DEVICE_HANDLE Handle, ULONG Flags)
{
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI RestoreDevice(PVOID Context, PUSB_DEVICE_HANDLE Old, PUSB_DEVICE_HANDLE New)
{
    Restores++;
    return Old == (PUSB_DEVICE_HANDLE)&OldDevice && New == (PUSB_DEVICE_HANDLE)&NewDevice ? STATUS_SUCCESS
                                                                                          : STATUS_NO_SUCH_DEVICE;
}

static VOID Announce(DEVICE_USAGE_NOTIFICATION_TYPE Type, BOOLEAN InPath)
{
    PIRP Irp = IoAllocateIrp(1, FALSE);
    BOOLEAN Complete = FALSE;
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = IRP_MN_DEVICE_USAGE_NOTIFICATION;
    Stack->Parameters.UsageNotification.Type = Type;
    Stack->Parameters.UsageNotification.InPath = InPath;
    Status = USBH_PdoPnP(&Child, Irp, IRP_MN_DEVICE_USAGE_NOTIFICATION, &Complete);
    HOST_CHECK_MSG(NT_SUCCESS(Status) && Complete, "usage %d was answered 0x%08x", Type, Status);
    IoFreeIrp(Irp);
}

static VOID Reset(const char *Name, ULONGLONG Away, BOOLEAN Kept, ULONG AtMost)
{
    ULONGLONG Start = KeQueryInterruptTime();
    NTSTATUS Status;
    ULONG Took;

    AwayFor = Away;
    BackAt = 0;
    Resets = Restores = 0;
    Child.DeviceHandle = (PUSB_DEVICE_HANDLE)&OldDevice;
    Child.PortPdoFlags = 0;

    Status = USBH_ResetDevice(&Hub, 1, TRUE, FALSE);

    Took = (ULONG)((KeQueryInterruptTime() - Start) / 10000000);
    HOST_CHECK_MSG(NT_SUCCESS(Status) == Kept, "%s: the reset ended with 0x%08x after %u s", Name, Status, Took);
    HOST_CHECK_MSG(Restores == (Kept ? 1u : 0u), "%s: the device was restored %u times", Name, Restores);
    HOST_CHECK_MSG(Child.DeviceHandle == (PUSB_DEVICE_HANDLE)(Kept ? &NewDevice : &OldDevice),
                   "%s: the port holds handle %p", Name, Child.DeviceHandle);
    HOST_CHECK_MSG(Took <= AtMost, "%s: the reset took %u s", Name, Took);
    HOST_CHECK_MSG(Hub.PendingRequestCount == 1 && KeReadStateSemaphore(&Hub.ResetDeviceSemaphore) == 1 &&
                   KeReadStateSemaphore(&Hub.HubPortSemaphore) == 1, "%s: the hub is still held", Name);
}

int main(void)
{
    HubFdo.DeviceExtension = &Hub;
    HubFdo.StackSize = 1;
    HubPdo.StackSize = 1;
    Hub.Common.SelfDevice = &HubFdo;
    Hub.LowerDevice = &HubPdo;
    Hub.LowerPDO = &HubPdo;
    Hub.PendingRequestCount = 1;
    Hub.PortData = &Port;
    Hub.HubDescriptor = &Descriptor;
    Hub.BusInterface.CreateUsbDevice = CreateDevice;
    Hub.BusInterface.InitializeUsbDevice = InitializeDevice;
    Hub.BusInterface.GetUsbDescriptors = GetDescriptors;
    Hub.BusInterface.RemoveUsbDevice = RemoveDevice;
    Hub.BusInterface.RestoreUsbDevice = RestoreDevice;
    KeInitializeSemaphore(&Hub.ResetDeviceSemaphore, 1, 1);
    KeInitializeSemaphore(&Hub.HubPortSemaphore, 1, 1);
    KeInitializeEvent(&Hub.PendingRequestEvent, NotificationEvent, FALSE);
    KeInitializeSpinLock(&Hub.RelationsWorkerSpinLock);
    InitializeListHead(&Hub.PdoList);
    ChildPdo.DeviceExtension = &Child;
    Child.Common.SelfDevice = &ChildPdo;
    Child.HubExtension = &Hub;
    Child.PortNumber = 1;
    Port.DeviceObject = &ChildPdo;
    Port.ConnectionStatus = DeviceConnected;

    Reset("data disk, 1 s", SECONDS(1), TRUE, 5);
    Reset("data disk, 10 s", SECONDS(10), FALSE, 5);

    Announce(DeviceUsageTypeBoot, TRUE);
    HOST_CHECK_MSG(ParentNotices == 1, "the hub's parent was told %u times", ParentNotices);
    Reset("boot disk, 1 s", SECONDS(1), TRUE, 5);
    Reset("boot disk, 10 s", SECONDS(10), TRUE, 15);
    Reset("boot disk, 55 s", SECONDS(55), TRUE, 60);
    Reset("boot disk, never", NEVER, FALSE, 65);

    Announce(DeviceUsageTypePaging, TRUE);
    Announce(DeviceUsageTypeBoot, FALSE);
    Reset("paging disk, 10 s", SECONDS(10), TRUE, 15);
    Announce(DeviceUsageTypePaging, FALSE);
    Reset("data disk again, 10 s", SECONDS(10), FALSE, 5);
    return HOST_CHECK_DONE();
}
