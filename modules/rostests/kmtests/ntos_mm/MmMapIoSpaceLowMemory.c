/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MmMapIoSpaceEx once MmAllocatePagesForMdlEx can take no more physical pages
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define TAG_MIL 'lImK'
#define MAP_BYTES (2 * 1024 * 1024)
#define MAP_PAGES (MAP_BYTES / PAGE_SIZE - 1)
#define MAPS 64
#define DRAIN_BYTES (16 * 1024 * 1024)
#define DRAIN_SPARE 256

typedef PVOID (NTAPI *PMM_MAP_IO_SPACE_EX)(PHYSICAL_ADDRESS, SIZE_T, ULONG);

static
ULONG
AvailablePages(VOID)
{
    SYSTEM_PERFORMANCE_INFORMATION Performance;

    RtlZeroMemory(&Performance, sizeof(Performance));
    if (!NT_SUCCESS(ZwQuerySystemInformation(SystemPerformanceInformation, &Performance, sizeof(Performance), NULL)))
        return 0;

    return Performance.AvailablePages;
}

static
ULONG
MapMany(
    _In_ PMM_MAP_IO_SPACE_EX pMmMapIoSpaceEx,
    _In_ PHYSICAL_ADDRESS Physical,
    _Out_writes_(Count) PUCHAR *Va,
    _In_ ULONG Count)
{
    ULONG Mapped;

    for (Mapped = 0; Mapped < Count; Mapped++)
    {
        Va[Mapped] = pMmMapIoSpaceEx(Physical, MAP_PAGES * PAGE_SIZE, PAGE_READWRITE);
        if (Va[Mapped] == NULL)
            break;
    }

    return Mapped;
}

static
ULONG
CheckAndUnmap(
    _In_reads_(Count) PUCHAR *Va,
    _In_ ULONG Count)
{
    ULONG Wrong = 0;
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        if (Va[i][0] != 0xA5 || Va[i][MAP_PAGES * PAGE_SIZE - 1] != 0x5A)
            Wrong++;
        MmUnmapIoSpace(Va[i], MAP_PAGES * PAGE_SIZE);
    }

    return Wrong;
}

START_TEST(MmMapIoSpaceLowMemory)
{
    PHYSICAL_ADDRESS Low, High, Skip, Physical;
    PMM_MAP_IO_SPACE_EX pMmMapIoSpaceEx;
    PUCHAR Va[MAPS];
    ULONG Mapped, Limit;
    ULONG Before, After, Count, i;
    ULONG64 Drained = 0;
    PUCHAR Target;
    PMDL *Mdls;

    pMmMapIoSpaceEx = (PMM_MAP_IO_SPACE_EX)KmtGetSystemRoutineAddress(L"MmMapIoSpaceEx");
    if (skip(pMmMapIoSpaceEx != NULL, "MmMapIoSpaceEx is not exported\n"))
        return;

    Low.QuadPart = 0;
    High.QuadPart = -1;
    Skip.QuadPart = 0;
    Target = MmAllocateContiguousMemorySpecifyCache(MAP_BYTES, Low, High, Skip, MmCached);
    ok(Target != NULL, "no contiguous target\n");
    if (Target == NULL)
        return;

    Target[PAGE_SIZE] = 0xA5;
    Target[MAP_BYTES - 1] = 0x5A;
    Physical = MmGetPhysicalAddress(Target + PAGE_SIZE);

    Before = AvailablePages();
    ok(Before != 0, "No available pages\n");
    Limit = Before / (DRAIN_BYTES / PAGE_SIZE) + DRAIN_SPARE;
    Mdls = ExAllocatePoolWithTag(NonPagedPoolNx, Limit * sizeof(PMDL), TAG_MIL);
    ok(Mdls != NULL, "no MDL array\n");
    if (Mdls == NULL)
    {
        MmFreeContiguousMemorySpecifyCache(Target, MAP_BYTES, MmCached);
        return;
    }
    RtlZeroMemory(Mdls, Limit * sizeof(PMDL));

    for (Count = 0; Count < Limit; Count++)
    {
        Mdls[Count] = MmAllocatePagesForMdlEx(Low, High, Skip, DRAIN_BYTES, MmCached, MM_DONT_ZERO_ALLOCATION);
        if (Mdls[Count] == NULL)
            break;
        Drained += MmGetMdlByteCount(Mdls[Count]) >> PAGE_SHIFT;
    }
    After = AvailablePages();
    ok(Count < Limit, "MmAllocatePagesForMdlEx never ran out\n");
    ok(Drained != 0, "MmAllocatePagesForMdlEx returned no page\n");

    Mapped = MapMany(pMmMapIoSpaceEx, Physical, Va, MAPS);

    ok_eq_ulong(Mapped, (ULONG)MAPS);
    ok_eq_ulong(CheckAndUnmap(Va, Mapped), 0UL);

    for (i = 0; i < Count; i++)
    {
        MmFreePagesFromMdl(Mdls[i]);
        ExFreePool(Mdls[i]);
    }

    trace("available %lu, %I64u drained in %lu MDLs, available then %lu, now %lu\n", Before, Drained, Count, After,
          AvailablePages());
    ExFreePoolWithTag(Mdls, TAG_MIL);
    MmFreeContiguousMemorySpecifyCache(Target, MAP_BYTES, MmCached);
}
