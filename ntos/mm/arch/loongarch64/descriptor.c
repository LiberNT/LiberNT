/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Describe the four-level LoongArch64 translation geometry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <mm/include/mm.h>
#include "archdef.h"
#include <mm/include/miarchcheck.h>

#define MI_LA_LEVEL(n) { MI_LA_LEVEL_SHIFT(n), MI_LA_TABLE_BITS, MI_LA_INDEX_MASK, MI_LA_INDEX_MASK + 1, 1 }

static MI_ARCH_DESCRIPTOR MiLaDescriptor =
{
    .ArchId = 0x6264,
    .Name = MI_ARCH_NAME,
    .PagingLevels = MI_ARCH_PAGING_LEVELS,
    .VirtualAddressBits = MI_ARCH_VA_BITS,
    .PhysicalAddressBits = MI_ARCH_PA_BITS,
    .PteBytes = MI_ARCH_PTE_BYTES,
    .PageSize = PAGE_SIZE,
    .PageShift = MI_ARCH_PAGE_SHIFT,
    .LargePageSize = 1ULL << MI_ARCH_L1_SHIFT,
    .LargePageLevel = MI_ARCH_LARGE_LEVEL,
    .Level = { MI_LA_LEVEL(0), MI_LA_LEVEL(1), MI_LA_LEVEL(2), MI_LA_LEVEL(3) },
    .UserAddressStart = MI_ALLOCATION_GRANULARITY,
    .UserAddressEnd = ~MI_LA_KERNEL_BASE - MI_ALLOCATION_GRANULARITY,
    .SystemAddressStart = MI_LA_KERNEL_BASE,
    .SystemAddressEnd = ~0ULL,
    .RequiresExplicitIcacheSync = TRUE,
    .HasCoherentDcache = TRUE,
    .HasAsidTagging = TRUE,
    .SupportsLargePages = TRUE,
    .HasExecuteNever = TRUE,
    .HasGlobalPages = TRUE,
    .SystemReservedEnd = MI_LA_KERNEL_BASE + (1ULL << MI_ARCH_L3_SHIFT),
    .SharedUserDataReadOnly = TRUE,
    .SessionTopLevelEntries = 1
};

VOID
MiLaConfigurePageSizes(ULONG64 PageSizes)
{
    MI_ASSERT(PageSizes & PAGE_SIZE);
    MI_ASSERT(MiLaDescriptor.LargePageSize == (1ULL << MI_ARCH_L1_SHIFT));
    MiLaDescriptor.SupportsLargePages = !!(PageSizes & (MiLaDescriptor.LargePageSize >> 1));
}

const MI_ARCH_DESCRIPTOR *
MiArchDescribe(VOID)
{
    return &MiLaDescriptor;
}
