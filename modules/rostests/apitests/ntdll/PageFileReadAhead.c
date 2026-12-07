/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that private pages paged out to the paging file are read back in clusters
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <psapi.h>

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

static BOOLEAN QueryHardFaults(PVOID Buffer, ULONG Length, PULONG HardFaults)
{
    PSYSTEM_PROCESS_INFORMATION Process = Buffer;
    NTSTATUS Status;

    Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, Length, NULL);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return FALSE;
    for (;;)
    {
        if (Process->UniqueProcessId == UlongToHandle(GetCurrentProcessId()))
        {
            *HardFaults = Process->HardFaultCount;
            return TRUE;
        }
        if (Process->NextEntryOffset == 0)
            break;
        Process = (PSYSTEM_PROCESS_INFORMATION)((PUCHAR)Process + Process->NextEntryOffset);
    }
    ok(FALSE, "Current process not listed\n");
    return FALSE;
}

static ULONG CountNonResidentPages(PPSAPI_WORKING_SET_EX_INFORMATION Pages, ULONG Count)
{
    NTSTATUS Status;
    ULONG Index, NonResident = 0;

    Status = NtQueryVirtualMemory(NtCurrentProcess(), NULL, MemoryWorkingSetExList, Pages, Count * sizeof(*Pages), NULL);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return 0;
    for (Index = 0; Index < Count; Index++)
    {
        if (!Pages[Index].VirtualAttributes.Valid)
            NonResident++;
    }
    return NonResident;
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
    const ULONG PageCount = READ_BACK_CHUNKS * (FILL_CHUNK / PAGE_SIZE);
    PPSAPI_WORKING_SET_EX_INFORMATION Pages;
    PVOID ProcessBuffer;
    ULONG ProcessLength = 0;
    ULONG Chunk, Count, Wrong = 0, NonResident, Before, After, HardFaults;
    SIZE_T Offset;
    NTSTATUS Status;

    if (!HasPagingFile())
    {
        skip("No paging file\n");
        return;
    }

    Pages = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, PageCount * sizeof(*Pages));
    ok(Pages != NULL, "No memory for %lu working set entries\n", PageCount);
    if (Pages == NULL)
        return;

    Count = FillPhysicalMemory();
    ok(Count > READ_BACK_CHUNKS, "Only %lu chunks committed\n", Count);
    Status = NtQuerySystemInformation(SystemProcessInformation, NULL, 0, &ProcessLength);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);
    ProcessLength += 0x10000;
    ProcessBuffer = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, ProcessLength);
    ok(ProcessBuffer != NULL, "No memory for %lu bytes of process information\n", ProcessLength);
    if (Count > READ_BACK_CHUNKS && ProcessBuffer != NULL)
    {
        for (Chunk = 0; Chunk < READ_BACK_CHUNKS; Chunk++)
        {
            for (Offset = 0; Offset < FILL_CHUNK; Offset += PAGE_SIZE)
                Pages[Chunk * (FILL_CHUNK / PAGE_SIZE) + Offset / PAGE_SIZE].VirtualAddress = FillChunks[Chunk] + Offset;
        }
        NonResident = CountNonResidentPages(Pages, PageCount);
        if (QueryHardFaults(ProcessBuffer, ProcessLength, &Before))
        {
            for (Chunk = 0; Chunk < READ_BACK_CHUNKS; Chunk++)
            {
                for (Offset = 0; Offset < FILL_CHUNK; Offset += PAGE_SIZE)
                {
                    if (*(volatile ULONG *)(FillChunks[Chunk] + Offset) != (ULONG)(Offset ^ Chunk))
                        Wrong++;
                }
            }
            if (QueryHardFaults(ProcessBuffer, ProcessLength, &After))
            {
                HardFaults = After - Before;
                trace("%lu hard faults for %lu of %lu pages not resident\n", HardFaults, NonResident, PageCount);
                ok(Wrong == 0, "%lu pages read back wrong\n", Wrong);
                if (NonResident < PageCount / 4)
                {
                    skip("Only %lu of %lu pages were out of the working set\n", NonResident, PageCount);
                }
                else
                {
                    ok(HardFaults != 0, "No hard fault for %lu pages not resident\n", NonResident);
                    ok(NonResident >= 2 * HardFaults, "%lu hard faults for %lu pages not resident\n", HardFaults, NonResident);
                }
            }
        }
    }

    if (ProcessBuffer != NULL)
        RtlFreeHeap(RtlGetProcessHeap(), 0, ProcessBuffer);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Pages);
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
