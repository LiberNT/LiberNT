/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     The flags of a USB transfer change only by atomic updates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbport/usbport.h"
#include <hostatomic.h>
#include "drivers/usb/usbport/async.c"
#include "drivers/usb/usbport/miniport.c"
#include "drivers/usb/usbport/services.c"
#include "drivers/usb/usbport/buffer.c"
#include "drivers/usb/usbport/bounce.c"
#include "drivers/usb/usbport/transfer.c"
#include "drivers/usb/usbport/map.c"
#include "drivers/usb/usbport/timer.c"
#include "drivers/usb/usbport/ttclear.c"
#include "drivers/usb/usbport/idle.c"
#include "drivers/usb/usbport/companion.c"
#include "drivers/usb/usbport/interrupt.c"
#include "drivers/usb/usbport/worker.c"
#include "drivers/usb/usbport/complete.c"
#include "drivers/usb/usbport/split.c"
#include <hostrt.h>

static struct
{
    USBPORT_TRANSFER Transfer;
    UCHAR MiniportPart[256];
} Buffer;
static PUSBPORT_TRANSFER Transfer = &Buffer.Transfer;
static USBPORT_ENDPOINT Endpoint;
static DEVICE_OBJECT Fdo;

PVOID USBPORT_AllocPoolWithTagDbg(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag, PCSTR File, ULONG Line)
{
    return malloc(NumberOfBytes);
}

VOID USBPORT_FreePoolWithTagDbg(PVOID P, ULONG Tag, PCSTR File, ULONG Line)
{
    free(P);
}

static VOID Start(ULONG Flags)
{
    Transfer->Flags = Flags;
    HostAtomicWatch(&Transfer->Flags);
}

static VOID Check(PCSTR Change, ULONG Expected)
{
    HOST_CHECK_MSG(Transfer->Flags == Expected, "%s left the flags at 0x%X, not 0x%X", Change, (unsigned)Transfer->Flags,
                   (unsigned)Expected);
    HOST_CHECK_MSG(HostAtomicOnly(), "%s wrote the whole flags word, over the change of another processor", Change);
}

int main(void)
{
    static USBPORT_DEVICE_EXTENSION Extension;
    static USBPORT_MINIPORT_INTERFACE Interface;
    static USBPORT_PIPE_HANDLE Pipe;
    static URB Urb;
    LIST_ENTRY Parts;

    Fdo.DeviceExtension = &Extension;
    Extension.MiniPortInterface = &Interface;
    Interface.Packet.MiniPortVersion = USB_MINIPORT_VERSION_XHCI;
    Endpoint.FdoDevice = &Fdo;
    Endpoint.EndpointProperties.TransferType = USBPORT_TRANSFER_TYPE_INTERRUPT;
    Endpoint.EndpointProperties.TotalMaxPacketSize = 64;
    Endpoint.EndpointProperties.MaxTransferSize = 64;
    KeInitializeSpinLock(&Endpoint.EndpointSpinLock);
    Pipe.Endpoint = &Endpoint;
    Transfer->Endpoint = &Endpoint;
    Transfer->FdoDevice = &Fdo;
    Transfer->FullTransferLength = sizeof(Buffer);
    Transfer->Direction = USBPORT_DMA_DIRECTION_FROM_DEVICE;
    Transfer->TransferParameters.TransferBufferLength = 128;
    Transfer->SgList.SgElementCount = 1;
    Transfer->SgList.SgElement[0].SgTransferLength = 128;

    Start(TRANSFER_FLAG_DMA_MAPPED);
    USBPORT_SplitTransfer(&Fdo, &Endpoint, Transfer, &Parts);
    HOST_CHECK(!IsListEmpty(&Parts));
    Check("splitting a transfer", TRANSFER_FLAG_DMA_MAPPED | TRANSFER_FLAG_PARENT);
    HOST_CHECK(CONTAINING_RECORD(Parts.Flink, USBPORT_TRANSFER, TransferLink)->Flags & TRANSFER_FLAG_SPLITED);

    Transfer->TransferParameters.TransferBufferLength = 8;
    Transfer->CompletedTransferLen = 8;
    Transfer->Urb = &Urb;
    Urb.UrbHeader.Function = URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER;
    Urb.UrbControlTransfer.PipeHandle = &Pipe;
    Urb.UrbControlTransfer.TransferFlags = USBD_TRANSFER_DIRECTION_IN;
    Urb.UrbControlTransfer.TransferBufferLength = 8;
    Urb.UrbControlTransfer.hca.Reserved8[0] = Transfer;
    Start(TRANSFER_FLAG_COMPLETED | TRANSFER_FLAG_SUBMITED);
    USBPORT_CompleteTransfer(Transfer, USBD_STATUS_SUCCESS);
    HOST_CHECK(Endpoint.ReusableTransfer == Transfer);
    Check("keeping a completed transfer for reuse", TRANSFER_FLAG_COMPLETED | TRANSFER_FLAG_SUBMITED);

    /* Nobody else has it, so its memory is written as a whole */
    USBPORT_AllocateTransfer(&Fdo, &Urb, NULL, NULL, NULL);
    HOST_CHECK(Urb.UrbControlTransfer.hca.Reserved8[0] == Transfer && !Endpoint.ReusableTransfer);
    HOST_CHECK_MSG(!Transfer->Flags, "a reused transfer has flags 0x%X", (unsigned)Transfer->Flags);
    return HOST_CHECK_DONE();
}
