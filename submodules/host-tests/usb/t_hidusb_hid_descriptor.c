/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     hidusb finds the HID descriptor of its interface and refuses a device without one
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "drivers/hid/hidusb/hidusb.c"
#include <hostrt.h>

static UCHAR Device[256];
static ULONG DeviceLength;
static ULONG Selected;

PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG IoControlCode, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer, ULONG InputBufferLength,
                                         PVOID OutputBuffer, ULONG OutputBufferLength, BOOLEAN InternalDeviceIoControl, PRKEVENT Event,
                                         PIO_STATUS_BLOCK IoStatusBlock)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);

    (void)DeviceObject; (void)InputBuffer; (void)InputBufferLength; (void)OutputBuffer; (void)OutputBufferLength; (void)InternalDeviceIoControl;
    Stack->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    Stack->Parameters.DeviceIoControl.IoControlCode = IoControlCode;
    Irp->UserEvent = Event;
    Irp->UserIosb = IoStatusBlock;
    return Irp;
}

/* The lower driver: descriptors come from the device bytes, a configuration is selected, class requests succeed */
static NTSTATUS AnswerUrb(PURB Urb)
{
    switch (Urb->UrbHeader.Function)
    {
        case URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE:
        {
            struct _URB_CONTROL_DESCRIPTOR_REQUEST *Request = &Urb->UrbControlDescriptorRequest;
            ULONG Copy;

            if (Request->DescriptorType == USB_DEVICE_DESCRIPTOR_TYPE)
            {
                RtlZeroMemory(Request->TransferBuffer, Request->TransferBufferLength);
                ((PUCHAR)Request->TransferBuffer)[0] = 18;
                ((PUCHAR)Request->TransferBuffer)[1] = USB_DEVICE_DESCRIPTOR_TYPE;
                Request->TransferBufferLength = min(Request->TransferBufferLength, 18);
                break;
            }
            Copy = min(Request->TransferBufferLength, DeviceLength);
            RtlCopyMemory(Request->TransferBuffer, Device, Copy);
            Request->TransferBufferLength = Copy;
            break;
        }
        case URB_FUNCTION_SELECT_CONFIGURATION:
            Selected++;
            Urb->UrbSelectConfiguration.ConfigurationHandle = (USBD_CONFIGURATION_HANDLE)1;
            break;
        default:
            break;
    }
    Urb->UrbHeader.Status = USBD_STATUS_SUCCESS;
    return STATUS_SUCCESS;
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);
    NTSTATUS Status = STATUS_NOT_SUPPORTED;

    (void)DeviceObject;
    if (Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_INTERNAL_USB_SUBMIT_URB)
        Status = AnswerUrb(Stack->Parameters.Others.Argument1);
    Irp->IoStatus.Status = Status;
    if (Irp->UserIosb)
        Irp->UserIosb->Status = Status;
    return Status;
}

/* The usbd library walks the configuration for the first interface of the class asked for */
PUSB_INTERFACE_DESCRIPTOR NTAPI USBD_ParseConfigurationDescriptorEx(PUSB_CONFIGURATION_DESCRIPTOR ConfigurationDescriptor, PVOID StartPosition,
                                                                   LONG InterfaceNumber, LONG AlternateSetting, LONG InterfaceClass,
                                                                   LONG InterfaceSubClass, LONG InterfaceProtocol)
{
    PUCHAR p = StartPosition, e = (PUCHAR)ConfigurationDescriptor + ConfigurationDescriptor->wTotalLength;

    (void)InterfaceNumber; (void)AlternateSetting; (void)InterfaceSubClass; (void)InterfaceProtocol;
    while (p + 2 <= e && p[0] >= 2 && p + p[0] <= e)
    {
        if (p[1] == USB_INTERFACE_DESCRIPTOR_TYPE && p[0] >= 9 && (InterfaceClass == -1 || p[5] == InterfaceClass))
            return (PUSB_INTERFACE_DESCRIPTOR)p;
        p += p[0];
    }
    return NULL;
}

PURB NTAPI USBD_CreateConfigurationRequestEx(PUSB_CONFIGURATION_DESCRIPTOR ConfigurationDescriptor, PUSBD_INTERFACE_LIST_ENTRY InterfaceList)
{
    ULONG Size = sizeof(struct _URB_SELECT_CONFIGURATION);
    PURB Urb = ExAllocatePoolZero(NonPagedPool, Size, 'tseT');

    (void)InterfaceList;
    Urb->UrbHeader.Length = (USHORT)Size;
    Urb->UrbHeader.Function = URB_FUNCTION_SELECT_CONFIGURATION;
    Urb->UrbSelectConfiguration.ConfigurationDescriptor = ConfigurationDescriptor;
    Urb->UrbSelectConfiguration.Interface.Length = sizeof(USBD_INTERFACE_INFORMATION);
    InterfaceList[0].Interface = &Urb->UrbSelectConfiguration.Interface;
    return Urb;
}

/* Pool blocks hold stale copies of the device's bytes: a read past what the device sent looks like valid data */
PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    PUCHAR Block = malloc(NumberOfBytes + 64);

    (void)PoolType; (void)Tag;
    RtlCopyMemory(Block, Device, min(NumberOfBytes + 64, sizeof(Device)));
    return Block;
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag) { (void)Tag; free(P); }

static ULONG Put(ULONG Offset, const UCHAR *Data, ULONG Length)
{
    RtlCopyMemory(Device + Offset, Data, Length);
    return Offset + Length;
}

static VOID Run(PCSTR Name, const UCHAR *Tail, ULONG TailLength, ULONG Hidden, ULONG Transferred, BOOLEAN Good, ULONG HidOffset)
{
    static const UCHAR Interface[9] = { 9, USB_INTERFACE_DESCRIPTOR_TYPE, 0, 0, 1, USB_DEVICE_CLASS_HUMAN_INTERFACE, 1, 1, 0 };
    static HID_USB_DEVICE_EXTENSION Usb;
    static HID_DEVICE_EXTENSION Hid;
    static DEVICE_OBJECT Object, Lower;
    PUSB_CONFIGURATION_DESCRIPTOR Config = (PUSB_CONFIGURATION_DESCRIPTOR)Device;
    ULONG Offset;
    NTSTATUS Status;

    RtlZeroMemory(&Usb, sizeof(Usb));
    RtlZeroMemory(&Hid, sizeof(Hid));
    Hid.MiniDeviceExtension = &Usb;
    Hid.NextDeviceObject = &Lower;
    Object.DeviceExtension = &Hid;
    RtlZeroMemory(Device, sizeof(Device));
    Config->bLength = 9;
    Config->bDescriptorType = USB_CONFIGURATION_DESCRIPTOR_TYPE;
    Config->bNumInterfaces = 1;
    Offset = Put(9, Interface, sizeof(Interface));
    Offset = Put(Offset, Tail, TailLength);
    Config->wTotalLength = (USHORT)(Offset - Hidden);
    DeviceLength = Transferred ? Transferred : Config->wTotalLength;
    Selected = 0;

    Status = Hid_PnpStart(&Object);
    if (Good)
    {
        HOST_CHECK_MSG(NT_SUCCESS(Status) && Selected == 1, "%s: status %#x, %u configurations selected", Name, (ULONG)Status, Selected);
        HOST_CHECK_MSG(Usb.HidDescriptor == (PHID_DESCRIPTOR)((PUCHAR)Usb.ConfigurationDescriptor + HidOffset), "%s: HID descriptor at the wrong place", Name);
    }
    else
    {
        HOST_CHECK_MSG(!NT_SUCCESS(Status) && Selected == 0, "%s: status %#x, %u configurations selected", Name, (ULONG)Status, Selected);
    }
}

int main(void)
{
    static const UCHAR One[] = { 9, 0x21, 0x11, 0x01, 0, 1, 0x22, 0x40, 0x00, 7, 5, 0x81, 3, 8, 0, 10 };
    static const UCHAR Two[] = { 12, 0x21, 0x11, 0x01, 0, 2, 0x22, 0x40, 0x00, 0x23, 0x10, 0x00, 7, 5, 0x81, 3, 8, 0, 10 };
    static const UCHAR Vendor[] = { 4, 0x41, 0, 0, 9, 0x21, 0x11, 0x01, 0, 1, 0x22, 0x40, 0x00, 7, 5, 0x81, 3, 8, 0, 10 };
    static const UCHAR None[] = { 7, 5, 0x81, 3, 8, 0, 10 };
    static const UCHAR NoReport[] = { 9, 0x21, 0x11, 0x01, 0, 0, 0x22, 0x40, 0x00, 7, 5, 0x81, 3, 8, 0, 10 };
    static const UCHAR Short[] = { 7, 0x21, 0x11, 0x01, 0, 1, 0x22, 7, 5, 0x81, 3, 8, 0, 10 };

    Run("one class descriptor", One, sizeof(One), 0, 0, TRUE, 18);
    Run("two class descriptors", Two, sizeof(Two), 0, 0, TRUE, 18);
    Run("vendor descriptor first", Vendor, sizeof(Vendor), 0, 0, TRUE, 22);
    Run("no HID descriptor", None, sizeof(None), 0, 0, FALSE, 0);
    Run("no report descriptor", NoReport, sizeof(NoReport), 0, 0, FALSE, 0);
    Run("HID descriptor too short", Short, sizeof(Short), 0, 0, FALSE, 0);
    /* The configuration ends inside the HID descriptor; the rest of it follows in the device's memory */
    Run("HID descriptor past the end", One, sizeof(One), sizeof(One) - 5, 0, FALSE, 0);
    /* The device sends the HID descriptor whole, but not all the configuration it announced */
    Run("total length past the transfer", One, sizeof(One), 0, 27, FALSE, 0);
    return HOST_CHECK_DONE();
}
