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

ULONG HalpMinPciBus, HalpMaxPciBus;
BUS_HANDLER HalpFakePciBusHandler;
static struct { UCHAR Bus, Device, Function, HeaderType, Secondary, Subordinate; } Present[8];
static ULONG Count;

VOID NTAPI HalpReadPCIConfig(PBUS_HANDLER BusHandler, PCI_SLOT_NUMBER Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    PPCI_COMMON_HEADER Header = Buffer;
    ULONG i;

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

static PBUS_HANDLER FASTCALL NoHandler(INTERFACE_TYPE InterfaceType, ULONG BusNumber)
{
    return NULL;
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

static ULONG Configure(ULONG Start, ULONG End, ULONG Known)
{
    HAL_ACPI_PCI_ROOT_INFO Info = { 0 };

    Info.Bus = Start;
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

static void Expect(const char *What, ULONG Limit, ULONG Expected)
{
    HOST_CHECK_MSG(Limit == Expected, "%s: the last bus is %u, not %u", What, (unsigned)Limit, (unsigned)Expected);
}

int main(void)
{
    HalHandlerForBus = NoHandler;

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
    return HOST_CHECK_DONE();
}
