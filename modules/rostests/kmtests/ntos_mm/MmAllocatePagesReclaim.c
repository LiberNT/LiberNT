/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Physical page allocations reclaim the clean mapped pages that fill the requested range
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

#define VIEW_SIZE (32 * 1024 * 1024)
#define VIEW_PAGES (VIEW_SIZE / PAGE_SIZE)
#define WRITE_SIZE (1024 * 1024)
#define RUN_PAGES 256
#define MINIMUM_RUN_PAGES 16

typedef enum _RECLAIM_KIND
{
    ReclaimSinglePages,
    ReclaimContiguousChunk,
    ReclaimContiguousMemory
} RECLAIM_KIND;

static PCSTR ReclaimName[] = { "single pages", "contiguous chunk", "contiguous memory" };

static
BOOLEAN
WriteBackingFile(
    _In_ HANDLE File)
{
    IO_STATUS_BLOCK Iosb;
    LARGE_INTEGER Offset;
    PUCHAR Buffer;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Index;

    Buffer = ExAllocatePoolWithTag(PagedPool, WRITE_SIZE, 'RPmK');
    ok(Buffer != NULL, "no buffer for the backing file\n");
    if (Buffer == NULL)
        return FALSE;
    for (Index = 0; Index < WRITE_SIZE; Index++)
        Buffer[Index] = (UCHAR)(Index / PAGE_SIZE + 1);

    for (Offset.QuadPart = 0; Offset.QuadPart < VIEW_SIZE && NT_SUCCESS(Status); Offset.QuadPart += WRITE_SIZE)
        Status = ZwWriteFile(File, NULL, NULL, NULL, &Iosb, Buffer, WRITE_SIZE, &Offset, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = ZwFlushBuffersFile(File, &Iosb);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
    ExFreePoolWithTag(Buffer, 'RPmK');
    return NT_SUCCESS(Status);
}

static
BOOLEAN
TouchView(
    _In_ PUCHAR View,
    _Out_writes_(VIEW_PAGES) PULONG64 Frames)
{
    ULONG Sum = 0, Expected = 0;
    ULONG Index;

    KmtStartSeh()
        for (Index = 0; Index < VIEW_PAGES; Index++)
            Sum += ((volatile UCHAR *)View)[(SIZE_T)Index * PAGE_SIZE];
    KmtEndSeh(STATUS_SUCCESS);

    for (Index = 0; Index < VIEW_PAGES; Index++)
    {
        Expected += (UCHAR)(Index % (WRITE_SIZE / PAGE_SIZE) + 1);
        Frames[Index] = (ULONG64)MmGetPhysicalAddress(View + (SIZE_T)Index * PAGE_SIZE).QuadPart >> PAGE_SHIFT;
    }
    ok_eq_ulong(Sum, Expected);
    return Sum == Expected;
}

static
ULONG
LongestRun(
    _In_reads_(VIEW_PAGES) const ULONG64 *Frames,
    _Out_ PULONG64 FirstFrame)
{
    ULONG Best = 0, Length = 0;
    ULONG Index;

    *FirstFrame = 0;
    for (Index = 0; Index < VIEW_PAGES; Index++)
    {
        if (Frames[Index] == 0)
        {
            Length = 0;
            continue;
        }
        Length = (Length != 0 && Frames[Index] == Frames[Index - 1] + 1) ? Length + 1 : 1;
        if (Length > Best)
        {
            Best = Length;
            *FirstFrame = Frames[Index] - Length + 1;
        }
    }
    return Best;
}

static
VOID
CheckReclaim(
    _In_ PUCHAR View,
    _In_ RECLAIM_KIND Kind)
{
    PHYSICAL_ADDRESS Low, High, Skip;
    PULONG64 Frames;
    ULONG64 First;
    ULONG Run;
    PMDL Mdl = NULL;
    PVOID Contiguous = NULL;
    BOOLEAN Allocated;

    Frames = ExAllocatePoolWithTag(NonPagedPool, VIEW_PAGES * sizeof(ULONG64), 'RPmK');
    ok(Frames != NULL, "no frame array\n");
    if (Frames == NULL)
        return;

    if (!TouchView(View, Frames))
    {
        ExFreePoolWithTag(Frames, 'RPmK');
        return;
    }
    Run = LongestRun(Frames, &First);
    ExFreePoolWithTag(Frames, 'RPmK');
    if (Run > RUN_PAGES)
        Run = RUN_PAGES;
    ok(Run >= MINIMUM_RUN_PAGES, "%s: the resident view has no run of %d physically consecutive pages\n",
       ReclaimName[Kind], MINIMUM_RUN_PAGES);
    if (Run < MINIMUM_RUN_PAGES)
        return;
    trace("%s: %lu resident view pages at frame %I64x\n", ReclaimName[Kind], Run, First);

    Low.QuadPart = (LONGLONG)(First << PAGE_SHIFT);
    High.QuadPart = (LONGLONG)(((First + Run) << PAGE_SHIFT) - 1);
    Skip.QuadPart = 0;
    switch (Kind)
    {
        case ReclaimSinglePages:
            Mdl = MmAllocatePagesForMdlEx(Low, High, Skip, (SIZE_T)Run << PAGE_SHIFT, MmCached,
                                          MM_ALLOCATE_FULLY_REQUIRED);
            break;
        case ReclaimContiguousChunk:
            Mdl = MmAllocatePagesForMdlEx(Low, High, Skip, (SIZE_T)Run << PAGE_SHIFT, MmCached,
                                          MM_ALLOCATE_FULLY_REQUIRED | MM_ALLOCATE_REQUIRE_CONTIGUOUS_CHUNKS);
            break;
        case ReclaimContiguousMemory:
            Contiguous = MmAllocateContiguousMemorySpecifyCache((SIZE_T)Run << PAGE_SHIFT, Low, High, Skip, MmCached);
            break;
    }

    Allocated = (Mdl != NULL || Contiguous != NULL);
    ok(Allocated, "%s: the %lu clean view pages filling the range were not reclaimed\n", ReclaimName[Kind], Run);
    if (Mdl != NULL)
    {
        ok_eq_ulong(MmGetMdlByteCount(Mdl), Run << PAGE_SHIFT);
        ok_eq_ulongptr((ULONG_PTR)(MmGetMdlPfnArray(Mdl)[0]), (ULONG_PTR)First);
        MmFreePagesFromMdl(Mdl);
        ExFreePool(Mdl);
    }
    if (Contiguous != NULL)
    {
        ok_eq_longlong(MmGetPhysicalAddress(Contiguous).QuadPart, Low.QuadPart);
        MmFreeContiguousMemory(Contiguous);
    }
}

START_TEST(MmAllocatePagesReclaim)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\SystemRoot\\Temp\\kmtest_mmreclaim.bin");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Iosb;
    LARGE_INTEGER SectionSize;
    HANDLE File = NULL, Section = NULL;
    PVOID View = NULL;
    SIZE_T ViewSize = 0;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwCreateFile(&File, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &Attributes, &Iosb, NULL,
                          FILE_ATTRIBUTE_TEMPORARY, 0, FILE_OVERWRITE_IF,
                          FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE | FILE_DELETE_ON_CLOSE, NULL, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    if (WriteBackingFile(File))
    {
        SectionSize.QuadPart = VIEW_SIZE;
        Status = ZwCreateSection(&Section, SECTION_MAP_READ | SECTION_QUERY, NULL, &SectionSize, PAGE_READONLY,
                                 SEC_COMMIT, File);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
    if (Section != NULL)
    {
        Status = ZwMapViewOfSection(Section, NtCurrentProcess(), &View, 0, 0, NULL, &ViewSize, ViewUnmap, 0,
                                    PAGE_READONLY);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
    if (View != NULL)
    {
        CheckReclaim(View, ReclaimSinglePages);
        CheckReclaim(View, ReclaimContiguousChunk);
        CheckReclaim(View, ReclaimContiguousMemory);

        Status = ZwUnmapViewOfSection(NtCurrentProcess(), View);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
    if (Section != NULL)
        ObCloseHandle(Section, KernelMode);
    ObCloseHandle(File, KernelMode);
}
