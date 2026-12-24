/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ranges a PCI-to-PCI bridge forwards to the bus below it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"

/* Low bits of the base and limit registers (PCI-to-PCI Bridge Architecture Specification 1.2, 3.2.5.6 and 3.2.5.9) */
#define WINDOW_KIND_MASK 0xF
#define WINDOW_KIND_WIDE 1

#define PORT_WINDOW_UNIT 0x1000

static VOID
LbpAddWindow(PBUS_DEVICE Device, PCM_PARTIAL_RESOURCE_LIST List, UCHAR Type, USHORT Flags, ULONGLONG Base, ULONGLONG Limit)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Window = &List->PartialDescriptors[List->Count];
    ULONGLONG Length;
    NTSTATUS Status;

    /* A closed window has its base above its limit, and one the bridge does not implement reads zero */
    if (Base > Limit || !Base)
        return;
    Length = Limit - Base + 1;
    ASSERT(Length);
    Window->ShareDisposition = CmResourceShareDeviceExclusive;
    Window->Flags = Flags;
    Status = Length > CM_RESOURCE_MEMORY_LARGE_48_MAXLEN ? STATUS_INVALID_PARAMETER : RtlCmEncodeMemIoResource(Window, Type, Length, Base);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("PCI: bridge %lx:%lx.%lx forwards 0x%I64x-0x%I64x, which no resource can describe\n", Device->BusNumber,
                (ULONG)Device->SlotNumber.u.bits.DeviceNumber, (ULONG)Device->SlotNumber.u.bits.FunctionNumber, Base, Limit);
        RtlZeroMemory(Window, sizeof(*Window));
        return;
    }
    ASSERT(LbpIsWindow(Window->Type, Window->Flags));
    List->Count++;
}

/* TODO: the windows of a CardBus bridge, and the VGA ranges that Bridge Control forwards */
VOID
LbpAddWindows(PBUS_DEVICE Device, PCM_PARTIAL_RESOURCE_LIST List)
{
    PPCI_COMMON_CONFIG Config = &Device->PciConfig;
    ULONGLONG Base, Limit;

    ASSERT(Device->Pci && !Device->Fdo);
    ASSERT(PCI_CONFIGURATION_TYPE(Config) == PCI_BRIDGE_TYPE);
    if (Config->Command & PCI_ENABLE_IO_SPACE)
    {
        Base = (Config->u.type1.IOBase & ~WINDOW_KIND_MASK) << 8;
        Limit = ((Config->u.type1.IOLimit & ~WINDOW_KIND_MASK) << 8) | (PORT_WINDOW_UNIT - 1);
        if ((Config->u.type1.IOBase & WINDOW_KIND_MASK) == WINDOW_KIND_WIDE)
        {
            Base |= (ULONG)Config->u.type1.IOBaseUpper16 << 16;
            Limit |= (ULONG)Config->u.type1.IOLimitUpper16 << 16;
        }
        LbpAddWindow(Device, List, CmResourceTypePort,
                     CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_POSITIVE_DECODE | CM_RESOURCE_PORT_WINDOW_DECODE, Base, Limit);
    }
    if (!(Config->Command & PCI_ENABLE_MEMORY_SPACE))
        return;
    Base = (ULONG)(Config->u.type1.MemoryBase & ~WINDOW_KIND_MASK) << 16;
    Limit = ((ULONG)(Config->u.type1.MemoryLimit & ~WINDOW_KIND_MASK) << 16) | (LBP_MEMORY_WINDOW_UNIT - 1);
    LbpAddWindow(Device, List, CmResourceTypeMemory, CM_RESOURCE_MEMORY_READ_WRITE | CM_RESOURCE_MEMORY_WINDOW_DECODE, Base, Limit);

    Base = (ULONG)(Config->u.type1.PrefetchBase & ~WINDOW_KIND_MASK) << 16;
    Limit = ((ULONG)(Config->u.type1.PrefetchLimit & ~WINDOW_KIND_MASK) << 16) | (LBP_MEMORY_WINDOW_UNIT - 1);
    if ((Config->u.type1.PrefetchBase & WINDOW_KIND_MASK) == WINDOW_KIND_WIDE)
    {
        Base |= (ULONGLONG)Config->u.type1.PrefetchBaseUpper32 << 32;
        Limit |= (ULONGLONG)Config->u.type1.PrefetchLimitUpper32 << 32;
    }
    LbpAddWindow(Device, List, CmResourceTypeMemory,
                 CM_RESOURCE_MEMORY_READ_WRITE | CM_RESOURCE_MEMORY_WINDOW_DECODE | CM_RESOURCE_MEMORY_PREFETCHABLE, Base, Limit);
}
