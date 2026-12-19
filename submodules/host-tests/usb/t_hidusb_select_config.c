/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     hidusb fails a configuration whose interface information cannot be recorded
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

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
