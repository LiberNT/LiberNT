/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Port data of a hub whose descriptor is read or cannot be read
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbhub/usbhub.c"
#include <hostrt.h>

static USBHUB_FDO_EXTENSION Hub;
static DEVICE_OBJECT HubFdo, LowerDevice;
static UCHAR AnswerPorts;
static NTSTATUS Answer;
static ULONG Requests;

PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG IoControlCode, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer,
                                         ULONG InputBufferLength, PVOID OutputBuffer, ULONG OutputBufferLength,
                                         BOOLEAN InternalDeviceIoControl, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    static UCHAR Buffer[sizeof(IRP) + sizeof(IO_STACK_LOCATION)];
    PIRP Irp = (PIRP)Buffer;

    HostInitializeIrp(Irp, sizeof(Buffer), 1);
    Irp->UserEvent = Event;
    Irp->UserIosb = IoStatusBlock;
    return Irp;
}

/* A failed request can still have moved a descriptor into the buffer */
NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PURB Urb = IoGetNextIrpStackLocation(Irp)->Parameters.Others.Argument1;
    PUSB_HUB_DESCRIPTOR Descriptor = Urb->UrbControlVendorClassRequest.TransferBuffer;
    NTSTATUS Status = Answer;

    Requests++;
    HOST_CHECK(Urb->UrbControlVendorClassRequest.TransferBufferLength >= sizeof(*Descriptor));
    if (AnswerPorts)
    {
        Descriptor->bDescriptorLength = sizeof(*Descriptor);
        Descriptor->bDescriptorType = USB_20_HUB_DESCRIPTOR_TYPE;
        Descriptor->bNumberOfPorts = AnswerPorts;
    }
    Urb->UrbHeader.Status = NT_SUCCESS(Status) ? USBD_STATUS_SUCCESS : USBD_STATUS_STALL_PID;
    IoSetNextIrpStackLocation(Irp);
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static NTSTATUS Read(UCHAR Ports, NTSTATUS Status, LONG *Kept)
{
    LONG Before = HostPoolAllocations - HostPoolFrees;
    NTSTATUS Result;

    AnswerPorts = Ports;
    Answer = Status;
    Requests = 0;
    Result = USBH_SyncGetHubDescriptor(&Hub);
    *Kept = (LONG)(HostPoolAllocations - HostPoolFrees) - Before;
    return Result;
}

static NTSTATUS USB_BUSIFFN NoExtendedInfo(PVOID BusContext, PDEVICE_OBJECT Pdo, PVOID Buffer, ULONG Length, PULONG Returned)
{
    return STATUS_NOT_SUPPORTED;
}

static VOID NewHub(VOID)
{
    memset(&Hub, 0, sizeof(Hub));
    HubFdo.DeviceExtension = &Hub;
    LowerDevice.StackSize = 1;
    Hub.Common.SelfDevice = &HubFdo;
    Hub.LowerDevice = &LowerDevice;
    Hub.BusInterface.GetExtendedHubInformation = NoExtendedInfo;
    Hub.HubDeviceDescriptor.bcdUSB = 0x0200;
}

int main(void)
{
    static USBHUB_PORT_DATA Old[4];
    NTSTATUS Status;
    LONG Kept;

    NewHub();
    Status = Read(4, STATUS_SUCCESS, &Kept);
    HOST_CHECK(Status == STATUS_SUCCESS && Requests == 1);
    HOST_CHECK(Hub.HubDescriptor && Hub.HubDescriptor->bNumberOfPorts == 4);
    HOST_CHECK(Hub.PortData && Hub.PortData[3].ConnectionStatus == NoDeviceConnected);
    HOST_CHECK(Kept == 2);

    NewHub();
    Status = Read(4, STATUS_IO_DEVICE_ERROR, &Kept);
    HOST_CHECK_MSG(!NT_SUCCESS(Status) && Status != STATUS_INSUFFICIENT_RESOURCES, "a failed read gave 0x%08x", (unsigned)Status);
    HOST_CHECK(!Hub.HubDescriptor && !Hub.PortData);
    HOST_CHECK_MSG(Kept == 0, "a failed read kept %d allocations", (int)Kept);

    NewHub();
    Status = Read(0, STATUS_IO_DEVICE_ERROR, &Kept);
    HOST_CHECK_MSG(!NT_SUCCESS(Status) && Status != STATUS_INSUFFICIENT_RESOURCES, "a hub that does not answer gave 0x%08x",
                   (unsigned)Status);
    HOST_CHECK(Kept == 0);

    NewHub();
    Old[2].DeviceObject = &HubFdo;
    Old[2].ConnectionStatus = DeviceConnected;
    Old[2].PortStatus.AsUlong32 = 0x12345678;
    Hub.PortData = Old;
    Status = Read(4, STATUS_IO_DEVICE_ERROR, &Kept);
    HOST_CHECK(!NT_SUCCESS(Status) && Hub.PortData == Old && Kept == 0);
    HOST_CHECK_MSG(Old[2].PortStatus.AsUlong32 == 0x12345678, "the port data of a restarted hub was reset by a failed read");
    return HOST_CHECK_DONE();
}
