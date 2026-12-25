/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCI root bridges: their buses and the windows they decode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hal.h>
#include <libernt/hal/acpi_pci.h>
#define NDEBUG
#include <debug.h>

/* The highest bus that a bridge below the root leads to. The range of the root also has the numbers that no bridge has, and an empty slot has a bus without devices */
static
ULONG
HalpGetPciBusLimit(
    _In_ ULONG RootBus,
    _In_ ULONG BusEnd)
{
    BUS_HANDLER BusHandler;
    PCI_COMMON_HEADER Header;
    PCI_SLOT_NUMBER Slot;
    ULONG Device;
    ULONG Function;
    ULONG Limit = RootBus;

    BusHandler = HalpFakePciBusHandler;
    BusHandler.BusNumber = RootBus;
    Slot.u.AsULONG = 0;
    for (Device = 0; Device < PCI_MAX_DEVICES; Device++)
    {
        for (Function = 0; Function < PCI_MAX_FUNCTION; Function++)
        {
            Slot.u.bits.DeviceNumber = Device;
            Slot.u.bits.FunctionNumber = Function;
            HalpReadPCIConfig(&BusHandler, Slot, &Header, 0, PCI_COMMON_HDR_LENGTH);
            if (Header.VendorID == PCI_INVALID_VENDORID)
            {
                if (Function == 0)
                    break;
                continue;
            }

            if ((PCI_CONFIGURATION_TYPE(&Header) == PCI_BRIDGE_TYPE ||
                 PCI_CONFIGURATION_TYPE(&Header) == PCI_CARDBUS_BRIDGE_TYPE) &&
                Header.u.type1.SubordinateBus > Limit)
            {
                Limit = Header.u.type1.SubordinateBus;
            }

            if (Function == 0 && !PCI_MULTIFUNCTION_DEVICE(&Header))
                break;
        }
    }

    return max(RootBus, min(Limit, BusEnd));
}

VOID
NTAPI
HalpConfigurePciRootBridge(
    _In_ const HAL_ACPI_PCI_ROOT_INFO *Info)
{
    PBUS_HANDLER Bus;
    PPCIPBUSDATA BusData;
    PSUPPORTED_RANGES Ranges;
    ULONG BusStart;
    ULONG BusEnd;
    ULONG BusLimit;

    if (!Info)
    {
        return;
    }

    if (Info->BusRangePresent)
    {
        BusStart = Info->BusStart;
        BusEnd = Info->BusEnd;
    }
    else
    {
        BusStart = Info->Bus;
        BusEnd = Info->Bus;
    }

    /* The bus data routines read the first segment only */
    if (Info->Segment == 0)
    {
        if (BusStart < HalpMinPciBus)
            HalpMinPciBus = BusStart;

        BusLimit = HalpGetPciBusLimit(Info->Bus, BusEnd);
        if (BusLimit > HalpMaxPciBus)
            HalpMaxPciBus = BusLimit;
    }

    Bus = HalHandlerForBus(PCIBus, Info->Bus);
    if (!Bus || !Bus->BusData)
    {
        DPRINT("HAL: No PCI bus handler for ACPI root segment %lu bus %lu\n",
                Info->Segment,
                Info->Bus);
        return;
    }

    BusData = (PPCIPBUSDATA)Bus->BusData;
    BusData->PciSegment = (USHORT)Info->Segment;

    BusData->BusNumberStart = (UCHAR)BusStart;
    BusData->BusNumberEnd = (UCHAR)BusEnd;
    BusData->BusNumbersConfigured = TRUE;

    if (Info->IoWindow.Present)
    {
        BusData->IoWindowBase = Info->IoWindow.Base;
        BusData->IoWindowLimit = Info->IoWindow.Limit;
        BusData->IoBase = Info->IoWindow.Base;
        BusData->IoLimit = Info->IoWindow.Limit;
        BusData->IoNext = Info->IoWindow.Base;
    }

    if (Info->MemoryWindow.Present)
    {
        BusData->MemoryWindowBase = Info->MemoryWindow.Base;
        BusData->MemoryWindowLimit = Info->MemoryWindow.Limit;
        BusData->MemoryBase = Info->MemoryWindow.Base;
        BusData->MemoryLimit = Info->MemoryWindow.Limit;
        BusData->MemoryNext = Info->MemoryWindow.Base;
    }

    if (Info->PrefetchWindow.Present)
    {
        BusData->PrefetchWindowBase = Info->PrefetchWindow.Base;
        BusData->PrefetchWindowLimit = Info->PrefetchWindow.Limit;
    }

    BusData->ResourcesInitialized = TRUE;

    Ranges = Bus->BusAddresses;
    if (!Ranges)
    {
        return;
    }

    Ranges->Sorted = TRUE;
    Ranges->IO.Next = NULL;
    Ranges->Memory.Next = NULL;
    Ranges->PrefetchMemory.Next = NULL;

    if (Info->IoWindow.Present)
    {
        Ranges->NoIO = 1;
        Ranges->IO.Base = Info->IoWindow.Base;
        Ranges->IO.Limit = Info->IoWindow.Limit;
        Ranges->IO.SystemBase = Info->IoWindow.HasTranslation ?
                                (LONGLONG)(Info->IoWindow.Base + Info->IoWindow.Translation) :
                                0;
        Ranges->IO.SystemAddressSpace = 1;
    }

    if (Info->MemoryWindow.Present)
    {
        Ranges->NoMemory = 1;
        Ranges->Memory.Base = Info->MemoryWindow.Base;
        Ranges->Memory.Limit = Info->MemoryWindow.Limit;
        Ranges->Memory.SystemBase = Info->MemoryWindow.HasTranslation ?
                                    (LONGLONG)(Info->MemoryWindow.Base + Info->MemoryWindow.Translation) :
                                    0;
        Ranges->Memory.SystemAddressSpace = 0;
    }

    if (Info->PrefetchWindow.Present)
    {
        Ranges->NoPrefetchMemory = 1;
        Ranges->PrefetchMemory.Base = Info->PrefetchWindow.Base;
        Ranges->PrefetchMemory.Limit = Info->PrefetchWindow.Limit;
        Ranges->PrefetchMemory.SystemBase = Info->PrefetchWindow.HasTranslation ?
                                            (LONGLONG)(Info->PrefetchWindow.Base + Info->PrefetchWindow.Translation) :
                                            0;
        Ranges->PrefetchMemory.SystemAddressSpace = 0;
    }
}
