/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test shared physical memory and basic performance counters
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "precomp.h"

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
