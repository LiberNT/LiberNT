/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that GetThreadTimes charges a running thread on each processor
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define SPIN_GUARD_MS 10000

static ULONG64
FileTimeToUlong64(_In_ const FILETIME *Time)
{
    return ((ULONG64)Time->dwHighDateTime << 32) | Time->dwLowDateTime;
}

static BOOL
GetChargedTime(_In_ HANDLE Thread, _Out_ PULONG64 Charged)
{
    FILETIME Creation, Exit, Kernel, User;

    if (!GetThreadTimes(Thread, &Creation, &Exit, &Kernel, &User))
        return FALSE;
    *Charged = FileTimeToUlong64(&Kernel) + FileTimeToUlong64(&User);
    return TRUE;
}

START_TEST(GetThreadTimes)
{
    HANDLE Thread = GetCurrentThread();
    DWORD_PTR ProcessMask, SystemMask;
    ULONG64 Before, After;
    ULONG Processor;
    DWORD Start;

    if (!GetProcessAffinityMask(GetCurrentProcess(), &ProcessMask, &SystemMask))
    {
        skip("No affinity mask\n");
        return;
    }

    for (Processor = 0; Processor < sizeof(DWORD_PTR) * 8; Processor++)
    {
        if (!(ProcessMask & ((DWORD_PTR)1 << Processor)))
            continue;
        if (!SetThreadAffinityMask(Thread, (DWORD_PTR)1 << Processor))
        {
            ok(FALSE, "SetThreadAffinityMask(%lu) failed: %lu\n", Processor, GetLastError());
            continue;
        }
        Sleep(0);

        ok(GetChargedTime(Thread, &Before), "GetThreadTimes failed: %lu\n", GetLastError());
        After = Before;
        Start = GetTickCount();
        while (After == Before && GetTickCount() - Start < SPIN_GUARD_MS)
        {
            if (!GetChargedTime(Thread, &After))
            {
                ok(FALSE, "GetThreadTimes failed: %lu\n", GetLastError());
                break;
            }
        }

        ok(After > Before, "Processor %lu: a running thread was charged no time\n", Processor);
        /* TODO: that the charged time stays within the wall time needs a non-timing check */
    }

    SetThreadAffinityMask(Thread, ProcessMask);
}
