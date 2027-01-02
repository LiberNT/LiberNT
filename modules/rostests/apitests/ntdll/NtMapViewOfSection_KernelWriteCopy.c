/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a kernel write to a copy-on-write view makes a private copy on every processor
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"

#define ROUNDS 8
#define MADT_TABLE_ID 'CIPA'
#define MADT_ENTRIES 44
#define MADT_ENABLED 1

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

static
ULONG
CountFirmwareProcessors(VOID)
{
    static const struct
    {
        BYTE Type, FlagsOffset;
    } Kinds[] = { { 0x00, 4 }, { 0x09, 8 }, { 0x0b, 12 } };
    UINT Length = GetSystemFirmwareTable('ACPI', MADT_TABLE_ID, NULL, 0), Offset, Kind;
    ULONG Count = 0;
    PBYTE Table;

    if (Length <= MADT_ENTRIES)
        return 0;
    Table = HeapAlloc(GetProcessHeap(), 0, Length);
    if (Table == NULL)
        return 0;
    if (GetSystemFirmwareTable('ACPI', MADT_TABLE_ID, Table, Length) == Length)
    {
        for (Offset = MADT_ENTRIES; Offset + 2 <= Length && Table[Offset + 1] >= 2; Offset += Table[Offset + 1])
        {
            for (Kind = 0; Kind < _countof(Kinds); Kind++)
            {
                if (Table[Offset] == Kinds[Kind].Type && Offset + Kinds[Kind].FlagsOffset < Length &&
                    (Table[Offset + Kinds[Kind].FlagsOffset] & MADT_ENABLED))
                {
                    Count++;
                }
            }
        }
    }
    HeapFree(GetProcessHeap(), 0, Table);
    return min(Count, sizeof(DWORD_PTR) * 8);
}

static
ULONG
TestProcessors(
    _In_ DWORD_PTR Mask)
{
    ULONG Index, Tested = 0;

    for (Index = 0; Index < sizeof(DWORD_PTR) * 8; Index++)
    {
        if (!(Mask & ((DWORD_PTR)1 << Index)))
            continue;
        TestProcessor(Index);
        Tested++;
    }
    return Tested;
}

START_TEST(NtMapViewOfSection_KernelWriteCopy)
{
    DWORD_PTR ProcessMask, SystemMask, ThreadMask;
    ULONG Expected, Tested;
    BOOL Success;

    Success = GetProcessAffinityMask(GetCurrentProcess(), &ProcessMask, &SystemMask);
    ok(Success, "GetProcessAffinityMask failed %lu\n", GetLastError());
    if (!Success)
        return;
    ThreadMask = SetThreadAffinityMask(GetCurrentThread(), ProcessMask);
    ok(ThreadMask != 0, "SetThreadAffinityMask failed %lu\n", GetLastError());
    if (ThreadMask == 0)
        return;

    /* One processor alone, which passes on a uniprocessor kernel too */
    ok_eq_ulong(TestProcessors(ProcessMask & (~ProcessMask + 1)), 1UL);

    Expected = CountFirmwareProcessors();
    if (Expected == 0)
    {
        skip("The firmware does not list the processors\n");
    }
    else
    {
        Success = SetProcessAffinityMask(GetCurrentProcess(), SystemMask);
        ok(Success, "SetProcessAffinityMask failed %lu\n", GetLastError());
        Tested = TestProcessors(SystemMask);
        ok(Tested == Expected, "%lu processors run, the firmware lists %lu\n", Tested, Expected);
        trace("Tested %lu processors\n", Tested);
        ok(SetProcessAffinityMask(GetCurrentProcess(), ProcessMask), "error %lu\n", GetLastError());
    }
    ok(SetThreadAffinityMask(GetCurrentThread(), ThreadMask) != 0, "error %lu\n", GetLastError());
}
