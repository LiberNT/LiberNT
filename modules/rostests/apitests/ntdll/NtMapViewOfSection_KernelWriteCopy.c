/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a kernel write to a copy-on-write view makes a private copy on every processor
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"

#define ROUNDS 8

static
BOOLEAN
MoveToProcessor(
    _In_ ULONG Processor)
{
    if (!SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)1 << Processor))
        return FALSE;
    return GetCurrentProcessorNumber() == Processor;
}

static
VOID
TestProcessor(
    _In_ ULONG Processor)
{
    volatile ULONGLONG *Shared, *Copy;
    LARGE_INTEGER Time;
    NTSTATUS Status;
    HANDLE Section;
    ULONG Round;

    for (Round = 0; Round < ROUNDS; Round++)
    {
        Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 4096, NULL);
        ok(Section != NULL, "CreateFileMappingW failed %lu\n", GetLastError());
        if (Section == NULL)
            return;

        Shared = MapViewOfFile(Section, FILE_MAP_READ, 0, 0, 4096);
        Copy = MapViewOfFile(Section, FILE_MAP_COPY, 0, 0, 4096);
        ok(Shared != NULL && Copy != NULL, "MapViewOfFile failed %lu\n", GetLastError());
        if (Shared == NULL || Copy == NULL)
        {
            if (Shared != NULL) UnmapViewOfFile((PVOID)Shared);
            if (Copy != NULL) UnmapViewOfFile((PVOID)Copy);
            CloseHandle(Section);
            return;
        }

        ok(MoveToProcessor(Processor), "Could not run on processor %lu\n", Processor);
        ok_eq_ulonglong(*Copy, 0ULL);

        Status = NtQuerySystemTime((PLARGE_INTEGER)Copy);
        ok_ntstatus(Status, STATUS_SUCCESS);
        ok(GetCurrentProcessorNumber() == Processor, "Moved off processor %lu\n", Processor);

        Time.QuadPart = (LONGLONG)*Copy;
        ok(Time.QuadPart != 0, "Processor %lu: the kernel did not write the copy\n", Processor);
        ok(*Shared == 0, "Processor %lu round %lu: the kernel write reached the shared page (%I64x)\n",
           Processor, Round, *Shared);

        UnmapViewOfFile((PVOID)Copy);
        UnmapViewOfFile((PVOID)Shared);
        CloseHandle(Section);
    }
}

START_TEST(NtMapViewOfSection_KernelWriteCopy)
{
    DWORD_PTR ProcessMask, SystemMask;
    ULONG Index, Tested = 0;

    ok(GetProcessAffinityMask(GetCurrentProcess(), &ProcessMask, &SystemMask), "GetProcessAffinityMask failed\n");
    for (Index = 0; Index < sizeof(DWORD_PTR) * 8; Index++)
    {
        if (!(ProcessMask & ((DWORD_PTR)1 << Index)))
            continue;
        TestProcessor(Index);
        Tested++;
    }

    ok(Tested != 0, "No processor tested\n");
    trace("Tested %lu processors\n", Tested);
    SetThreadAffinityMask(GetCurrentThread(), ProcessMask);
}
