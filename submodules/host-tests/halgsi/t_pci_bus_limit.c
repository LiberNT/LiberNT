/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The last PCI bus is the last one a bridge leads to, not the last number the root bridge may give out
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * HalGetBusDataByOffset returns 0 for a bus that does not exist. PCI-to-PCI Bridge Architecture Specification: a
 * bridge forwards configuration requests for the buses from its secondary to its subordinate bus number.
 */

#include "hal/halx86/legacy/bus/pciroot.c"
#include <hostrt.h>
#include "pci_write.h"

ULONG HalpMinPciBus, HalpMaxPciBus;
BUS_HANDLER HalpFakePciBusHandler;
static ULONG Reads;
static struct { UCHAR Bus, Device, Function, HeaderType, Secondary, Subordinate; } Present[8];
static ULONG Count;

VOID NTAPI HalpReadPCIConfig(PBUS_HANDLER BusHandler, PCI_SLOT_NUMBER Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    PPCI_COMMON_HEADER Header = Buffer;
    ULONG i;

    Reads++;
    HOST_CHECK(Offset == 0 && Length == PCI_COMMON_HDR_LENGTH);
    RtlFillMemory(Buffer, Length, 0xFF);
    for (i = 0; i < Count; i++)
    {
        if (Present[i].Bus != BusHandler->BusNumber || Present[i].Device != Slot.u.bits.DeviceNumber || Present[i].Function != Slot.u.bits.FunctionNumber)
            continue;
        RtlZeroMemory(Buffer, Length);
        Header->VendorID = 0x1022;
        Header->HeaderType = Present[i].HeaderType;
        Header->u.type1.SecondaryBus = Present[i].Secondary;
        Header->u.type1.SubordinateBus = Present[i].Subordinate;
    }
}

static BUS_HANDLER Handler;
static PCIPBUSDATA BusData;
static SUPPORTED_RANGES Ranges;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Size, ULONG Tag) { return malloc(Size); }
VOID NTAPI ExFreePoolWithTag(PVOID Memory, ULONG Tag) { free(Memory); }

BOOLEAN NTAPI
HalpTranslateBusAddress(INTERFACE_TYPE Type, ULONG Bus, PHYSICAL_ADDRESS Address, PULONG Space, PPHYSICAL_ADDRESS Cpu)
{
    *Cpu = Address;
    return TRUE;
}

static PBUS_HANDLER FASTCALL NoHandler(INTERFACE_TYPE InterfaceType, ULONG BusNumber)
{
    return Handler.BusData ? &Handler : NULL;
}

HAL_PRIVATE_DISPATCH HalPrivateDispatchTable;

static void Add(UCHAR Bus, UCHAR Device, UCHAR Function, UCHAR HeaderType, UCHAR Secondary, UCHAR Subordinate)
{
    Present[Count].Bus = Bus;
    Present[Count].Device = Device;
    Present[Count].Function = Function;
    Present[Count].HeaderType = HeaderType;
    Present[Count].Secondary = Secondary;
    Present[Count].Subordinate = Subordinate;
    Count++;
}

static ULONG ConfigureRoot(ULONG Segment, ULONG Bus, ULONG Start, ULONG End, ULONG Known)
{
    HAL_ACPI_PCI_ROOT_INFO Info = { 0 };

    Reads = 0;
    Info.Segment = Segment;
    Info.Bus = Bus;
    Info.BusRangePresent = TRUE;
    Info.BusStart = Start;
    Info.BusEnd = End;
    HalpMinPciBus = 0;
    HalpMaxPciBus = Known;
    HalpConfigurePciRootBridge(&Info);
    Count = 0;
    HOST_CHECK(HalpMinPciBus == 0);
    return HalpMaxPciBus;
}

static ULONG Configure(ULONG Start, ULONG End, ULONG Known)
{
    return ConfigureRoot(0, Start, Start, End, Known);
}

static void Expect(const char *What, ULONG Limit, ULONG Expected)
{
    HOST_CHECK_MSG(Limit == Expected, "%s: the last bus is %u, not %u", What, (unsigned)Limit, (unsigned)Expected);
}

BOOLEAN HalpPCIConfigInitialized = TRUE;
static BOOLEAN Refuse;

ULONG NTAPI
HalpSetPCIData(PBUS_HANDLER Handler, PBUS_HANDLER Root, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    HOST_CHECK(Handler == Root && Handler->BusNumber == Present[0].Bus && Slot == 1);
    HOST_CHECK(Offset == FIELD_OFFSET(PCI_COMMON_HEADER, u.type1.PrimaryBus) && Length == sizeof(ULONG));
    if (!Refuse)
    {
        Present[0].Secondary = ((PUCHAR)Buffer)[1];
        Present[0].Subordinate = ((PUCHAR)Buffer)[2];
    }
    return Length;
}

static VOID
TestPublish(VOID)
{
    const ULONG Offset = FIELD_OFFSET(PCI_COMMON_HEADER, u.type1.PrimaryBus);
    UCHAR Buses[] = {0, 130, 131, 0};

    HalpMaxPciBus = 4;
    Add(0, 1, 0, PCI_BRIDGE_TYPE, 0, 0);
    Refuse = TRUE;
    HOST_CHECK(HalSetBusDataByOffset(PCIConfiguration, 0, 1, Buses, Offset, sizeof(Buses)) == sizeof(Buses));
    Expect("refused", HalpMaxPciBus, 4);
    Refuse = FALSE;
    Present[0].HeaderType = PCI_DEVICE_TYPE;
    HOST_CHECK(HalSetBusDataByOffset(PCIConfiguration, 0, 1, Buses, Offset, sizeof(Buses)) == sizeof(Buses));
    Expect("BAR2", HalpMaxPciBus, 4);
    Present[0].HeaderType = PCI_BRIDGE_TYPE;
    HOST_CHECK(HalSetBusDataByOffset(PCIConfiguration, 0, 1, Buses, Offset, sizeof(Buses)) == sizeof(Buses));
    Expect("new bridge", HalpMaxPciBus, 131);
    Buses[1] = Buses[2] = 5;
    HOST_CHECK(HalSetBusDataByOffset(PCIConfiguration, 0, 1, Buses, Offset, sizeof(Buses)) == sizeof(Buses));
    Expect("another bridge below the limit", HalpMaxPciBus, 131);
    Present[0].Bus = Buses[0] = 5;
    Buses[1] = 132;
    Buses[2] = 133;
    HOST_CHECK(HalSetBusDataByOffset(PCIConfiguration, 5, 1, Buses, Offset, sizeof(Buses)) == sizeof(Buses));
    Expect("primary hard-wired to zero", HalpMaxPciBus, 133);
    Count = 0;
}

int main(void)
{
    HalHandlerForBus = NoHandler;
    TestPublish();

    Expect("no device", Configure(0, 0xFF, 0), 0);

    Add(0, 0, 0, 0x00, 9, 9);
    Expect("no bridge", Configure(0, 0xFF, 0), 0);

    /* A slot without a card: nothing on bus 5 at the start */
    Add(0, 1, 0, 0x01, 1, 1);
    Add(0, 31, 0, 0x01, 5, 5);
    Expect("empty slot", Configure(0, 0xFF, 1), 5);

    Add(0, 1, 0, 0x80, 0, 0);
    Add(0, 1, 7, 0x81, 2, 9);
    Expect("bridge in the last function, with buses in reserve", Configure(0, 0xFF, 2), 9);

    Add(0, 2, 0, 0x00, 0, 0);
    Add(0, 2, 1, 0x01, 3, 3);
    Expect("function of a device that has only one", Configure(0, 0xFF, 0), 0);

    Add(0, 3, 0, 0x02, 4, 7);
    Expect("CardBus bridge", Configure(0, 0xFF, 0), 7);

    Add(0x40, 1, 0, 0x01, 0x41, 0x42);
    Expect("second root", Configure(0x40, 0x7F, 5), 0x42);

    Expect("second root without a bridge", Configure(0x40, 0x7F, 5), 0x40);

    Add(0, 1, 0, 0x01, 1, 0x20);
    Expect("bridge past the range of its root", Configure(0, 0x1F, 0), 0x1F);

    Add(0, 1, 0, 0x01, 1, 2);
    Expect("bus known before", Configure(0, 0xFF, 6), 6);

    /* _BBN names the bus of the root, the resources of the root its range */
    Add(0x40, 1, 0, 0x01, 0x41, 0x44);
    Add(0x3F, 1, 0, 0x01, 0x60, 0x60);
    Expect("root whose bus is not the first of its range", ConfigureRoot(0, 0x40, 0x3F, 0x7F, 5), 0x44);

    /* Another segment has buses of its own under the same numbers */
    Add(0, 1, 0, 0x01, 1, 0x30);
    Expect("root of another segment", ConfigureRoot(1, 0, 0, 0xFF, 6), 6);
    HOST_CHECK_MSG(Reads == 0, "the first segment is read for a root of another one");
    HAL_ACPI_PCI_WINDOW Windows[42] = {0};
    HAL_ACPI_PCI_ROOT_INFO Info = {.WindowCount = RTL_NUMBER_OF(Windows), .Windows = Windows, .BusEnd = 5, .BusRangePresent = TRUE};
    PHYSICAL_ADDRESS Address, Cpu;
    ULONG Space = 0;

    Handler.BusData = &BusData;
    Handler.BusAddresses = &Ranges;
    HalPciTranslateBusAddress = HalpTranslateBusAddress;
    for (ULONG I = 0; I < Info.WindowCount; ++I)
    {
        Windows[I].Base = 0x1000ULL * I;
        Windows[I].Limit = Windows[I].Base + 0xfff;
        Windows[I].Translation = 0x400000000;
        Windows[I].Io = I % 3 == 0;
        Windows[I].Prefetchable = I % 3 == 2;
        Windows[I].TypeTranslation = I == 3 || I == 6;
        if (!I)
            Windows[I].Translation = 0x1000;
        if (I == 6)
            Windows[I].Translation = 0;
    }
    HalpConfigurePciRootBridge(&Info);
    HalpConfigurePciRootBridge(&Info);
    RtlZeroMemory(Windows, sizeof(Windows));
    HOST_CHECK(Ranges.NoIO == 14 && Ranges.NoMemory == 14 && Ranges.NoPrefetchMemory == 14);
    PSUPPORTED_RANGE Range = &Ranges.Memory;
    for (ULONG I = 0; I < 14; ++I)
    {
        HOST_CHECK(Range && Range->Base == 0x1000LL * (I * 3 + 1) && Range->Limit == Range->Base + 0xfff);
        if (!Range)
            break;
        Range = Range->Next;
    }
    HOST_CHECK(!Range);
    Space = 1;
    Address.QuadPart = 0x40;
    HOST_CHECK(HalPciTranslateBusAddress(PCIBus, 4, Address, &Space, &Cpu) && Cpu.QuadPart == 0x1040 && Space == 1);
    HOST_CHECK(Ranges.IO.SystemAddressSpace == 1 && Ranges.IO.SystemBase == 0x1000);
    Space = 1;
    Address.QuadPart = 0x30ff;
    HOST_CHECK(HalPciTranslateBusAddress(PCIBus, 4, Address, &Space, &Cpu) && Cpu.QuadPart == 0x4000030ff && !Space);
    Space = 1;
    Address.QuadPart = 0x6001;
    HOST_CHECK(HalPciTranslateBusAddress(PCIBus, 4, Address, &Space, &Cpu) && Cpu.QuadPart == 0x6001 && !Space);
    HOST_CHECK(Ranges.IO.Next && !Ranges.IO.Next->SystemAddressSpace && Ranges.IO.Next->Next && !Ranges.IO.Next->Next->SystemAddressSpace);
    Space = 0;
    Address.QuadPart = 0x29ffe;
    HOST_CHECK(HalPciTranslateBusAddress(PCIBus, 4, Address, &Space, &Cpu) && Cpu.QuadPart == 0x400029ffe && !Space);
    HOST_CHECK(HalPciTranslateBusAddress(PCIBus, 6, Address, &Space, &Cpu) && Cpu.QuadPart == Address.QuadPart);
    return HOST_CHECK_DONE();
}
