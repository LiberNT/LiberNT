/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     USB drivers keep a configuration descriptor only when its total length fits what they read
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "drivers/bluetooth/bthusb/usb.c"
#include <hostrt.h>
#include "usbdescmodel.h"

static ULONG Parsed;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag) { (void)PoolType; (void)Tag; return Allocate((ULONG)NumberOfBytes); }
VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag) { (void)Tag; Release(P); }

PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG IoControlCode, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer, ULONG InputBufferLength,
                                         PVOID OutputBuffer, ULONG OutputBufferLength, BOOLEAN InternalDeviceIoControl, PRKEVENT Event,
                                         PIO_STATUS_BLOCK IoStatusBlock)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);

    (void)DeviceObject; (void)InputBuffer; (void)InputBufferLength; (void)OutputBuffer; (void)OutputBufferLength;
    HOST_CHECK(IoControlCode == IOCTL_INTERNAL_USB_SUBMIT_URB && InternalDeviceIoControl);
    Stack->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    Stack->Parameters.DeviceIoControl.IoControlCode = IoControlCode;
    Irp->UserEvent = Event;
    Irp->UserIosb = IoStatusBlock;
    return Irp;
}

/* The lower driver answers a descriptor request and nothing else */
NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PURB Urb = IoGetNextIrpStackLocation(Irp)->Parameters.Others.Argument1;
    NTSTATUS Status = STATUS_NOT_SUPPORTED;

    (void)DeviceObject;
    if (Urb->UrbHeader.Function == URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE)
        Status = AnswerUrb(Urb);
    Irp->UserIosb->Status = Status;
    free(Irp);
    return Status;
}

/* Parsing is where the kept descriptor is first read through */
PUSB_INTERFACE_DESCRIPTOR NTAPI USBD_ParseConfigurationDescriptorEx(PUSB_CONFIGURATION_DESCRIPTOR ConfigurationDescriptor, PVOID StartPosition,
                                                                   LONG InterfaceNumber, LONG AlternateSetting, LONG InterfaceClass,
                                                                   LONG InterfaceSubClass, LONG InterfaceProtocol)
{
    (void)StartPosition; (void)InterfaceNumber; (void)AlternateSetting; (void)InterfaceClass; (void)InterfaceSubClass; (void)InterfaceProtocol;
    Parsed++;
    HOST_CHECK_MSG(ConfigurationDescriptor->wTotalLength <= Allocated(ConfigurationDescriptor) &&
                   ConfigurationDescriptor->wTotalLength >= sizeof(USB_CONFIGURATION_DESCRIPTOR),
                   "%s: parses a total length of %u in %u bytes", Scenario, ConfigurationDescriptor->wTotalLength, Allocated(ConfigurationDescriptor));
    return NULL;
}

int main(void)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        static BTHUSB_DEVICE Dev;
        static DEVICE_OBJECT Lower;
        NTSTATUS Status;

        RtlZeroMemory(&Dev, sizeof(Dev));
        Dev.LowerDeviceObject = &Lower;
        Start(i);
        Parsed = 0;
        Status = BthUsbConfigure(&Dev);
        if (Cases[i].Good)
            HOST_CHECK_MSG(Parsed != 0, "%s: refused (%#x)", Scenario, (ULONG)Status);
        else
            HOST_CHECK_MSG(Status == STATUS_DEVICE_DATA_ERROR && Dev.ConfigurationDescriptor == NULL, "%s: status %#x", Scenario, (ULONG)Status);
        Release(Dev.ConfigurationDescriptor);
    }
    return HOST_CHECK_DONE();
}
