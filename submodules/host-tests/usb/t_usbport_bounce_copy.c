/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check which bytes USBPORT copies back from a bounce buffer on completion
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbport/usbport.c"
#include "drivers/usb/usbport/debug.c"
#include <hostrt.h>

static DECLSPEC_ALIGN(PAGE_SIZE) UCHAR DmaBuffer[PAGE_SIZE];
static ULONG BufferFrees;

static PVOID NTAPI AllocateBuffer(PDMA_ADAPTER Adapter, ULONG Length, PPHYSICAL_ADDRESS Address, BOOLEAN CacheEnabled)
{
    if (Length > sizeof(DmaBuffer))
        HostFail("Unexpected common buffer size %u", Length);
    Address->QuadPart = PAGE_SIZE;
    return DmaBuffer;
}

static VOID NTAPI FreeBuffer(PDMA_ADAPTER Adapter, ULONG Length, PHYSICAL_ADDRESS Address, PVOID Buffer, BOOLEAN CacheEnabled)
{
    HOST_CHECK(Buffer == DmaBuffer);
    BufferFrees++;
}

static VOID Run(USHORT Function, ULONG Direction, USBD_STATUS Status, ULONG Completed, ULONG Reported, ULONG Copied)
{
    USBPORT_DEVICE_EXTENSION Extension = { 0 };
    static USBPORT_MINIPORT_INTERFACE Miniport;
    static USBPORT_ENDPOINT Endpoint;
    DMA_OPERATIONS Operations = { 0 };
    DMA_ADAPTER Adapter = { 0 };
    DEVICE_OBJECT Fdo = { 0 };
    USBPORT_PIPE_HANDLE Pipe = { 0 };
    URB Urb = { 0 };
    PUSBPORT_TRANSFER Transfer;
    UCHAR Caller[8], Expected[8];
    PMDL Mdl = IoAllocateMdl(Caller, sizeof(Caller), FALSE, FALSE, NULL);
    ULONG Frees = HostPoolFrees;

    Operations.AllocateCommonBuffer = AllocateBuffer;
    Operations.FreeCommonBuffer = FreeBuffer;
    Adapter.DmaOperations = &Operations;
    Extension.DmaAdapter = &Adapter;
    Extension.MiniPortInterface = &Miniport;
    Extension.NumberMapRegs = 2;
    Fdo.DeviceExtension = &Extension;
    Pipe.Endpoint = &Endpoint;
    Endpoint.EndpointProperties.TransferType = Function == URB_FUNCTION_CONTROL_TRANSFER ?
                                               USBPORT_TRANSFER_TYPE_CONTROL : USBPORT_TRANSFER_TYPE_BULK;

    RtlFillMemory(Caller, sizeof(Caller), 0xA5);
    MmBuildMdlForNonPagedPool(Mdl);
    MmGetMdlPfnArray(Mdl)[0] = 1ULL << (32 - PAGE_SHIFT);
    Urb.UrbHeader.Function = Function;
    Urb.UrbControlTransfer.PipeHandle = &Pipe;
    Urb.UrbControlTransfer.TransferFlags = Direction;
    Urb.UrbControlTransfer.TransferBuffer = Caller;
    Urb.UrbControlTransfer.TransferBufferMDL = Mdl;
    Urb.UrbControlTransfer.TransferBufferLength = sizeof(Caller);
    if (USBPORT_AllocateTransfer(&Fdo, &Urb, NULL, NULL, NULL) != USBD_STATUS_SUCCESS)
        HostFail("Could not allocate transfer");
    Transfer = Urb.UrbControlTransfer.hca.Reserved8[0];
    HOST_CHECK(Transfer->Flags & TRANSFER_FLAG_BOUNCE);
    HOST_CHECK(Urb.UrbControlTransfer.TransferBuffer == DmaBuffer);
    Transfer->CompletedTransferLen = Completed;
    RtlFillMemory(DmaBuffer, sizeof(Caller), 0x3C);
    RtlCopyMemory(Expected, Caller, sizeof(Expected));
    RtlFillMemory(Expected, Copied, 0x3C);
    BufferFrees = 0;

    USBPORT_CompleteTransfer(&Urb, Status);

    HOST_CHECK_MSG(!memcmp(Caller, Expected, sizeof(Caller)), "function %#x, status %#x, completed %u, expected %u bytes copied",
                   Function, (ULONG)Status, Completed, Copied);
    HOST_CHECK(Urb.UrbHeader.Status == Status);
    HOST_CHECK(Urb.UrbControlTransfer.TransferBufferLength == Reported);
    HOST_CHECK(Urb.UrbControlTransfer.TransferBuffer == Caller);
    HOST_CHECK(Urb.UrbControlTransfer.TransferBufferMDL == Mdl);
    HOST_CHECK(Urb.UrbControlTransfer.hca.Reserved8[0] == NULL);
    HOST_CHECK(!(Urb.UrbHeader.UsbdFlags & USBD_FLAG_ALLOCATED_TRANSFER));
    HOST_CHECK(BufferFrees == 1);
    HOST_CHECK(HostPoolFrees == Frees + 2);
    IoFreeMdl(Mdl);
}

int main(void)
{
    Run(URB_FUNCTION_CONTROL_TRANSFER, USBD_TRANSFER_DIRECTION_IN, USBD_STATUS_STALL_PID, 0, 0, 0);
    Run(URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, USBD_TRANSFER_DIRECTION_IN, USBD_STATUS_CANCELED, 0, 0, 0);
    Run(URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, USBD_TRANSFER_DIRECTION_IN, USBD_STATUS_DATA_UNDERRUN, 3, 3, 3);
    Run(URB_FUNCTION_CONTROL_TRANSFER, USBD_TRANSFER_DIRECTION_IN, USBD_STATUS_SUCCESS, 0, 8, 8);
    Run(URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, USBD_TRANSFER_DIRECTION_IN, USBD_STATUS_SUCCESS, 0, 0, 8);
    Run(URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, USBD_TRANSFER_DIRECTION_IN, USBD_STATUS_SUCCESS, 4, 4, 4);
    Run(URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, USBD_TRANSFER_DIRECTION_OUT, USBD_STATUS_SUCCESS, 8, 8, 0);
    return HOST_CHECK_DONE();
}
