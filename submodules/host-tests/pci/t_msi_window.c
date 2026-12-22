/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify PCIe MSI doorbell vs. endpoint BAR and upstream bridge memory-window overlap checks
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include "drivers/bus/pci/pci.h"
#include "drivers/bus/pci/msi_window.h"
#include <hostrt.h>

int main(void)
{
    PCI_COMMON_CONFIG Bridge;
    IO_RESOURCE_DESCRIPTOR Descs[4];
    struct {
        CM_RESOURCE_LIST Base;
        CM_PARTIAL_RESOURCE_DESCRIPTOR Extra[3];
    } Cm;

    /* Basic range & overflow-safe window checks */
    HOST_CHECK(PciAddressInInclusiveRange(0x2FF00000ULL, 0x20000000ULL, 0x2FFFFFFFULL));
    HOST_CHECK(!PciAddressInInclusiveRange(0x2FF00000ULL, 0x30000000ULL, 0x3FFFFFFFULL));
    HOST_CHECK(!PciAddressInInclusiveRange(0x2FF00000ULL, 0x40000000ULL, 0x20000000ULL));

    HOST_CHECK(PciAddressOverlapsMemoryWindow(0x2FF00000ULL, 0x20000000ULL, 0x10000000ULL));
    HOST_CHECK(!PciAddressOverlapsMemoryWindow(0x30000000ULL, 0x20000000ULL, 0x10000000ULL));
    HOST_CHECK(!PciAddressOverlapsMemoryWindow(0x2FF00000ULL, 0x20000000ULL, 0ULL));
    /* High 64-bit wraparound must not falsely match */
    HOST_CHECK(PciAddressOverlapsMemoryWindow(0xFFFFFFFFFFFFFFFFULL, 0xFFFFFFFFFFFFF000ULL, 0x1000ULL));
    HOST_CHECK(!PciAddressOverlapsMemoryWindow(0x0ULL, 0xFFFFFFFFFFFFF000ULL, 0x2000ULL));

    /* NULL / Type 0 header rejected by bridge window check */
    HOST_CHECK(!PciType1BridgeMemoryWindowContainsAddress(NULL, 0x2FF00000ULL));
    RtlZeroMemory(&Bridge, sizeof(Bridge));
    Bridge.HeaderType = PCI_DEVICE_TYPE;
    HOST_CHECK(!PciType1BridgeMemoryWindowContainsAddress(&Bridge, 0x2FF00000ULL));

    /* Type 1 bridge with 64-bit prefetchable window 0x20000000..0x2FFFFFFF (LS7A2000 + HD 6450 GOP case) */
    RtlZeroMemory(&Bridge, sizeof(Bridge));
    Bridge.HeaderType = PCI_BRIDGE_TYPE;
    Bridge.u.type1.MemoryBase = 0x4110;
    Bridge.u.type1.MemoryLimit = 0x4110;
    Bridge.u.type1.PrefetchBase = 0x2000 | PCI_PREF_RANGE_TYPE_64;
    Bridge.u.type1.PrefetchLimit = 0x2FF0 | PCI_PREF_RANGE_TYPE_64;
    Bridge.u.type1.PrefetchBaseUpper32 = 0;
    Bridge.u.type1.PrefetchLimitUpper32 = 0;
    HOST_CHECK_MSG(PciType1BridgeMemoryWindowContainsAddress(&Bridge, 0x2FF00000ULL),
                   "bridge 64-bit prefetchable window 0x20000000..0x2FFFFFFF must overlap 0x2FF00000");
    HOST_CHECK_MSG(PciType1BridgeMemoryWindowContainsAddress(&Bridge, 0x41150000ULL),
                   "bridge non-prefetchable window 0x41100000..0x411FFFFF must overlap 0x41150000");
    HOST_CHECK_MSG(!PciType1BridgeMemoryWindowContainsAddress(&Bridge, 0xFEE00000ULL),
                   "x86 APIC doorbell 0xFEE00000 must not overlap 7A2000 bridge windows");

    /* Type 1 bridge with relocated prefetchable window 0x30000000..0x3FFFFFFF (clear of 0x2FF00000) */
    Bridge.u.type1.PrefetchBase = 0x3000 | PCI_PREF_RANGE_TYPE_64;
    Bridge.u.type1.PrefetchLimit = 0x3FF0 | PCI_PREF_RANGE_TYPE_64;
    HOST_CHECK_MSG(!PciType1BridgeMemoryWindowContainsAddress(&Bridge, 0x2FF00000ULL),
                   "relocated prefetchable window 0x30000000..0x3FFFFFFF must not overlap 0x2FF00000");

    /* High 64-bit prefetchable window above 4 GiB must not falsely match 32-bit doorbell */
    Bridge.u.type1.PrefetchBase = 0x2000 | PCI_PREF_RANGE_TYPE_64;
    Bridge.u.type1.PrefetchLimit = 0x2FF0 | PCI_PREF_RANGE_TYPE_64;
    Bridge.u.type1.PrefetchBaseUpper32 = 0x00000001;
    Bridge.u.type1.PrefetchLimitUpper32 = 0x00000001;
    HOST_CHECK_MSG(!PciType1BridgeMemoryWindowContainsAddress(&Bridge, 0x2FF00000ULL),
                   "above-4G prefetchable window must not overlap 32-bit doorbell");
    HOST_CHECK_MSG(PciType1BridgeMemoryWindowContainsAddress(&Bridge, 0x12FF00000ULL),
                   "above-4G prefetchable window must overlap matching 64-bit address");

    /* Disabled windows (base > limit) must never match */
    Bridge.u.type1.MemoryBase = 0xFFF0;
    Bridge.u.type1.MemoryLimit = 0x0000;
    Bridge.u.type1.PrefetchBase = 0xFFF0;
    Bridge.u.type1.PrefetchLimit = 0x0000;
    Bridge.u.type1.PrefetchBaseUpper32 = 0;
    Bridge.u.type1.PrefetchLimitUpper32 = 0;
    HOST_CHECK(!PciType1BridgeMemoryWindowContainsAddress(&Bridge, 0x2FF00000ULL));

    /* Preferred IO_RESOURCE_DESCRIPTOR checks ignore alternatives and ports */
    RtlZeroMemory(Descs, sizeof(Descs));
    Descs[0].Option = IO_RESOURCE_ALTERNATIVE;
    Descs[0].Type = CmResourceTypeMemory;
    Descs[0].u.Generic.MinimumAddress.QuadPart = 0x20000000LL;
    Descs[0].u.Generic.MaximumAddress.QuadPart = 0x2FFFFFFFLL;
    Descs[1].Option = IO_RESOURCE_PREFERRED;
    Descs[1].Type = CmResourceTypePort;
    Descs[1].u.Generic.MinimumAddress.QuadPart = 0x20000000LL;
    Descs[1].u.Generic.MaximumAddress.QuadPart = 0x2FFFFFFFLL;
    HOST_CHECK(!PciIoResourceDescriptorsOverlapAddress(NULL, 2, 0x2FF00000ULL));
    HOST_CHECK(!PciIoResourceDescriptorsOverlapAddress(Descs, 2, 0x2FF00000ULL));

    Descs[2].Option = IO_RESOURCE_PREFERRED;
    Descs[2].Type = CmResourceTypeMemory;
    Descs[2].u.Generic.MinimumAddress.QuadPart = 0x20000000LL;
    Descs[2].u.Generic.MaximumAddress.QuadPart = 0x2FFFFFFFLL;
    HOST_CHECK(PciIoResourceDescriptorsOverlapAddress(Descs, 3, 0x2FF00000ULL));
    HOST_CHECK(!PciIoResourceDescriptorsOverlapAddress(Descs, 3, 0x41000000ULL));

    /* CM_RESOURCE_LIST checks (standard + MemoryLarge 40-bit) */
    RtlZeroMemory(&Cm, sizeof(Cm));
    Cm.Base.Count = 1;
    Cm.Base.List[0].PartialResourceList.Count = 2;
    Cm.Base.List[0].PartialResourceList.PartialDescriptors[0].Type = CmResourceTypeMemory;
    Cm.Base.List[0].PartialResourceList.PartialDescriptors[0].u.Memory.Start.QuadPart = 0x41000000LL;
    Cm.Base.List[0].PartialResourceList.PartialDescriptors[0].u.Memory.Length = 0x4000;
    Cm.Base.List[0].PartialResourceList.PartialDescriptors[1].Type = CmResourceTypeMemoryLarge;
    Cm.Base.List[0].PartialResourceList.PartialDescriptors[1].Flags = CM_RESOURCE_MEMORY_LARGE_40;
    Cm.Base.List[0].PartialResourceList.PartialDescriptors[1].u.Generic.Start.QuadPart = 0x20000000LL;
    Cm.Base.List[0].PartialResourceList.PartialDescriptors[1].u.Generic.Length = 0x100000; /* 0x100000 << 8 = 256 MiB */
    HOST_CHECK(!PciCmResourceListOverlapsAddress(NULL, 0x2FF00000ULL));
    HOST_CHECK(PciCmResourceListOverlapsAddress(&Cm.Base, 0x2FF00000ULL));
    HOST_CHECK(!PciCmResourceListOverlapsAddress(&Cm.Base, 0x30000000ULL));

    {
        union {
            CM_RESOURCE_LIST Alignment;
            UCHAR Bytes[sizeof(CM_RESOURCE_LIST) + 3 * sizeof(CM_FULL_RESOURCE_DESCRIPTOR) + 16];
        } Storage = {0};
        PCM_RESOURCE_LIST List = &Storage.Alignment;
        PCM_FULL_RESOURCE_DESCRIPTOR First = List->List;
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Tail = First->PartialResourceList.PartialDescriptors + 1;
        PCM_FULL_RESOURCE_DESCRIPTOR Empty = (void *)((UCHAR *)(Tail + 1) + 16);
        PCM_FULL_RESOURCE_DESCRIPTOR Last = (void *)Empty->PartialResourceList.PartialDescriptors;
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Bar = Last->PartialResourceList.PartialDescriptors;
        List->Count = 3;
        First->PartialResourceList.Count = 2;
        Tail->Type = CmResourceTypeDeviceSpecific;
        Tail->u.DeviceSpecificData.DataSize = 16;
        Last->PartialResourceList.Count = 1;
        Bar->Type = CmResourceTypeMemory;
        Bar->u.Memory.Start.QuadPart = 0x2ff00000;
        Bar->u.Memory.Length = 4096;
        HOST_CHECK(PciCmResourceListOverlapsAddress(List, 0x2ff00fff));
        HOST_CHECK(!PciCmResourceListOverlapsAddress(List, 0x2ff01000));
    }

    return HOST_CHECK_DONE();
}
