/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test extended contiguous memory, MDL page, cache attribute and mapping routines
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

static LONG MapCalls;
static PVOID MappedVa;

static
VOID
NTAPI
TestMdlRoutine(
    _In_ PVOID DriverContext,
    _In_ PVOID Va)
{
    InterlockedIncrement(&MapCalls);
    MappedVa = Va;
    ok(DriverContext == (PVOID)0x55, "the routine context is %p\n", DriverContext);
    ok(*(volatile UCHAR *)Va == 0, "the mapped page is not zero\n");
}

START_TEST(MmExtras)
{
    PHYSICAL_ADDRESS Low, High, Skip, Boundary;
    SIZE_T Size = PAGE_SIZE * 2;
    PVOID Contiguous = NULL, Mapping;
    PPHYSICAL_MEMORY_RANGE Ranges;
    MEMORY_CACHING_TYPE CacheType = MmMaximumCacheType;
    PMDL Mdl;
    NTSTATUS Status;

    Low.QuadPart = 0;
    High.QuadPart = -1;
    Skip.QuadPart = 0;
    Boundary.QuadPart = 0;

    Status = MmAllocateContiguousMemoryEx(&Size, Low, High, Boundary, MM_ANY_NODE_OK, PAGE_READWRITE, NULL, 'cmTK', 0, &Contiguous);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Contiguous != NULL && Size >= PAGE_SIZE * 2, "contiguous memory %p, %Iu bytes\n", Contiguous, Size);
    if (NT_SUCCESS(Status))
    {
        Status = MmGetCacheAttribute(MmGetPhysicalAddress(Contiguous), &CacheType);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_int(CacheType, MmCached);
        MmFreeContiguousMemory(Contiguous);
    }
    Size = 0;
    Contiguous = (PVOID)1;
    Status = MmAllocateContiguousMemoryEx(&Size, Low, High, Boundary, MM_ANY_NODE_OK, PAGE_READWRITE, NULL, 'cmTK', 0, &Contiguous);
    ok(!NT_SUCCESS(Status) && Contiguous == NULL, "a zero-size request: %lx, %p\n", Status, Contiguous);

    Mapping = MmAllocateMappingAddressEx(PAGE_SIZE * 4, 'amTK', 0);
    ok(Mapping != NULL, "MmAllocateMappingAddressEx failed\n");
    if (Mapping) MmFreeMappingAddress(Mapping, 'amTK');

    Mdl = MmAllocatePartitionNodePagesForMdlEx(Low, High, Skip, PAGE_SIZE * 2, MmCached, 0, 0, NULL);
    ok(Mdl != NULL, "MmAllocatePartitionNodePagesForMdlEx failed\n");
    if (Mdl)
    {
        trace("freshly allocated pages are zero: %d\n", MmMdlPagesAreZero(Mdl));
        ok(!(Mdl->MdlFlags & MDL_MAPPED_TO_SYSTEM_VA), "MmMdlPagesAreZero left the MDL mapped: flags 0x%x\n", Mdl->MdlFlags);
        ok(MmAreMdlPagesCached(Mdl), "cached pages are not reported cached\n");
        ok_eq_int(MmMdlPageContentsState(Mdl, MmMdlPageContentsQuery), MmMdlPageContentsDynamic);
        ok_eq_int(MmMdlPageContentsState(Mdl, MmMdlPageContentsInvariant), MmMdlPageContentsInvariant);
        ok_eq_int(MmMdlPageContentsState(Mdl, MmMdlPageContentsQuery), MmMdlPageContentsInvariant);
        ok_eq_int(MmMdlPageContentsState(Mdl, MmMdlPageContentsDynamic), MmMdlPageContentsDynamic);

        MapCalls = 0;
        Status = MmMapMdl(Mdl, PAGE_READWRITE, TestMdlRoutine, (PVOID)0x55);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok(MapCalls == 1 && MappedVa != NULL, "the routine ran %ld times\n", MapCalls);

        MmFreePagesFromMdlEx(Mdl, 0);
        ExFreePool(Mdl);
    }

    Ranges = MmGetPhysicalMemoryRangesEx2(NULL, 0);
    ok(Ranges != NULL, "MmGetPhysicalMemoryRangesEx2 failed\n");
    if (Ranges)
    {
        ok(Ranges[0].NumberOfBytes.QuadPart != 0, "the first range is empty\n");
        ExFreePool(Ranges);
    }

    Status = MmGetCacheAttributeEx(MmGetPhysicalAddress(&Status), 1, &CacheType);
    trace("MmGetCacheAttributeEx with flag 1: %lx\n", Status);
    trace("MmIsDriverSuspectForVerifier: %d\n", MmIsDriverSuspectForVerifier(KmtDriverObject));
    trace("MmProtectDriverSection: %lx\n", MmProtectDriverSection((PVOID)TestMdlRoutine, PAGE_SIZE, 0));

    {
        SECTION_OBJECT_POINTERS Pointers = { 0 };
        LOGICAL Active = TRUE;

        ok_eq_hex(MmIsFileSectionActive(&Pointers, 0, &Active), STATUS_INVALID_PARAMETER);
        ok_eq_hex(MmIsFileSectionActive(&Pointers, MM_IS_FILE_SECTION_ACTIVE_USER, &Active), STATUS_INVALID_PARAMETER);
        ok_eq_hex(MmIsFileSectionActive(&Pointers, 0x80, &Active), STATUS_INVALID_PARAMETER);
        ok_eq_hex(MmIsFileSectionActive(&Pointers, MM_IS_FILE_SECTION_ACTIVE_IMAGE | MM_IS_FILE_SECTION_ACTIVE_DATA, &Active),
                  STATUS_INVALID_PARAMETER);
        Active = TRUE;
        trace("MmIsFileSectionActive(data): %lx, %d\n", MmIsFileSectionActive(&Pointers, MM_IS_FILE_SECTION_ACTIVE_DATA, &Active), Active);
    }
}
