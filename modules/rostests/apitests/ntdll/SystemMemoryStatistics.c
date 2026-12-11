/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test shared physical memory and basic performance counters
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "precomp.h"

typedef struct
{
    SIZE_T AvailablePages;
    SIZE_T CommittedPages;
    SIZE_T CommitLimit;
    SIZE_T PeakCommitment;
} BASIC_MEMORY_PERFORMANCE;

START_TEST(FullPhysicalPages)
{
    SYSTEM_BASIC_INFORMATION Basic;
    MEMORYSTATUSEX Status = { sizeof(Status) };
    NTSTATUS Result;
    BOOL Queried;
    ULONGLONG Pages;

    Result = NtQuerySystemInformation(SystemBasicInformation, &Basic, sizeof(Basic), NULL);
    ok_ntstatus(Result, STATUS_SUCCESS);
    if (!NT_SUCCESS(Result))
        return;

    Queried = GlobalMemoryStatusEx(&Status);
    ok(Queried, "GlobalMemoryStatusEx failed with %lu\n", GetLastError());
    ok(Basic.PageSize != 0, "SystemBasicInformation returned a zero page size\n");
    if (!Queried || !Basic.PageSize)
        return;

    Pages = Status.ullTotalPhys / Basic.PageSize;
    ok_eq_ulonglong(SharedUserData->FullNumberOfPhysicalPages, Pages);
    if (Pages <= MAXULONG)
        ok_eq_ulong(SharedUserData->NumberOfPhysicalPages, (ULONG)Pages);
}

START_TEST(BasicMemoryPerformance)
{
    static const ULONG Lengths[] =
    {
        0,
        sizeof(BASIC_MEMORY_PERFORMANCE) - 1,
        sizeof(BASIC_MEMORY_PERFORMANCE),
        sizeof(BASIC_MEMORY_PERFORMANCE) + sizeof(ULONG64)
    };
    const ULONG64 Guard = 0xccccccccccccccccULL;
    BASIC_MEMORY_PERFORMANCE Untouched;
    struct
    {
        BASIC_MEMORY_PERFORMANCE Info;
        ULONG64 Guard;
    } Buffer;
    NTSTATUS Status;
    ULONG Index, Returned;

    memset(&Untouched, 0xcc, sizeof(Untouched));
    for (Index = 0; Index < ARRAYSIZE(Lengths); ++Index)
    {
        memset(&Buffer, 0xcc, sizeof(Buffer));
        Returned = 0xdeadbeef;
        Status = NtQuerySystemInformation(SystemBasicPerformanceInformation, &Buffer,
                                          Lengths[Index], &Returned);
        ok_eq_ulong(Returned, sizeof(Buffer.Info));
        ok_eq_ulonglong(Buffer.Guard, Guard);
        if (Lengths[Index] != sizeof(Buffer.Info))
        {
            ok_ntstatus(Status, STATUS_INFO_LENGTH_MISMATCH);
            ok(!memcmp(&Buffer.Info, &Untouched, sizeof(Untouched)),
               "Length %lu changed the output fields\n", Lengths[Index]);
            continue;
        }
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            ok(Buffer.Info.AvailablePages <= SharedUserData->FullNumberOfPhysicalPages,
               "Available pages exceed the installed memory\n");
            ok(Buffer.Info.CommitLimit != 0, "The commit limit is zero\n");
            ok(Buffer.Info.PeakCommitment >= Buffer.Info.CommittedPages,
               "Peak commitment is below current commitment\n");
        }
    }
}
