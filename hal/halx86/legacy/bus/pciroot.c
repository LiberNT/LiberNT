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
#include <libernt/hal/pciwindows.h>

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

static VOID
HalpRaisePciBusLimit(ULONG Limit)
{
    ULONG Known = ReadULongAcquire(&HalpMaxPciBus);

    ASSERT(Limit <= PCI_MAX_BRIDGE_NUMBER);
    while (Known < Limit)
    {
        ULONG Previous = (ULONG)InterlockedCompareExchange((PLONG)&HalpMaxPciBus, (LONG)Limit, (LONG)Known);

        if (Previous == Known)
            break;
        Known = Previous;
    }
}

ULONG NTAPI
HalpSetPciBusData(PBUS_HANDLER Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    const ULONG Last = FIELD_OFFSET(PCI_COMMON_HEADER, u.type1.SubordinateBus);
    ULONG Done = HalpSetPCIData(Bus, Bus, Slot, Buffer, Offset, Length);

    if (Offset <= Last && Done > Last - Offset)
    {
        PCI_SLOT_NUMBER Number = {0};
        PCI_COMMON_HEADER Header;

        Number.u.AsULONG = Slot;
        HalpReadPCIConfig(Bus, Number, &Header, 0, PCI_COMMON_HDR_LENGTH);
        if (Header.VendorID && Header.VendorID != PCI_INVALID_VENDORID && PCI_CONFIGURATION_TYPE(&Header) == PCI_BRIDGE_TYPE &&
            (!Header.u.type1.PrimaryBus || Header.u.type1.PrimaryBus == Bus->BusNumber) && Header.u.type1.SecondaryBus > Bus->BusNumber &&
            Header.u.type1.SecondaryBus <= Header.u.type1.SubordinateBus &&
            Header.u.type1.SubordinateBus == ((PUCHAR)Buffer)[Last - Offset])
        {
            HalpRaisePciBusLimit(Header.u.type1.SubordinateBus);
        }
    }
    return Done;
}

static BOOLEAN NTAPI
HalpTranslateRootAddress(INTERFACE_TYPE Type, ULONG Bus, PHYSICAL_ADDRESS Address, PULONG Space, PPHYSICAL_ADDRESS Cpu)
{
    if (Type == PCIBus && HalpMapPciAddress(Bus, Address, Space, Cpu, FALSE))
        return TRUE;
    return HalpTranslateBusAddress(Type, Bus, Address, Space, Cpu);
}

static VOID
HalpRootRanges(PPCIPBUSDATA BusData, PSUPPORTED_RANGES Ranges, const HAL_ACPI_PCI_ROOT_INFO *Info)
{
    PSUPPORTED_RANGE Extra, Tail[3] = {NULL};
    ULONG I, Used = 0;

    ASSERT(Info->WindowCount);
    ASSERT(Info->Windows != NULL);
    if (BusData->ResourcesInitialized)
        return;
    Extra = ExAllocatePoolWithTag(NonPagedPool, Info->WindowCount * sizeof(*Extra), 'wPcH');
    if (!Extra)
    {
        DPRINT1("HAL: Cannot store PCI ranges for bus %lu\n", Info->Bus);
        return;
    }
    for (I = 0; I < Info->WindowCount; ++I)
    {
        const HAL_ACPI_PCI_WINDOW *Window = &Info->Windows[I];
        ULONG Kind = Window->Io ? 0 : Window->Prefetchable ? 2 : 1;
        PULONG Count = Window->Io ? &Ranges->NoIO : Window->Prefetchable ? &Ranges->NoPrefetchMemory : &Ranges->NoMemory;
        PSUPPORTED_RANGE Range;

        if (Tail[Kind])
        {
            ASSERT(Used < Info->WindowCount);
            Range = &Extra[Used++];
        }
        else
        {
            *Count = 0;
            if (Window->Io)
            {
                Range = &Ranges->IO;
                BusData->IoWindowBase = BusData->IoBase = BusData->IoNext = Window->Base;
                BusData->IoWindowLimit = BusData->IoLimit = Window->Limit;
            }
            else if (Window->Prefetchable)
            {
                Range = &Ranges->PrefetchMemory;
                BusData->PrefetchWindowBase = Window->Base;
                BusData->PrefetchWindowLimit = Window->Limit;
            }
            else
            {
                Range = &Ranges->Memory;
                BusData->MemoryWindowBase = BusData->MemoryBase = BusData->MemoryNext = Window->Base;
                BusData->MemoryWindowLimit = BusData->MemoryLimit = Window->Limit;
            }
        }
        Range->Base = Window->Base;
        Range->Limit = Window->Limit;
        Range->SystemBase = Window->Translation;
        Range->SystemAddressSpace = Window->Io && !Window->TypeTranslation;
        Range->Next = NULL;
        if (Tail[Kind])
            WritePointerRelease((PVOID volatile *)&Tail[Kind]->Next, Range);
        Tail[Kind] = Range;
        ++*Count;
    }
    if (!Used)
        ExFreePoolWithTag(Extra, 'wPcH');
    Ranges->Sorted = FALSE;
    BusData->ResourcesInitialized = TRUE;
}

VOID
NTAPI
HalpConfigurePciRootBridge(
    _In_ const HAL_ACPI_PCI_ROOT_INFO *Info)
{
    PBUS_HANDLER Bus;
    PPCIPBUSDATA BusData;
    HALP_PCI_MAP *Map;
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
        HalpRaisePciBusLimit(BusLimit);
    }

    Map = HalpCopyPciWindows(Info);
    if (Info->WindowCount && !Map)
    {
        DPRINT1("HAL: Incomplete PCI translation windows for buses %lu-%lu\n", BusStart, BusEnd);
        return;
    }
    DPRINT1("[PCI] ACPI PCI Root Bridge: Segment=%lu Bus=%lu BusRange=[%lu-%lu]\n", Info->Segment, Info->Bus, BusStart, BusEnd);
    for (ULONG Slot = 0; Slot < Info->WindowCount; ++Slot)
    {
        const HAL_ACPI_PCI_WINDOW *Window = &Info->Windows[Slot];

        DPRINT1("[PCI]   %s Window: [0x%I64x - 0x%I64x]\n", Window->Io ? "IO" : Window->Prefetchable ? "Prefetch" : "Memory",
                Window->Base, Window->Limit);
    }
    if (Map && !HalpPublishPciWindows(Map))
        ExFreePoolWithTag(Map, 'wPcH');
    if (Info->WindowCount)
        InterlockedCompareExchangePointer((PVOID volatile *)&HalPciTranslateBusAddress, (PVOID)HalpTranslateRootAddress, (PVOID)HalpTranslateBusAddress);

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

    if (Info->WindowCount && Bus->BusAddresses)
        HalpRootRanges(BusData, Bus->BusAddresses, Info);
}
