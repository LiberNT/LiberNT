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
#define MAPPED_CHUNK (1024 * 1024)
#define MAPPED_CHUNKS 32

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

static PVOID AllocateProcessBuffer(PULONG Length)
{
    NTSTATUS Status;

    *Length = 0;
    Status = NtQuerySystemInformation(SystemProcessInformation, NULL, 0, Length);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);
    *Length += 0x10000;
    return RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, *Length);
}

static void Test_MappedFile(void)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    PVOID ProcessBuffer;
    ULONG ProcessLength, Before, After, Index, Page, Wrong = 0;
    PUCHAR Buffer, View;
    HANDLE File, Section;
    DWORD Written;
    SIZE_T Offset;

    ok(GetTempPathW(ARRAYSIZE(Directory), Directory) != 0, "GetTempPathW failed with %lu\n", GetLastError());
    ok(GetTempFileNameW(Directory, L"hfc", 0, Path) != 0, "GetTempFileNameW failed with %lu\n", GetLastError());
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                       FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    Buffer = VirtualAlloc(NULL, MAPPED_CHUNK, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(Buffer != NULL, "VirtualAlloc failed with %lu\n", GetLastError());
    for (Index = 0; Buffer != NULL && Index < MAPPED_CHUNKS; Index++)
    {
        for (Offset = 0; Offset < MAPPED_CHUNK; Offset += PAGE_SIZE)
            *(PULONG)(Buffer + Offset) = Index * (MAPPED_CHUNK / PAGE_SIZE) + (ULONG)(Offset / PAGE_SIZE);
        ok(WriteFile(File, Buffer, MAPPED_CHUNK, &Written, NULL) && Written == MAPPED_CHUNK,
           "WriteFile failed with %lu\n", GetLastError());
    }
    if (Buffer != NULL)
        VirtualFree(Buffer, 0, MEM_RELEASE);

    Section = CreateFileMappingW(File, NULL, PAGE_READONLY, 0, 0, NULL);
    ok(Section != NULL, "CreateFileMappingW failed with %lu\n", GetLastError());
    View = (Section != NULL) ? MapViewOfFile(Section, FILE_MAP_READ, 0, 0, 0) : NULL;
    ok(View != NULL, "MapViewOfFile failed with %lu\n", GetLastError());
    ProcessBuffer = AllocateProcessBuffer(&ProcessLength);
    ok(ProcessBuffer != NULL, "No memory for %lu bytes of process information\n", ProcessLength);
    if (View != NULL && ProcessBuffer != NULL && QueryHardFaults(ProcessBuffer, ProcessLength, &Before))
    {
        for (Index = 0; Index < MAPPED_CHUNKS; Index++)
        {
            Page = Index * (MAPPED_CHUNK / PAGE_SIZE);
            if (*(volatile ULONG *)(View + (SIZE_T)Page * PAGE_SIZE) != Page)
                Wrong++;
        }
        if (QueryHardFaults(ProcessBuffer, ProcessLength, &After))
        {
            trace("%lu hard faults for %u pages of a file not cached\n", After - Before, MAPPED_CHUNKS);
            ok(Wrong == 0, "%lu pages read wrong\n", Wrong);
            ok(After - Before >= MAPPED_CHUNKS, "%lu hard faults for %u pages of a file not cached\n",
               After - Before, MAPPED_CHUNKS);
        }
    }

    if (ProcessBuffer != NULL)
        RtlFreeHeap(RtlGetProcessHeap(), 0, ProcessBuffer);
    if (View != NULL)
        UnmapViewOfFile(View);
    if (Section != NULL)
        CloseHandle(Section);
    CloseHandle(File);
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
    ProcessBuffer = AllocateProcessBuffer(&ProcessLength);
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
    Test_MappedFile();
    Test_ReadBack();
}
