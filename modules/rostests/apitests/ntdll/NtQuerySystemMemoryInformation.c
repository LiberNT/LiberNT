/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for the memory accounting system information classes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arifing193@gmail.com>
 */

#include "precomp.h"

static
VOID
TestFileCacheInformation(VOID)
{
    SYSTEM_FILECACHE_INFORMATION Info;
    ULONG Length = 0;
    NTSTATUS Status;

    Status = NtQuerySystemInformation(SystemFileCacheInformation,
                                      &Info,
                                      sizeof(Info) - 1,
                                      &Length);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);

    RtlZeroMemory(&Info, sizeof(Info));
    Length = 0;
    Status = NtQuerySystemInformation(SystemFileCacheInformation,
                                      &Info,
                                      sizeof(Info),
                                      &Length);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    ok(Length == sizeof(Info), "Length %lu, expected %lu\n",
       Length, (ULONG)sizeof(Info));

    /* CurrentSize and PeakSize are byte counts, so both are whole pages. */
    ok((Info.CurrentSize & (PAGE_SIZE - 1)) == 0,
       "CurrentSize %Iu is not a multiple of the page size\n", (size_t)Info.CurrentSize);
    ok((Info.PeakSize & (PAGE_SIZE - 1)) == 0,
       "PeakSize %Iu is not a multiple of the page size\n", (size_t)Info.PeakSize);
    ok(Info.PeakSize >= Info.CurrentSize,
       "PeakSize %Iu is below CurrentSize %Iu\n", (size_t)Info.PeakSize, (size_t)Info.CurrentSize);

    /*
     * The two transition members count pages, not bytes, so a size reported in
     * bytes in either of them is off by PAGE_SIZE.
     */
    ok(Info.CurrentSizeIncludingTransitionInPages >= (Info.CurrentSize >> PAGE_SHIFT),
       "CurrentSizeIncludingTransitionInPages %Iu is below the %Iu resident pages\n",
       (size_t)Info.CurrentSizeIncludingTransitionInPages, (size_t)Info.CurrentSize >> PAGE_SHIFT);
    ok(Info.CurrentSizeIncludingTransitionInPages < (Info.CurrentSize >> PAGE_SHIFT) + 0x100000,
       "CurrentSizeIncludingTransitionInPages %Iu is implausible for a %Iu-byte cache\n",
       (size_t)Info.CurrentSizeIncludingTransitionInPages, (size_t)Info.CurrentSize);
    ok(Info.PeakSizeIncludingTransitionInPages >= Info.CurrentSizeIncludingTransitionInPages,
       "PeakSizeIncludingTransitionInPages %Iu is below CurrentSizeIncludingTransitionInPages %Iu\n",
       (size_t)Info.PeakSizeIncludingTransitionInPages, (size_t)Info.CurrentSizeIncludingTransitionInPages);

    ok(Info.MaximumWorkingSet >= Info.CurrentSize,
       "MaximumWorkingSet %Iu is below CurrentSize %Iu\n",
       (size_t)Info.MaximumWorkingSet, (size_t)Info.CurrentSize);
    ok(Info.MinimumWorkingSet <= Info.MaximumWorkingSet,
       "MinimumWorkingSet %Iu is above MaximumWorkingSet %Iu\n",
       (size_t)Info.MinimumWorkingSet, (size_t)Info.MaximumWorkingSet);
}

static
VOID
TestMemoryListInformation(VOID)
{
    SYSTEM_MEMORY_LIST_INFORMATION Info;
    MEMORYSTATUSEX Status32;
    ULONGLONG Available;
    ULONGLONG Reported;
    ULONG Length = 0;
    ULONG Index;
    NTSTATUS Status;

    Status = NtQuerySystemInformation(SystemMemoryListInformation,
                                      &Info,
                                      sizeof(Info) - 1,
                                      &Length);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);

    RtlZeroMemory(&Info, sizeof(Info));
    Length = 0;
    Status = NtQuerySystemInformation(SystemMemoryListInformation,
                                      &Info,
                                      sizeof(Info),
                                      &Length);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    ok(Length == sizeof(Info), "Length %lu, expected %lu\n",
       Length, (ULONG)sizeof(Info));

    Reported = (ULONGLONG)Info.ZeroPageCount + Info.FreePageCount;
    for (Index = 0; Index < RTL_NUMBER_OF(Info.PageCountByPriority); Index++)
        Reported += Info.PageCountByPriority[Index];

    Status32.dwLength = sizeof(Status32);
    if (!GlobalMemoryStatusEx(&Status32))
    {
        skip("GlobalMemoryStatusEx failed %lu\n", GetLastError());
        return;
    }
    Available = Status32.ullAvailPhys >> PAGE_SHIFT;

    /*
     * The free, zeroed and standby lists are what the system counts as
     * available, so the two have to agree beyond a sampling difference.
     */
    ok(Reported != 0, "No page is on the free, zeroed or standby list\n");
    ok(Reported <= (Status32.ullTotalPhys >> PAGE_SHIFT),
       "The lists hold %I64u pages, more than the %I64u the machine has\n",
       Reported, Status32.ullTotalPhys >> PAGE_SHIFT);
    ok(Reported * 2 >= Available,
       "The lists hold %I64u pages against %I64u available\n", Reported, Available);
    ok(Available * 2 >= Reported,
       "%I64u pages are available against %I64u on the lists\n", Available, Reported);
}

static
VOID
TestMemoryListCommands(VOID)
{
    ULONG Request[2] = {2, 0x12345678};
    NTSTATUS Status;
    BOOLEAN WasEnabled, Ignored;
    ULONG Command;
    volatile BYTE *Buffer;
    SIZE_T Offset;
    VM_COUNTERS Before, After;
    const SIZE_T Size = 8 * 1024 * 1024;

    Status = NtSetSystemInformation(SystemMemoryListInformation, Request, sizeof(ULONG) - 1);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);
    Status = NtSetSystemInformation(SystemMemoryListInformation, NULL, sizeof(ULONG));
    ok_hex(Status, STATUS_ACCESS_VIOLATION);

    Status = RtlAdjustPrivilege(SE_PROF_SINGLE_PROCESS_PRIVILEGE, FALSE, FALSE, &WasEnabled);
    if (!NT_SUCCESS(Status))
    {
        skip("SeProfileSingleProcessPrivilege unavailable: %08lx\n", Status);
        return;
    }

    for (Command = 2; Command <= 6; Command++)
    {
        Request[0] = Command;
        Status = NtSetSystemInformation(SystemMemoryListInformation, Request, sizeof(ULONG));
        if (Command == 6)
            ok_hex(Status, STATUS_INVALID_PARAMETER);
        else if (Command == 3)
            ok_hex(Status, STATUS_SUCCESS);
        else
            ok_hex(Status, STATUS_PRIVILEGE_NOT_HELD);
    }

    Status = RtlAdjustPrivilege(SE_PROF_SINGLE_PROCESS_PRIVILEGE, TRUE, FALSE, &Ignored);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        goto Restore;

    Buffer = VirtualAlloc(NULL, Size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    ok(Buffer != NULL, "VirtualAlloc failed: %lu\n", GetLastError());
    if (!Buffer)
        goto Restore;

    for (Offset = 0; Offset < Size; Offset += PAGE_SIZE)
        Buffer[Offset] = (BYTE)((Offset >> PAGE_SHIFT) + 1);

    Status = NtQueryInformationProcess(NtCurrentProcess(), ProcessVmCounters, &Before, sizeof(Before), NULL);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        goto Free;

    Request[0] = 2;
    Status = NtSetSystemInformation(SystemMemoryListInformation, Request, sizeof(Request));
    ok_hex(Status, STATUS_SUCCESS);
    ok_hex(Request[0], 2);
    ok_hex(Request[1], 0x12345678);
    Status = NtQueryInformationProcess(NtCurrentProcess(), ProcessVmCounters, &After, sizeof(After), NULL);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok(After.WorkingSetSize < Before.WorkingSetSize, "Working set before %Iu, after %Iu\n",
           (size_t)Before.WorkingSetSize, (size_t)After.WorkingSetSize);
    }

    for (Command = 2; Command <= 5; Command++)
    {
        Request[0] = Command;
        Status = NtSetSystemInformation(SystemMemoryListInformation, Request, sizeof(ULONG));
        ok(Status == STATUS_SUCCESS, "Command %lu returned %08lx\n", Command, Status);
    }

    Request[0] = MAXULONG;
    Status = NtSetSystemInformation(SystemMemoryListInformation, Request, sizeof(ULONG));
    ok_hex(Status, STATUS_INVALID_PARAMETER);
    for (Offset = 0; Offset < Size; Offset += PAGE_SIZE)
    {
        if (Buffer[Offset] != (BYTE)((Offset >> PAGE_SHIFT) + 1))
            break;
    }
    ok(Offset == Size, "Page contents changed at offset %Iu\n", (size_t)Offset);

Free:
    VirtualFree((PVOID)Buffer, 0, MEM_RELEASE);
Restore:
    Status = RtlAdjustPrivilege(SE_PROF_SINGLE_PROCESS_PRIVILEGE, WasEnabled, FALSE, &Ignored);
    ok_hex(Status, STATUS_SUCCESS);
}

START_TEST(NtQuerySystemMemoryInformation)
{
    TestFileCacheInformation();
    TestMemoryListInformation();
    TestMemoryListCommands();
}
