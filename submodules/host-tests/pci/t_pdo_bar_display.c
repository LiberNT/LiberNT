/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     No processor can reach the boot display while the PCI driver sizes the registers that decode it
 * COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>
 */

#include "drivers/bus/pci/pdo.c"
#include "drivers/bus/pci/config.c"
#include <hostrt.h>

BOOLEAN HasDebuggingDevice;

#define TEST_BAR        0xF8000000UL
#define TEST_BAR_SIZE   0x04000000UL

static PCI_COMMON_CONFIG Config;
static ULONG FirstBarSize;
static ULONG Rendezvous, RendezvousCount, LostWrites;

/* The kernel runs the worker on every processor, so nothing else runs until it returns */
ULONG_PTR NTAPI KeIpiGenericCall(PKIPI_BROADCAST_WORKER Worker, ULONG_PTR Context)
{
    ULONG_PTR Result;

    Rendezvous++;
    RendezvousCount++;
    Result = Worker(Context);
    Rendezvous--;
    return Result;
}

KAFFINITY NTAPI KeQueryActiveProcessors(VOID)
{
    return 1;
}

/* Another processor draws the boot logo between any two configuration accesses */
static VOID DrawFromOtherProcessor(VOID)
{
    if (Rendezvous == 0 &&
        (!(Config.Command & PCI_ENABLE_MEMORY_SPACE) || (Config.u.type0.BaseAddresses[0] & PCI_ADDRESS_MEMORY_ADDRESS_MASK) != TEST_BAR))
    {
        LostWrites++;
    }
}

ULONG NTAPI HalGetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    (void)Type; (void)Bus; (void)Slot;
    DrawFromOtherProcessor();
    RtlCopyMemory(Buffer, (PUCHAR)&Config + Offset, Length);
    return Length;
}

ULONG NTAPI HalSetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    (void)Type; (void)Bus; (void)Slot;
    RtlCopyMemory((PUCHAR)&Config + Offset, Buffer, Length);
    if (Offset == FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses))
        Config.u.type0.BaseAddresses[0] &= ~(FirstBarSize - 1);
    DrawFromOtherProcessor();
    return Length;
}

#ifdef _M_ARM64
ULONG NTAPI HalGetPciConfigDataByOffset(USHORT Segment, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    return HalGetBusDataByOffset(PCIConfiguration, Bus, Slot, Buffer, Offset, Length);
}

ULONG NTAPI HalSetPciConfigDataByOffset(USHORT Segment, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    return HalSetBusDataByOffset(PCIConfiguration, Bus, Slot, Buffer, Offset, Length);
}
#endif

static VOID Size(PCSTR What, UCHAR BaseClass, UCHAR SubClass, UCHAR HeaderType, BOOLEAN Together)
{
    static PDO_DEVICE_EXTENSION Extension;
    static PCI_DEVICE Device;
    ULONGLONG Base, Length, Maximum;
    ULONG Flags;
    UCHAR Next;
    USHORT Command = PCI_ENABLE_IO_SPACE | PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER;

    RtlZeroMemory(&Extension, sizeof(Extension));
    RtlZeroMemory(&Device, sizeof(Device));
    RtlZeroMemory(&Config, sizeof(Config));
    Config.VendorID = 0x1414;
    Config.DeviceID = 0x5353;
    Config.Command = Command;
    Config.BaseClass = BaseClass;
    Config.SubClass = SubClass;
    Config.HeaderType = HeaderType;
    Config.u.type0.BaseAddresses[0] = TEST_BAR;
    FirstBarSize = TEST_BAR_SIZE;
    Device.PciConfig = Config;
    Extension.PciDevice = &Device;
    Rendezvous = RendezvousCount = LostWrites = 0;

    HOST_CHECK_MSG(PdoGetRangeLength(&Extension, 0, &Base, &Length, &Flags, &Next, &Maximum), "%s", What);
    HOST_CHECK_MSG(Base == TEST_BAR && Length == TEST_BAR_SIZE && Next == 1, "%s: base 0x%llx length 0x%llx", What, Base, Length);
    HOST_CHECK_MSG(Config.Command == Command && Config.u.type0.BaseAddresses[0] == TEST_BAR,
                   "%s: command 0x%x address 0x%x", What, Config.Command, Config.u.type0.BaseAddresses[0]);
    if (Together)
        HOST_CHECK_MSG(LostWrites == 0, "%s: the display was out of reach at %u accesses", What, LostWrites);
    HOST_CHECK_MSG((RendezvousCount != 0) == Together, "%s: %u rendezvous", What, RendezvousCount);

    /* The size is kept, so a function that is queried again is left alone */
    LostWrites = RendezvousCount = 0;
    HOST_CHECK_MSG(PdoGetRangeLength(&Extension, 0, &Base, &Length, &Flags, &Next, &Maximum) && Length == TEST_BAR_SIZE, "%s", What);
    HOST_CHECK_MSG(LostWrites == 0 && RendezvousCount == 0, "%s: sized again", What);
}

int main(void)
{
    Size("VGA controller", PCI_CLASS_DISPLAY_CTLR, PCI_SUBCLASS_VID_VGA_CTLR, PCI_DEVICE_TYPE, TRUE);
    Size("other display controller", PCI_CLASS_DISPLAY_CTLR, PCI_SUBCLASS_VID_OTHER, PCI_DEVICE_TYPE, TRUE);
    Size("VGA device from before class codes", PCI_CLASS_PRE_20, PCI_SUBCLASS_PRE_20_VGA, PCI_DEVICE_TYPE, TRUE);
    Size("PCI bridge", PCI_CLASS_BRIDGE_DEV, PCI_SUBCLASS_BR_PCI_TO_PCI, PCI_BRIDGE_TYPE, TRUE);
    Size("network controller", PCI_CLASS_NETWORK_CTLR, PCI_SUBCLASS_NET_ETHERNET_CTLR, PCI_DEVICE_TYPE, FALSE);
    return HOST_CHECK_DONE();
}
