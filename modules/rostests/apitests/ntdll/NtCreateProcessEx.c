/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that NtCreateProcessEx keeps nothing of a process it could not create
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define FAILED_PROCESSES 32
#define PROCESS_MEMORY_TAG 'rPmM'

static
BOOLEAN
QueryBlocksInUse(
    _In_ ULONG Tag,
    _Out_ PLONGLONG InUse)
{
    PSYSTEM_POOLTAG_INFORMATION Info;
    ULONG Length = 0x20000, Index;
    NTSTATUS Status;

    *InUse = 0;
    for (;;)
    {
        Info = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length);
        if (!Info)
            return FALSE;
        Status = NtQuerySystemInformation(SystemPoolTagInformation, Info, Length, NULL);
        if (Status != STATUS_INFO_LENGTH_MISMATCH)
            break;
        RtlFreeHeap(RtlGetProcessHeap(), 0, Info);
        Length *= 2;
    }

    for (Index = 0; NT_SUCCESS(Status) && Index < Info->Count; Index++)
    {
        PSYSTEM_POOLTAG Entry = &Info->TagInfo[Index];

        if (Entry->TagUlong == Tag)
            *InUse += (LONGLONG)Entry->PagedAllocs + Entry->NonPagedAllocs - Entry->PagedFrees - Entry->NonPagedFrees;
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Info);
    return NT_SUCCESS(Status);
}

START_TEST(NtCreateProcessEx)
{
    LARGE_INTEGER Size;
    LONGLONG Before, After;
    HANDLE Section, Process;
    NTSTATUS Status;
    ULONG i;

    Size.QuadPart = 0x10000;
    Status = NtCreateSection(&Section, SECTION_ALL_ACCESS, NULL, &Size, PAGE_READWRITE, SEC_COMMIT, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    ok(QueryBlocksInUse(PROCESS_MEMORY_TAG, &Before), "no pool tags\n");
    for (i = 0; i < FAILED_PROCESSES; i++)
    {
        Process = NULL;
        Status = NtCreateProcessEx(&Process, PROCESS_ALL_ACCESS, NULL, NtCurrentProcess(), 0, Section, NULL, NULL, 0);
        ok_ntstatus(Status, STATUS_SECTION_NOT_IMAGE);
        ok(Process == NULL, "handle %p\n", Process);
    }
    ok(QueryBlocksInUse(PROCESS_MEMORY_TAG, &After), "no pool tags\n");
    ok(After - Before < FAILED_PROCESSES, "%I64d blocks are still in use\n", After - Before);
    NtClose(Section);
}
