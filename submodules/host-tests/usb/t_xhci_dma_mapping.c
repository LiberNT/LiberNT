/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Exercise xHCI staging decisions for device-mapped segments
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbxhci/usbxhci.c"
#include <hostrt.h>

static UCHAR Buffer[2];
static PHYSICAL_ADDRESS Cpu[2];

/* Where the CPU sees each byte of the transfer buffer */
PHYSICAL_ADDRESS NTAPI MmGetPhysicalAddress(PVOID BaseAddress)
{
    HOST_CHECK((PUCHAR)BaseAddress >= Buffer && (PUCHAR)BaseAddress < Buffer + sizeof(Buffer));
    return Cpu[(PUCHAR)BaseAddress - Buffer];
}

int main(void)
{
    static XHCI_EXTENSION Extension;
    USBPORT_SCATTER_GATHER_LIST Sg;

    Extension.Supports64Bit = 1;
    Extension.Quirks = XHCI_QUIRK_NON_COHERENT_DMA;
    RtlZeroMemory(&Sg, sizeof(Sg));
    Sg.MappedSystemVa = Buffer;
    Sg.SgElementCount = 2;
    Sg.SgElement[0].SgPhysicalAddress.QuadPart = 0x127d000;
    Sg.SgElement[0].SgOffset = 0;
    Sg.SgElement[0].SgTransferLength = 1;
    Sg.SgElement[1].SgPhysicalAddress.QuadPart = 0x1294000;
    Sg.SgElement[1].SgOffset = 1;
    Sg.SgElement[1].SgTransferLength = 1;
    Cpu[0] = Sg.SgElement[0].SgPhysicalAddress;
    Cpu[1] = Sg.SgElement[1].SgPhysicalAddress;
    HOST_CHECK_MSG(XHCI_UsesNonCoherentBounce(&Extension, &Sg), "segments the HAL left in place are staged by xHCI");

    Cpu[1].QuadPart = 0x1a07f44c0ULL;
    HOST_CHECK_MSG(!XHCI_UsesNonCoherentBounce(&Extension, &Sg), "xHCI bypassed a HAL-mapped segment on a 64-bit-capable controller");

    Extension.Supports64Bit = 0;
    Cpu[1].QuadPart = 0xc07f44c0ULL;
    HOST_CHECK_MSG(!XHCI_UsesNonCoherentBounce(&Extension, &Sg), "xHCI bypassed a HAL-mapped segment on a 32-bit controller");

    Sg.SgElement[1].SgTransferLength = 0;
    HOST_CHECK_MSG(XHCI_UsesNonCoherentBounce(&Extension, &Sg), "an empty segment is skipped when looking for a HAL mapping");
    return HOST_CHECK_DONE();
}
