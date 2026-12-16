/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check MDL ownership when USBPORT drops a transfer without a URB
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbport/usbport.c"
#include <hostrt.h>

static MDL OriginalMdl, BounceMdl;
static USBPORT_TRANSFER Transfer;
static ULONG OriginalFrees, BounceFrees, TransferFrees, BufferFrees;

VOID NTAPI IoFreeMdl(PMDL Mdl)
{
    if (Mdl == &OriginalMdl)
        OriginalFrees++;
    else if (Mdl == &BounceMdl)
        BounceFrees++;
    else
        HostFail("Unexpected MDL %p", Mdl);
}

static VOID NTAPI FreeBuffer(PDMA_ADAPTER Adapter, ULONG Length, PHYSICAL_ADDRESS Address, PVOID Buffer, BOOLEAN CacheEnabled)
{
    HOST_CHECK(Buffer == MmGetMdlVirtualAddress(&BounceMdl));
    BufferFrees++;
}

VOID USBPORT_FreePoolWithTagDbg(PVOID Block, ULONG Tag, PCSTR File, ULONG Line)
{
    HOST_CHECK(Block == &Transfer);
    HOST_CHECK(Tag == USB_PORT_TAG);
    HOST_CHECK(Transfer.TransferBufferMDL == &OriginalMdl);
    HOST_CHECK(Transfer.BounceBuffer == NULL);
    HOST_CHECK(Transfer.BounceMdl == NULL);
    HOST_CHECK(Transfer.BounceOriginalMdl == NULL);
    HOST_CHECK(Transfer.BounceOriginalBuffer == NULL);
    HOST_CHECK(Transfer.BounceOriginalVa == NULL);
    HOST_CHECK(Transfer.BounceBufferLength == 0);
    HOST_CHECK(!(Transfer.Flags & (TRANSFER_FLAG_BOUNCE | TRANSFER_FLAG_ALLOCATED_MDL)));
    TransferFrees++;
}

static VOID Run(BOOLEAN Bounced, BOOLEAN PortOwned)
{
    USBPORT_DEVICE_EXTENSION Extension = { 0 };
    DMA_OPERATIONS Operations = { 0 };
    DMA_ADAPTER Adapter = { 0 };
    DEVICE_OBJECT Fdo = { 0 };
    USBPORT_COMMON_BUFFER_HEADER Common = { 0 };
    UCHAR Original[8], Bounce[8];

    Operations.FreeCommonBuffer = FreeBuffer;
    Adapter.DmaOperations = &Operations;
    Extension.DmaAdapter = &Adapter;
    Fdo.DeviceExtension = &Extension;
    MmInitializeMdl(&OriginalMdl, Original, sizeof(Original));
    MmInitializeMdl(&BounceMdl, Bounce, sizeof(Bounce));
    RtlZeroMemory(&Transfer, sizeof(Transfer));
    OriginalFrees = BounceFrees = TransferFrees = BufferFrees = 0;
    Transfer.FdoDevice = &Fdo;
    Transfer.TransferBufferMDL = &OriginalMdl;
    if (PortOwned)
        Transfer.Flags |= TRANSFER_FLAG_ALLOCATED_MDL;
    if (Bounced)
    {
        Common.VirtualAddress = (ULONG_PTR)Bounce;
        Transfer.Flags |= TRANSFER_FLAG_BOUNCE;
        Transfer.BounceBuffer = &Common;
        Transfer.BounceBufferLength = sizeof(Bounce);
        Transfer.BounceOriginalVa = Original;
        Transfer.BounceOriginalBuffer = Original;
        Transfer.BounceOriginalMdl = &OriginalMdl;
        Transfer.BounceMdl = &BounceMdl;
        Transfer.TransferBufferMDL = &BounceMdl;
    }

    USBPORT_CompleteTransferSafe(&Transfer, USBD_STATUS_CANCELED);

    HOST_CHECK_MSG(BounceFrees == Bounced, "bounce MDL released %u times", BounceFrees);
    HOST_CHECK_MSG(OriginalFrees == PortOwned, "original MDL released %u times", OriginalFrees);
    HOST_CHECK(BufferFrees == Bounced);
    HOST_CHECK(TransferFrees == 1);
}

int main(void)
{
    Run(TRUE, TRUE);
    Run(TRUE, FALSE);
    Run(FALSE, TRUE);
    Run(FALSE, FALSE);
    return HOST_CHECK_DONE();
}
