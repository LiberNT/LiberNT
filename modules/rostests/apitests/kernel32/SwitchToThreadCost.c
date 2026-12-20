/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Yields return their documented statuses
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define YIELD_COUNT 1000

typedef NTSTATUS (NTAPI *PFN_NT_YIELD_EXECUTION)(VOID);

START_TEST(SwitchToThreadCost)
{
    PFN_NT_YIELD_EXECUTION NtYield;
    NTSTATUS Status;
    NTSTATUS FirstUnexpected = STATUS_SUCCESS;
    ULONG Index, Unexpected = 0;

    NtYield = (PFN_NT_YIELD_EXECUTION)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtYieldExecution");
    ok(NtYield != NULL, "NtYieldExecution is not exported\n");
    if (NtYield == NULL)
        return;

    for (Index = 0; Index < YIELD_COUNT; ++Index)
    {
        SwitchToThread();
        Sleep(0);
        Status = NtYield();
        if (Status != STATUS_SUCCESS && Status != STATUS_NO_YIELD_PERFORMED && Unexpected++ == 0)
            FirstUnexpected = Status;
    }
    ok(Unexpected == 0, "%lu of %u yields returned an unexpected status, first 0x%lx\n", Unexpected, YIELD_COUNT, FirstUnexpected);

    /* TODO: that an empty yield on ARM64 enters the kernel needs a non-timing check */
}
