/*
 * PROJECT:     LiberNT PCI bus driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCIe MSI doorbell vs. downstream memory-window overlap checks
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#ifndef _PCI_MSI_WINDOW_H_
#define _PCI_MSI_WINDOW_H_

static __inline BOOLEAN
PciAddressInInclusiveRange(
    _In_ ULONGLONG Address,
    _In_ ULONGLONG Start,
    _In_ ULONGLONG End)
{
    return (Start <= End) && (Address >= Start) && (Address <= End);
}

static __inline BOOLEAN
PciAddressOverlapsMemoryWindow(
    _In_ ULONGLONG Address,
    _In_ ULONGLONG Base,
    _In_ ULONGLONG Length)
{
    return (Length != 0) && (Address >= Base) && ((Address - Base) < Length);
}

/*
 * Check whether an upstream MSI/MSI-X write to Address falls inside a Type 1
 * PCI-to-PCI bridge's non-prefetchable or prefetchable downstream memory window.
 * Per the PCI Express Base Specification, upstream memory writes targeting a
 * bridge's own downstream aperture are not forwarded toward the root complex.
 */
static __inline BOOLEAN
PciType1BridgeMemoryWindowContainsAddress(
    _In_ const PCI_COMMON_CONFIG *BridgeConfig,
    _In_ ULONGLONG Address)
{
    ULONGLONG MemBase;
    ULONGLONG MemLimit;
    ULONGLONG PrefBase;
    ULONGLONG PrefLimit;

    if (!BridgeConfig ||
        PCI_CONFIGURATION_TYPE(BridgeConfig) != PCI_BRIDGE_TYPE)
    {
        return FALSE;
    }

    MemBase = ((ULONGLONG)BridgeConfig->u.type1.MemoryBase << 16) & 0xFFF00000ULL;
    MemLimit = ((ULONGLONG)BridgeConfig->u.type1.MemoryLimit << 16) | 0x000FFFFFULL;
    if (PciAddressInInclusiveRange(Address, MemBase, MemLimit))
        return TRUE;

    PrefBase = ((ULONGLONG)BridgeConfig->u.type1.PrefetchBase << 16) & 0xFFF00000ULL;
    PrefLimit = ((ULONGLONG)BridgeConfig->u.type1.PrefetchLimit << 16) | 0x000FFFFFULL;
    if ((BridgeConfig->u.type1.PrefetchBase & PCI_PREF_RANGE_TYPE_MASK) == PCI_PREF_RANGE_TYPE_64)
    {
        PrefBase |= ((ULONGLONG)BridgeConfig->u.type1.PrefetchBaseUpper32 << 32);
        PrefLimit |= ((ULONGLONG)BridgeConfig->u.type1.PrefetchLimitUpper32 << 32);
    }
    if (PciAddressInInclusiveRange(Address, PrefBase, PrefLimit))
        return TRUE;

    return FALSE;
}

/*
 * Check whether Address falls inside any preferred (currently programmed)
 * memory BAR descriptor of the endpoint itself.
 */
static __inline BOOLEAN
PciIoResourceDescriptorsOverlapAddress(
    _In_reads_opt_(Count) const IO_RESOURCE_DESCRIPTOR *Descriptors,
    _In_ ULONG Count,
    _In_ ULONGLONG Address)
{
    ULONG Index;

    if (!Descriptors || Count == 0)
        return FALSE;

    for (Index = 0; Index < Count; Index++)
    {
        const IO_RESOURCE_DESCRIPTOR *Desc = &Descriptors[Index];

        if (Desc->Option != IO_RESOURCE_PREFERRED)
            continue;

        if (Desc->Type != CmResourceTypeMemory &&
            Desc->Type != CmResourceTypeMemoryLarge)
        {
            continue;
        }

        if (PciAddressInInclusiveRange(Address,
                                       (ULONGLONG)Desc->u.Generic.MinimumAddress.QuadPart,
                                       (ULONGLONG)Desc->u.Generic.MaximumAddress.QuadPart))
        {
            return TRUE;
        }
    }

    return FALSE;
}

/*
 * Check whether Address falls inside any raw memory resource of a CM resource
 * list (e.g. BootResources / ResourceList on a PCI device node).
 */
static __inline BOOLEAN
PciCmResourceListOverlapsAddress(
    _In_opt_ const CM_RESOURCE_LIST *ResourceList,
    _In_ ULONGLONG Address)
{
    const CM_FULL_RESOURCE_DESCRIPTOR *Full;
    ULONG ListIndex;

    if (!ResourceList)
        return FALSE;

    Full = ResourceList->List;
    for (ListIndex = 0; ListIndex < ResourceList->Count;
         ListIndex++, Full = CmiGetNextResourceDescriptor(Full))
    {
        const CM_PARTIAL_RESOURCE_LIST *Partial =
            &Full->PartialResourceList;
        ULONG Index;

        for (Index = 0; Index < Partial->Count; Index++)
        {
            const CM_PARTIAL_RESOURCE_DESCRIPTOR *Desc = &Partial->PartialDescriptors[Index];
            ULONGLONG Base;
            ULONGLONG Length;

            if (Desc->Type == CmResourceTypeMemory)
            {
                Base = (ULONGLONG)Desc->u.Memory.Start.QuadPart;
                Length = (ULONGLONG)Desc->u.Memory.Length;
            }
            else if (Desc->Type == CmResourceTypeMemoryLarge)
            {
                Base = (ULONGLONG)Desc->u.Generic.Start.QuadPart;
                Length = (ULONGLONG)Desc->u.Generic.Length;
                if (Desc->Flags & CM_RESOURCE_MEMORY_LARGE_40)
                    Length <<= 8;
                else if (Desc->Flags & CM_RESOURCE_MEMORY_LARGE_48)
                    Length <<= 16;
                else if (Desc->Flags & CM_RESOURCE_MEMORY_LARGE_64)
                    Length <<= 32;
            }
            else
            {
                continue;
            }

            if (PciAddressOverlapsMemoryWindow(Address, Base, Length))
                return TRUE;
        }
    }

    return FALSE;
}

#endif /* _PCI_MSI_WINDOW_H_ */
