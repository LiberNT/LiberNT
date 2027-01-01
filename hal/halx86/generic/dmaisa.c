/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     System DMA controllers (8237)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hal.h>

#define DMA_SINGLE_MASK 0x0A
#define DMA_MODE_SELECT 0x0B
#define DMA_CLEAR_BYTE_POINTER 0x0C

#define DMA_MASK_CHANNEL 0x04

#define DMA_MODE_TO_MEMORY 0x04
#define DMA_MODE_FROM_MEMORY 0x08
#define DMA_MODE_AUTO_INITIALIZE 0x10
#define DMA_MODE_SINGLE 0x40
#define DMA_MODE_CASCADE 0xC0

#define DMA_CASCADE_CHANNEL 4

static const UCHAR HalpDmaPagePorts[SYSTEM_DMA_CHANNELS] = { 0x87, 0x83, 0x81, 0x82, 0x8F, 0x8B, 0x89, 0x8A };

static KSPIN_LOCK HalpSystemDmaLock;

static
PUCHAR
HalpDmaPort(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ ULONG Register)
{
    return UlongToPtr(AdapterObject->SystemChannel < 4 ? Register : 0xC0 + 2 * Register);
}

static
PUCHAR
HalpDmaAddressPort(
    _In_ PADAPTER_OBJECT AdapterObject)
{
    return HalpDmaPort(AdapterObject, 2 * (AdapterObject->SystemChannel & 3));
}

static
PUCHAR
HalpDmaCountPort(
    _In_ PADAPTER_OBJECT AdapterObject)
{
    return HalpDmaPort(AdapterObject, 2 * (AdapterObject->SystemChannel & 3) + 1);
}

BOOLEAN
HalpIsSystemDmaPossible(
    _In_ PDEVICE_DESCRIPTION DeviceDescription)
{
    ULONG Channel = DeviceDescription->DmaChannel;

    if (Channel >= SYSTEM_DMA_CHANNELS || Channel == DMA_CASCADE_CHANNEL)
        return FALSE;

    return DeviceDescription->Master || DeviceDescription->DmaWidth == (Channel < 4 ? Width8Bits : Width16Bits);
}

VOID
HalpSetupSystemDma(
    _Inout_ PADAPTER_OBJECT AdapterObject,
    _In_ PDEVICE_DESCRIPTION DeviceDescription)
{
    AdapterObject->SystemChannel = (UCHAR)DeviceDescription->DmaChannel;
    AdapterObject->SystemMode = AdapterObject->SystemChannel & 3;
    if (DeviceDescription->AutoInitialize)
        AdapterObject->SystemMode |= DMA_MODE_AUTO_INITIALIZE;

    if (DeviceDescription->Master)
    {
        AdapterObject->SystemMode |= DMA_MODE_CASCADE;
        WRITE_PORT_UCHAR(HalpDmaPort(AdapterObject, DMA_MODE_SELECT), AdapterObject->SystemMode);
        WRITE_PORT_UCHAR(HalpDmaPort(AdapterObject, DMA_SINGLE_MASK), AdapterObject->SystemChannel & 3);
    }
    else if (!DeviceDescription->DemandMode)
    {
        AdapterObject->SystemMode |= DMA_MODE_SINGLE;
    }
}

VOID
HalpStartSystemDma(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ ULONG PhysicalAddress,
    _In_ ULONG Length,
    _In_ BOOLEAN WriteToDevice)
{
    BOOLEAN Width16Bits = AdapterObject->SystemChannel > DMA_CASCADE_CHANNEL;
    ULONG Offset = (PhysicalAddress & 0xFFFF) >> Width16Bits;
    ULONG LastTransfer = (Length >> Width16Bits) - 1;
    KIRQL OldIrql;

    KeAcquireSpinLock(&HalpSystemDmaLock, &OldIrql);

    WRITE_PORT_UCHAR(HalpDmaPort(AdapterObject, DMA_CLEAR_BYTE_POINTER), 0);
    WRITE_PORT_UCHAR(HalpDmaPort(AdapterObject, DMA_MODE_SELECT),
                     AdapterObject->SystemMode | (WriteToDevice ? DMA_MODE_FROM_MEMORY : DMA_MODE_TO_MEMORY));
    WRITE_PORT_UCHAR(HalpDmaAddressPort(AdapterObject), (UCHAR)Offset);
    WRITE_PORT_UCHAR(HalpDmaAddressPort(AdapterObject), (UCHAR)(Offset >> 8));
    WRITE_PORT_UCHAR(UlongToPtr(HalpDmaPagePorts[AdapterObject->SystemChannel]), (UCHAR)(PhysicalAddress >> 16));
    WRITE_PORT_UCHAR(HalpDmaCountPort(AdapterObject), (UCHAR)LastTransfer);
    WRITE_PORT_UCHAR(HalpDmaCountPort(AdapterObject), (UCHAR)(LastTransfer >> 8));
    WRITE_PORT_UCHAR(HalpDmaPort(AdapterObject, DMA_SINGLE_MASK), AdapterObject->SystemChannel & 3);

    KeReleaseSpinLock(&HalpSystemDmaLock, OldIrql);
}

VOID
HalpStopSystemDma(
    _In_ PADAPTER_OBJECT AdapterObject)
{
    WRITE_PORT_UCHAR(HalpDmaPort(AdapterObject, DMA_SINGLE_MASK),
                     (AdapterObject->SystemChannel & 3) | DMA_MASK_CHANNEL);
}

static
ULONG
HalpReadTransferCount(
    _In_ PADAPTER_OBJECT AdapterObject)
{
    ULONG Count;

    WRITE_PORT_UCHAR(HalpDmaPort(AdapterObject, DMA_CLEAR_BYTE_POINTER), 0);
    Count = READ_PORT_UCHAR(HalpDmaCountPort(AdapterObject));
    return Count | (READ_PORT_UCHAR(HalpDmaCountPort(AdapterObject)) << 8);
}

ULONG
NTAPI
HalReadDmaCounter(
    _In_ PADAPTER_OBJECT AdapterObject)
{
    ULONG Count, Previous;
    KIRQL OldIrql;

    KeAcquireSpinLock(&HalpSystemDmaLock, &OldIrql);

    Count = HalpReadTransferCount(AdapterObject);
    do
    {
        Previous = Count;
        Count = HalpReadTransferCount(AdapterObject);
    } while ((Count ^ Previous) & 0xFF00);

    KeReleaseSpinLock(&HalpSystemDmaLock, OldIrql);

    Count = (Count + 1) & 0xFFFF;
    return AdapterObject->SystemChannel > DMA_CASCADE_CHANNEL ? 2 * Count : Count;
}
