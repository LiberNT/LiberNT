/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A reusable USB Audio capture URB keeps the geometry usbport can submit
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbaudio/pin.c"
#include "drivers/usb/usbport/iso.c"
#include <hostrt.h>

#ifdef ExAllocatePoolWithTag
#undef ExAllocatePoolWithTag
#endif

#define CAPTURE_PIPE_HANDLE ((USBD_PIPE_HANDLE)(ULONG_PTR)0xC0DE)
#define WRONG_PIPE_HANDLE   ((USBD_PIPE_HANDLE)(ULONG_PTR)0xBAD0)
#define TEST_MAX_PACKET     192
#define WRONG_MAX_PACKET    8

int main(void)
{
    static DEVICE_OBJECT LowerDevice;
    static DEVICE_EXTENSION DeviceExtension;
    static PIN_CONTEXT PinContext;
    static KSPIN Pin;
    static UCHAR InterfaceInfoStorage[GET_USBD_INTERFACE_SIZE(2)];
    static UCHAR TransferBuffer[TEST_MAX_PACKET * PACKET_COUNT];
    PUSBD_INTERFACE_INFORMATION InterfaceInfo = (PUSBD_INTERFACE_INFORMATION)InterfaceInfoStorage;
    PUSBPORT_ISO_BLOCK IsoBlock;
    USBPORT_TRANSFER Transfer;
    PURB Urb;
    PIRP Irp;
    USBD_STATUS UsbStatus;
    ULONG Index;
    ULONG ExpectedEnd;
    BOOLEAN GeometryValid = TRUE;

    LowerDevice.StackSize = 4;
    InterfaceInfo->NumberOfPipes = 2;
    InterfaceInfo->Pipes[0].PipeHandle = WRONG_PIPE_HANDLE;
    InterfaceInfo->Pipes[0].MaximumPacketSize = WRONG_MAX_PACKET;
    InterfaceInfo->Pipes[1].PipeHandle = CAPTURE_PIPE_HANDLE;
    InterfaceInfo->Pipes[1].MaximumPacketSize = TEST_MAX_PACKET;
    DeviceExtension.LowerDevice = &LowerDevice;
    DeviceExtension.InterfaceInfo = InterfaceInfo;
    PinContext.DeviceExtension = &DeviceExtension;
    PinContext.DataPipeHandle = CAPTURE_PIPE_HANDLE;
    PinContext.MaxPacketSize = TEST_MAX_PACKET;
    Pin.Context = &PinContext;

    Urb = ExAllocatePoolWithTag(NonPagedPool, GET_ISO_URB_SIZE(PACKET_COUNT), 'bsuU');
    HOST_CHECK_MSG(Urb != NULL, "failed to allocate the capture URB");
    RtlZeroMemory(Urb, GET_ISO_URB_SIZE(PACKET_COUNT));
    Urb->UrbIsochronousTransfer.PipeHandle = CAPTURE_PIPE_HANDLE;
    Urb->UrbIsochronousTransfer.TransferBuffer = TransferBuffer;
    Urb->UrbIsochronousTransfer.TransferBufferLength = sizeof(TransferBuffer);
    Urb->UrbIsochronousTransfer.NumberOfPackets = PACKET_COUNT;
    for (Index = 0; Index < PACKET_COUNT; Index++)
        Urb->UrbIsochronousTransfer.IsoPacket[Index].Offset = Index * TEST_MAX_PACKET;

    Irp = IoAllocateIrp(LowerDevice.StackSize, FALSE);
    HOST_CHECK_MSG(Irp != NULL, "failed to allocate the capture IRP");
    Irp->Tail.Overlay.DriverContext[0] = Urb;

    CaptureInitializeUrbAndIrp(&Pin, Irp);

    HOST_CHECK_MSG(Urb->UrbIsochronousTransfer.Hdr.Length == GET_ISO_URB_SIZE(PACKET_COUNT),
                   "capture URB header length is %u for %u packets; iso size is %u",
                   (unsigned)Urb->UrbIsochronousTransfer.Hdr.Length,
                   (unsigned)Urb->UrbIsochronousTransfer.NumberOfPackets,
                   (unsigned)GET_ISO_URB_SIZE(PACKET_COUNT));
    HOST_CHECK_MSG(Urb->UrbIsochronousTransfer.TransferBufferLength == sizeof(TransferBuffer),
                   "capture transfer length is %u, expected %u",
                   (unsigned)Urb->UrbIsochronousTransfer.TransferBufferLength,
                   (unsigned)sizeof(TransferBuffer));
    HOST_CHECK_MSG(Urb->UrbIsochronousTransfer.PipeHandle == CAPTURE_PIPE_HANDLE,
                   "capture reinitialization changed pipe %p to %p",
                   (void *)CAPTURE_PIPE_HANDLE,
                   (void *)Urb->UrbIsochronousTransfer.PipeHandle);
    HOST_CHECK_MSG(Urb->UrbIsochronousTransfer.NumberOfPackets == PACKET_COUNT,
                   "capture packet count is %u, expected %u",
                   (unsigned)Urb->UrbIsochronousTransfer.NumberOfPackets,
                   (unsigned)PACKET_COUNT);

    for (Index = 0; Index < PACKET_COUNT; Index++)
    {
        if (Urb->UrbIsochronousTransfer.IsoPacket[Index].Offset != Index * TEST_MAX_PACKET)
        {
            GeometryValid = FALSE;
            break;
        }
    }
    ExpectedEnd = (PACKET_COUNT - 1) * TEST_MAX_PACKET;
    HOST_CHECK_MSG(GeometryValid && ExpectedEnd < Urb->UrbIsochronousTransfer.TransferBufferLength,
                   "capture packet offsets do not cover %u bytes inside the %u-byte transfer",
                   (unsigned)sizeof(TransferBuffer),
                   (unsigned)Urb->UrbIsochronousTransfer.TransferBufferLength);

    IsoBlock = ExAllocatePoolWithTag(NonPagedPool, USBPORT_ISO_BLOCK_SIZE(PACKET_COUNT), 'osiU');
    HOST_CHECK_MSG(IsoBlock != NULL, "failed to allocate the usbport iso block");
    RtlZeroMemory(IsoBlock, USBPORT_ISO_BLOCK_SIZE(PACKET_COUNT));
    RtlZeroMemory(&Transfer, sizeof(Transfer));
    Transfer.IsoBlockPtr = IsoBlock;
    Transfer.TransferParameters.TransferBufferLength = Urb->UrbIsochronousTransfer.TransferBufferLength;

    UsbStatus = USBPORT_InitializeIsoTransfer(&LowerDevice,
                                              &Urb->UrbIsochronousTransfer,
                                              &Transfer);
    HOST_CHECK_MSG(UsbStatus == USBD_STATUS_SUCCESS,
                   "usbport rejects the reinitialized capture URB with status 0x%lx",
                   (unsigned long)UsbStatus);
    HOST_CHECK_MSG(UsbStatus != USBD_STATUS_SUCCESS ||
                   (IsoBlock->NumberOfPackets == PACKET_COUNT &&
                    IsoBlock->Packets[0].Length == TEST_MAX_PACKET &&
                    IsoBlock->Packets[PACKET_COUNT - 1].Length == TEST_MAX_PACKET),
                   "usbport split the capture into unexpected packet lengths");

    ExFreePool(IsoBlock);
    IoFreeIrp(Irp);
    ExFreePool(Urb);
    return HOST_CHECK_DONE();
}
