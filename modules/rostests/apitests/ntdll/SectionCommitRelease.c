/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the commit of a paging file backed section is released with its last reference
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define SECTION_SIZE (256 * 1024 * 1024)
#define SECTION_PAGES (SECTION_SIZE / PAGE_SIZE)
#define ROUNDS 8
#define COMMIT_SLACK_PAGES 16384
#define AVAILABLE_SLACK_PAGES 16384
#define BATCH_PAGES 16384

typedef struct _COUNTERS
{
    ULONG Committed;
    ULONG Available;
    SIZE_T PagefileUsage;
} COUNTERS;

static BOOLEAN QueryCounters(COUNTERS *Counters)
{
    SYSTEM_PERFORMANCE_INFORMATION Performance;
    VM_COUNTERS Vm;
    NTSTATUS Status;

    Status = NtQuerySystemInformation(SystemPerformanceInformation, &Performance, sizeof(Performance), NULL);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Status = NtQueryInformationProcess(NtCurrentProcess(), ProcessVmCounters, &Vm, sizeof(Vm), NULL);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Counters->Committed = Performance.CommittedPages;
    Counters->Available = Performance.AvailablePages;
    Counters->PagefileUsage = Vm.PagefileUsage;
    return TRUE;
}

static void WriteRange(PUCHAR View, ULONG Seed, SIZE_T Start, SIZE_T End)
{
    SIZE_T Offset;

    for (Offset = Start; Offset < End; Offset += PAGE_SIZE)
        *(volatile ULONG *)(View + Offset) = (ULONG)(Offset >> PAGE_SHIFT) ^ Seed;
}

static void WritePages(PUCHAR View, ULONG Seed)
{
    WriteRange(View, Seed, 0, SECTION_SIZE);
}

static BOOLEAN BatchShowsInAvailable(PUCHAR View, ULONG Seed, SIZE_T Start, LONG *Drop)
{
    COUNTERS Before, After;

    if (!QueryCounters(&Before))
        return FALSE;
    WriteRange(View, Seed, Start, Start + BATCH_PAGES * PAGE_SIZE);
    if (!QueryCounters(&After))
        return FALSE;
    *Drop = (LONG)(Before.Available - After.Available);
    return *Drop >= BATCH_PAGES / 2;
}

static ULONG CountWrongPages(PUCHAR View, ULONG Seed)
{
    ULONG Wrong = 0;
    SIZE_T Offset;

    for (Offset = 0; Offset < SECTION_SIZE; Offset += PAGE_SIZE)
    {
        if (*(volatile ULONG *)(View + Offset) != ((ULONG)(Offset >> PAGE_SHIFT) ^ Seed))
            Wrong++;
    }
    return Wrong;
}

static void Child(HANDLE Section)
{
    PUCHAR View;

    View = MapViewOfFile(Section, FILE_MAP_ALL_ACCESS, 0, 0, 0);
    if (View == NULL)
        ExitProcess(1);
    if (CountWrongPages(View, 0x5A5A0000) != 0)
        ExitProcess(2);
    WritePages(View, 0xA5A50000);
    if (!UnmapViewOfFile(View) || !CloseHandle(Section))
        ExitProcess(3);
    ExitProcess(0);
}

static DWORD RunChild(HANDLE Section)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    CHAR Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    HANDLE Inheritable;
    DWORD ExitCode = 0xFFFFFFFF;

    ok(DuplicateHandle(GetCurrentProcess(), Section, GetCurrentProcess(), &Inheritable, 0, TRUE, DUPLICATE_SAME_ACCESS),
       "DuplicateHandle failed with %lu\n", GetLastError());
    GetModuleFileNameA(NULL, Path, sizeof(Path));
    sprintf(CommandLine, "\"%s\" SectionCommitRelease child %Iu", Path, (ULONG_PTR)Inheritable);
    if (!CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "CreateProcessA failed with %lu\n", GetLastError());
        CloseHandle(Inheritable);
        return ExitCode;
    }
    CloseHandle(Inheritable);
    ok_long(WaitForSingleObject(Process.hProcess, INFINITE), WAIT_OBJECT_0);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return ExitCode;
}

static void Test_Release(BOOLEAN Shared)
{
    COUNTERS Base, Mapped, After;
    HANDLE Section;
    PUCHAR View;
    ULONG Round;
    LONG FirstDrop = 0, SecondDrop = 0;
    BOOLEAN First, Second;

    for (Round = 0; Round < ROUNDS; Round++)
    {
        if (!QueryCounters(&Base))
            return;
        Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE | SEC_COMMIT, 0, SECTION_SIZE, NULL);
        ok(Section != NULL, "CreateFileMappingW failed with %lu in round %lu\n", GetLastError(), Round);
        if (Section == NULL)
            return;
        View = MapViewOfFile(Section, FILE_MAP_ALL_ACCESS, 0, 0, 0);
        ok(View != NULL, "MapViewOfFile failed with %lu in round %lu\n", GetLastError(), Round);
        if (View == NULL)
        {
            CloseHandle(Section);
            return;
        }
        First = BatchShowsInAvailable(View, 0x5A5A0000, 0, &FirstDrop);
        Second = BatchShowsInAvailable(View, 0x5A5A0000, BATCH_PAGES * PAGE_SIZE, &SecondDrop);
        ok(First && Second, "Round %lu: %ld and %ld fewer pages available after two batches of %u written pages\n", Round,
           FirstDrop, SecondDrop, BATCH_PAGES);
        WriteRange(View, 0x5A5A0000, 2 * BATCH_PAGES * PAGE_SIZE, SECTION_SIZE);
        if (!QueryCounters(&Mapped))
            Mapped = Base;
        else
        {
            ok((LONG)(Mapped.Committed - Base.Committed) >= SECTION_PAGES - COMMIT_SLACK_PAGES,
               "Round %lu: %ld pages committed for a %u page section\n", Round, (LONG)(Mapped.Committed - Base.Committed),
               SECTION_PAGES);
            ok((LONG)(Base.Available - Mapped.Available) >= SECTION_PAGES - AVAILABLE_SLACK_PAGES,
               "Round %lu: %ld fewer pages available with %u section pages written\n", Round,
               (LONG)(Base.Available - Mapped.Available), SECTION_PAGES);
        }
        if (Shared)
        {
            ok_long(RunChild(Section), 0);
            ok_long(CountWrongPages(View, 0xA5A50000), 0);
        }
        ok(UnmapViewOfFile(View), "UnmapViewOfFile failed with %lu\n", GetLastError());
        ok(CloseHandle(Section), "CloseHandle failed with %lu\n", GetLastError());
        if (!QueryCounters(&After))
            return;
        ok((LONG)(After.Committed - Base.Committed) < COMMIT_SLACK_PAGES,
           "Round %lu: %ld pages still committed after the section was closed\n", Round,
           (LONG)(After.Committed - Base.Committed));
        ok((SSIZE_T)(After.PagefileUsage - Base.PagefileUsage) < (SSIZE_T)COMMIT_SLACK_PAGES * PAGE_SIZE,
           "Round %lu: process commit grew by %Id bytes\n", Round, (SSIZE_T)(After.PagefileUsage - Base.PagefileUsage));
        ok((LONG)(Base.Available - After.Available) < AVAILABLE_SLACK_PAGES,
           "Round %lu: %ld fewer pages available after the section was closed\n", Round,
           (LONG)(Base.Available - After.Available));
        trace("%s round %lu: committed %lu -> %lu -> %lu, available %lu -> %lu -> %lu\n", Shared ? "shared" : "private",
              Round, Base.Committed, Mapped.Committed, After.Committed, Base.Available, Mapped.Available, After.Available);
    }
}

START_TEST(SectionCommitRelease)
{
    char **argv;
    int argc;

    argc = winetest_get_mainargs(&argv);
    if (argc >= 4 && !strcmp(argv[2], "child"))
    {
        Child((HANDLE)(ULONG_PTR)_strtoui64(argv[3], NULL, 10));
        return;
    }

    Test_Release(FALSE);
    Test_Release(TRUE);
}
