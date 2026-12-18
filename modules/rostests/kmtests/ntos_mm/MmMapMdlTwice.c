/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A second system mapping of the same memory descriptor list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

START_TEST(MmMapMdlTwice)
{
    PHYSICAL_ADDRESS Low, High, Skip;
    volatile ULONG *First, *Second;
    PMDL Mdl;

    Low.QuadPart = Skip.QuadPart = 0;
    High.QuadPart = -1;
    Mdl = MmAllocatePagesForMdlEx(Low, High, Skip, 2 * PAGE_SIZE, MmCached, MM_ALLOCATE_FULLY_REQUIRED);
    if (skip(Mdl != NULL, "No pages\n"))
        return;

    First = MmMapLockedPagesSpecifyCache(Mdl, KernelMode, MmCached, NULL, FALSE, NormalPagePriority | MdlMappingNoExecute);
    ok(First != NULL, "No first mapping\n");
    ok(Mdl->MdlFlags & MDL_MAPPED_TO_SYSTEM_VA, "Flags 0x%x\n", Mdl->MdlFlags);
    ok_eq_pointer(Mdl->MappedSystemVa, (PVOID)First);
    Second = MmMapLockedPagesSpecifyCache(Mdl, KernelMode, MmCached, NULL, FALSE, NormalPagePriority | MdlMappingNoExecute);
    ok(Second != NULL, "No second mapping\n");
    if (!skip(First != NULL && Second != NULL, "No mappings\n"))
    {
        /* Each call has a mapping of its own, and the list remembers the last one */
        ok(First != Second, "Both at %p\n", First);
        ok(Mdl->MdlFlags & MDL_MAPPED_TO_SYSTEM_VA, "Flags 0x%x\n", Mdl->MdlFlags);
        ok_eq_pointer(Mdl->MappedSystemVa, (PVOID)Second);
        First[0] = 0x12345678;
        First[PAGE_SIZE / sizeof(ULONG)] = 0x9abcdef0;
        ok_eq_hex(Second[0], 0x12345678UL);
        ok_eq_hex(Second[PAGE_SIZE / sizeof(ULONG)], 0x9abcdef0UL);

        MmUnmapLockedPages((PVOID)Second, Mdl);
        ok(!(Mdl->MdlFlags & MDL_MAPPED_TO_SYSTEM_VA), "Flags 0x%x\n", Mdl->MdlFlags);
        ok_eq_hex(First[0], 0x12345678UL);
        ok_eq_hex(First[PAGE_SIZE / sizeof(ULONG)], 0x9abcdef0UL);
        MmUnmapLockedPages((PVOID)First, Mdl);
        ok(!(Mdl->MdlFlags & MDL_MAPPED_TO_SYSTEM_VA), "Flags 0x%x\n", Mdl->MdlFlags);
    }
    MmFreePagesFromMdl(Mdl);
    ExFreePool(Mdl);
}
