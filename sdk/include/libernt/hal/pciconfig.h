/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Explicit PCI segment selection for bus drivers and firmware accesses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <libernt/hal/acpi_pci.h>

/* PCI_SEGMENT_BUS_NUMBER in the bus number argument shared with the HAL. */
static __inline ULONG
PciHalBusNumber(USHORT Segment, ULONG Bus)
{
    ASSERT(Bus <= MAXUCHAR);
    return ((ULONG)Segment << 8) | Bus;
}

static __inline
ULONG
PciHalReadConfig(
    _In_ USHORT Segment,
    _In_ ULONG Bus,
    _In_ ULONG Slot,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
#ifdef HAL_PCI_HAS_SEGMENT_CONFIG
    return HalGetPciConfigDataByOffset(Segment, Bus, Slot, Buffer, Offset, Length);
#else
    if (Segment != 0)
        return 0;
    return HalGetBusDataByOffset(PCIConfiguration, Bus, Slot, Buffer, Offset, Length);
#endif
}

static __inline
ULONG
PciHalWriteConfig(
    _In_ USHORT Segment,
    _In_ ULONG Bus,
    _In_ ULONG Slot,
    _In_reads_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
#ifdef HAL_PCI_HAS_SEGMENT_CONFIG
    return HalSetPciConfigDataByOffset(Segment, Bus, Slot, Buffer, Offset, Length);
#else
    if (Segment != 0)
        return 0;
    return HalSetBusDataByOffset(PCIConfiguration, Bus, Slot, Buffer, Offset, Length);
#endif
}
