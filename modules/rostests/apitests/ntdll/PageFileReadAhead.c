/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that private pages paged out to the paging file are read back in clusters
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define FILL_CHUNK (16 * 1024 * 1024)
#define FILL_MAX_CHUNKS 192
#define READ_BACK_CHUNKS 4

static PUCHAR FillChunks[FILL_MAX_CHUNKS];

static BOOLEAN HasPagingFile(void)
{
    PSYSTEM_PAGEFILE_INFORMATION Buffer;
    ULONG Length = 0x10000;
    NTSTATUS Status;
    BOOLEAN Found;

    Buffer = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, Length);
    if (Buffer == NULL)
        return FALSE;
    Status = NtQuerySystemInformation(SystemPageFileInformation, Buffer, Length, &Length);
    Found = (BOOLEAN)(NT_SUCCESS(Status) && Length != 0 && Buffer->TotalSize != 0);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
    return Found;
}

static BOOLEAN QueryPerformance(PSYSTEM_PERFORMANCE_INFORMATION Performance)
{
    NTSTATUS Status;

    Status = NtQuerySystemInformation(SystemPerformanceInformation, Performance, sizeof(*Performance), NULL);
    ok_hex(Status, STATUS_SUCCESS);
    return NT_SUCCESS(Status);
}

static ULONG FillPhysicalMemory(void)
{
    MEMORYSTATUSEX Memory = { sizeof(Memory) };
    ULONGLONG Target;
    ULONG Count = 0;
    SIZE_T Offset;

    ok(GlobalMemoryStatusEx(&Memory), "GlobalMemoryStatusEx failed with %lu\n", GetLastError());
    Target = Memory.ullTotalPhys + Memory.ullTotalPhys / 2;
    while (Count < FILL_MAX_CHUNKS && (ULONGLONG)Count * FILL_CHUNK < Target)
    {
        FillChunks[Count] = VirtualAlloc(NULL, FILL_CHUNK, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (FillChunks[Count] == NULL)
            break;
        for (Offset = 0; Offset < FILL_CHUNK; Offset += PAGE_SIZE)
            *(volatile ULONG *)(FillChunks[Count] + Offset) = (ULONG)(Offset ^ Count);
        Count++;
    }
    trace("%lu MB written of %I64u MB of physical memory\n", Count * (FILL_CHUNK >> 20), Memory.ullTotalPhys >> 20);
    return Count;
}

static void Test_ReadBack(void)
{
    SYSTEM_PERFORMANCE_INFORMATION Before, After;
    ULONG Chunk, Count, Wrong = 0, Pages, Ios;
    SIZE_T Offset;

    if (!HasPagingFile())
    {
        skip("No paging file\n");
        return;
    }

    Count = FillPhysicalMemory();
    ok(Count > READ_BACK_CHUNKS, "Only %lu chunks committed\n", Count);
    if (Count > READ_BACK_CHUNKS && QueryPerformance(&Before))
    {
        for (Chunk = 0; Chunk < READ_BACK_CHUNKS; Chunk++)
        {
            for (Offset = 0; Offset < FILL_CHUNK; Offset += PAGE_SIZE)
            {
                if (*(volatile ULONG *)(FillChunks[Chunk] + Offset) != (ULONG)(Offset ^ Chunk))
                    Wrong++;
            }
        }
        if (QueryPerformance(&After))
        {
            Pages = After.PageReadCount - Before.PageReadCount;
            Ios = After.PageReadIoCount - Before.PageReadIoCount;
            trace("%lu pages read in %lu I/Os for %lu MB read back\n", Pages, Ios, (ULONG)(READ_BACK_CHUNKS * (FILL_CHUNK >> 20)));
            ok(Wrong == 0, "%lu pages read back wrong\n", Wrong);
            if (Pages < (READ_BACK_CHUNKS * FILL_CHUNK / PAGE_SIZE) / 4)
                skip("Only %lu pages came back from the paging file\n", Pages);
            else
                ok(Pages >= 2 * Ios, "%lu pages read in %lu I/Os\n", Pages, Ios);
        }
    }

    while (Count > 0)
    {
        Count--;
        VirtualFree(FillChunks[Count], 0, MEM_RELEASE);
        FillChunks[Count] = NULL;
    }
}

START_TEST(PageFileReadAhead)
{
    Test_ReadBack();
}
